// Sprites (api.md, scene; architecture.md, Scene, Sprites and Flipbooks): what each scene update derives from the
// cog_sprite components of its world, through scene's own buffer, and the legacy sprite nodes over them.
//
// A CHANGED query hands out the chunks whose cog_sprite was stamped since the last update, rows arriving among them.
// Each of their entities whose sprite is placed gets the quad, the sprite material of the sprite's atlas unless its
// material is its own, one that is none of the materials scene keeps, and its cog_sprite_data, each only where it
// differs from what the entity has, so deriving again changes nothing: rows arriving in a chunk stamp it, as scene's
// own buffer moves them. The data of an entity that has it is written in place, stamping that column alone, where a
// buffer's set would stamp every column of its chunk; what it lacks is added through the buffer. A mesh the game set
// holds while the cog_sprite_data derived stays as it was. Scene keeps one sprite material per atlas,
// cog_scene_atlas_material's: cog:shaders/sprite, alpha blending, and the atlas's texture with a sampler of the atlas's
// filter bound in group 1. Letting a destroyed atlas's material go is not done yet.
//
// An entity whose sprite is not placed yet, its image decoding or its id loading, loses its mesh and waits: each
// update checks the entities waiting, deriving each whose sprite is placed now and dropping each whose cog_sprite went
// or whose sprite failed. One whose sprite is 0, failed or stale, the stale one logged, loses what scene derived, as on
// the removal of its cog_sprite, which a REMOVED query finds: its cog_sprite_data, the quad, and a material scene
// keeps, a material of its own staying.
//
// A sprite entity playing a flipbook keeps its cog_sprite_data: cog:wgsl/sprite takes the current frame's page, UV,
// size and pivot from the flipbook's table, the size only where the data's flags hold cog_scene_sprite_pixel_size, and
// the entity's bounds cover every frame.
//
// A legacy sprite node is an entity of the scene's world: cog_legacy_node_set_sprite and
// cog_legacy_node_set_sprite_color write its cog_sprite, and the update derives the rest as for any entity.

#include "core/core.h"
#include "ecs/ecs.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static const char call[] = "cog_scene_update";

// The terms of the CHANGED query, in order.
enum { SPRITE_TERM, MESH_TERM, MATERIAL_TERM, DATA_TERM };

static const cog_term changed_terms[] = {
    [SPRITE_TERM] = {COG_SPRITE, COG_TERM_READONLY | COG_TERM_CHANGED},
    [MESH_TERM] = {COG_MESH, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    [MATERIAL_TERM] = {COG_MATERIAL, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    [DATA_TERM] = {COG_SPRITE_DATA, COG_TERM_READONLY | COG_TERM_OPTIONAL},
};

static const cog_term removed_terms[] = {{COG_SPRITE, COG_TERM_REMOVED}};

struct cog_scene_sprites {
    cog_world world;
    cog_query changed, removed;
    cog_entity *waiting; // entities whose sprite is not placed yet
    uint32_t waiting_count, waiting_capacity;
    uint32_t *listed; // by entity index: the generation of the entity waiting there, 0 for none
    uint32_t listed_capacity;
};

cog_scene_sprites *cog_scene_sprites_make(cog_world world) {
    cog_scene_sprites *system = cog_alloc_zero(sizeof *system);
    system->world = world;
    system->changed = cog_query_create(world, changed_terms, sizeof changed_terms / sizeof *changed_terms);
    system->removed = cog_query_create(world, removed_terms, 1);
    return system;
}

void cog_scene_sprites_free(cog_scene_sprites *system) {
    cog_query_destroy(system->changed);
    cog_query_destroy(system->removed);
    cog_free(system->waiting);
    cog_free(system->listed);
    cog_free(system);
}

// What an entity has of what scene derives for its sprite, each NULL where it lacks it.
typedef struct derived {
    const cog_mesh *mesh;
    const cog_material *material;
    const cog_sprite_data *data;
} derived;

// "cog:meshes/quad" and "cog:shaders/sprite": embedded, so loaded for good.
static cog_mesh quad(void) {
    static cog_mesh mesh;
    if (!mesh.id) mesh = cog_mesh_get("cog:meshes/quad");
    return mesh;
}

static cog_gfx_shader sprite_shader(void) {
    static cog_gfx_shader shader;
    if (!shader.id) shader = cog_gfx_shader_get("cog:shaders/sprite");
    return shader;
}


// Records into buffer the removal of what scene derived for entity's sprite, of what it has: true where it has any.
static bool strip(cog_command_buffer buffer, cog_entity entity, derived has) {
    bool any = false;
    if (has.data) cog_command_buffer_remove(buffer, &entity, 1, COG_SPRITE_DATA), any = true;
    if (has.mesh && has.mesh->id == quad().id) cog_command_buffer_remove(buffer, &entity, 1, COG_MESH), any = true;
    if (has.material && cog_scene_material_kept(*has.material))
        cog_command_buffer_remove(buffer, &entity, 1, COG_MATERIAL), any = true;
    return any;
}

// The CogSprite of the placed sprite of info, at size, {0, 0} its pixel size, in color.
static cog_sprite_data data_of(const cog_gfx_sprite_info *info, cog_vec2 size, cog_color color) {
    bool pixel_size = size.x == 0 && size.y == 0;
    if (pixel_size) size = (cog_vec2){(float)info->size.w, (float)info->size.h};
    return (cog_sprite_data){
        .uv = info->uv,
        .nine_slice = info->desc.nine_slice,
        .size = size,
        .pivot = info->desc.pivot,
        .page = info->layer,
        .flags = info->desc.flags | (pixel_size ? cog_scene_sprite_pixel_size : 0),
        .color = color,
    };
}

// What deriving an entity's sprite came to.
typedef enum outcome {
    DERIVED, // it draws its sprite, or nothing where it has none
    WAITS,   // its sprite is not placed yet
} outcome;

// Records into buffer what entity of world, carrying sprite and has, needs to draw it, but for its cog_sprite_data's
// new value where it has one, written in place with cog_entity_write, which stamps that column of its chunk alone where
// a buffer's set would stamp all of them: true where it recorded any.
static bool derive(cog_world world, cog_command_buffer buffer, cog_entity entity, const cog_sprite *sprite, derived has,
                   outcome *result) {
    *result = DERIVED;
    cog_resource_state state;
    cog_gfx_sprite_info info;
    // A stale sprite fails the update; one that failed was logged where it failed.
    if (!cog_gfx_sprite_placed(sprite->sprite, call, &info, &state)) {
        if (!sprite->sprite.id || state == COG_RESOURCE_FAILED) return strip(buffer, entity, has);
        *result = WAITS;
        if (!has.mesh) return false;
        cog_command_buffer_remove(buffer, &entity, 1, COG_MESH);
        return true;
    }
    bool any = false;
    cog_sprite_data data = data_of(&info, sprite->size, sprite->color);
    bool same = has.data && !memcmp(has.data, &data, sizeof data);
    if (!same && has.data) {
        *(cog_sprite_data *)cog_entity_write(world, entity, COG_SPRITE_DATA) = data;
    } else if (!same) {
        cog_command_buffer_add(buffer, &entity, 1, COG_SPRITE_DATA, &data);
        any = true;
    }
    cog_mesh mesh = quad();
    if (!has.mesh || (!same && has.mesh->id != mesh.id)) {
        cog_command_buffer_set_or_add(buffer, &entity, 1, COG_MESH, &mesh);
        any = true;
    }
    if (!has.material || !has.material->id || cog_scene_material_kept(*has.material)) {
        cog_material material = cog_scene_atlas_material(info.atlas, sprite_shader(), 0, call);
        if (!has.material || has.material->id != material.id) {
            cog_command_buffer_set_or_add(buffer, &entity, 1, COG_MATERIAL, &material);
            any = true;
        }
    }
    return any;
}

static derived derived_of(cog_world world, cog_entity entity) {
    return (derived){cog_entity_read(world, entity, COG_MESH), cog_entity_read(world, entity, COG_MATERIAL),
                     cog_entity_read(world, entity, COG_SPRITE_DATA)};
}

// Lists entity as waiting, unless it is.
static void wait_for(cog_scene_sprites *system, ecs_world *world, cog_entity entity) {
    if (world->next_index > system->listed_capacity) {
        uint32_t capacity = system->listed_capacity ? system->listed_capacity : 64;
        while (capacity < world->next_index) capacity *= 2;
        system->listed = cog_realloc(system->listed, capacity * sizeof *system->listed);
        memset(system->listed + system->listed_capacity, 0, (capacity - system->listed_capacity) * sizeof *system->listed);
        system->listed_capacity = capacity;
    }
    if (system->listed[entity.index] == entity.generation) return;
    system->listed[entity.index] = entity.generation;
    if (system->waiting_count == system->waiting_capacity) {
        system->waiting_capacity = system->waiting_capacity ? system->waiting_capacity * 2 : 16;
        system->waiting = cog_realloc(system->waiting, system->waiting_capacity * sizeof *system->waiting);
    }
    system->waiting[system->waiting_count++] = entity;
}

void cog_scene_sprites_update(cog_scene_sprites *system, cog_command_buffer buffer) {
    ecs_world *world = ecs_world_use(system->world, call);
    if (!world) return;
    bool recorded = false;
    uint32_t count;
    const cog_chunk *chunks = cog_query_chunks(system->removed, &count);
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            cog_entity entity = ecs_chunk_ids(chunks[i].base)[row];
            // A destroyed entity leaves nothing, and one given cog_sprite again since keeps what it has.
            if (!ecs_entity_record(world, entity) || cog_entity_read(system->world, entity, COG_SPRITE)) continue;
            recorded |= strip(buffer, entity, derived_of(system->world, entity));
        }
    // Those still waiting, and those of changed chunks, are listed again as they are derived.
    uint32_t waiting = system->waiting_count;
    system->waiting_count = 0;
    for (uint32_t i = 0; i < waiting; i++) {
        cog_entity entity = system->waiting[i];
        system->listed[entity.index] = 0;
        const cog_sprite *sprite = cog_entity_read(system->world, entity, COG_SPRITE);
        outcome result;
        if (!sprite) continue;
        recorded |= derive(system->world, buffer, entity, sprite, derived_of(system->world, entity), &result);
        if (result == WAITS) wait_for(system, world, entity);
    }
    chunks = cog_query_chunks(system->changed, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_chunk *chunk = &chunks[i];
        const cog_sprite *sprites = cog_chunk_column(chunk, SPRITE_TERM);
        const cog_mesh *meshes = cog_chunk_column(chunk, MESH_TERM);
        const cog_material *materials = cog_chunk_column(chunk, MATERIAL_TERM);
        const cog_sprite_data *data = cog_chunk_column(chunk, DATA_TERM);
        for (uint32_t row = 0; row < chunk->count; row++) {
            cog_entity entity = ecs_chunk_ids(chunk->base)[row];
            derived has = {meshes ? &meshes[row] : nullptr, materials ? &materials[row] : nullptr,
                           data ? &data[row] : nullptr};
            outcome result;
            recorded |= derive(system->world, buffer, entity, &sprites[row], has, &result);
            if (result == WAITS) wait_for(system, world, entity);
        }
    }
    if (recorded) ecs_command_buffer_apply(buffer, call);
}

// The span from low to high scaled by size around pivot, (position - pivot) * size, as cog_sprite_position places it,
// widening *min and *max to it.
static void widen(float low, float high, float size, float pivot, float *min, float *max) {
    float from = (low - pivot) * size, to = (high - pivot) * size;
    *min = fminf(*min, fminf(from, to));
    *max = fmaxf(*max, fmaxf(from, to));
}

cog_box cog_scene_sprite_bounds(const cog_sprite_data *sprite, const cog_animation_state *playing, cog_box bounds,
                                const char *call) {
    uint32_t count = 0;
    const cog_scene_flipbook_frame *frames = playing ? cog_scene_flipbook_of(playing, &count, call) : nullptr;
    bool pixel_size = sprite->flags & cog_scene_sprite_pixel_size;
    cog_box placed = {{INFINITY, INFINITY, bounds.min.z}, {-INFINITY, -INFINITY, bounds.max.z}};
    // The sprite's own place, or every frame's, so the largest counts.
    for (uint32_t i = 0; i < (frames ? count : 1); i++) {
        cog_vec2 size = frames && pixel_size ? frames[i].size : sprite->size;
        cog_vec2 pivot = frames ? frames[i].pivot : sprite->pivot;
        widen(bounds.min.x, bounds.max.x, size.x, pivot.x, &placed.min.x, &placed.max.x);
        widen(bounds.min.y, bounds.max.y, size.y, pivot.y, &placed.min.y, &placed.max.y);
    }
    return placed;
}

// Legacy sprite nodes.

// The node's cog_sprite, a white one of no sprite where it has none.
static cog_sprite sprite_of(cog_legacy_node node, const char *call) {
    const cog_sprite *sprite = cog_scene_node_get(node, COG_SPRITE, call);
    return sprite ? *sprite : (cog_sprite){.color = {255, 255, 255, 255}};
}

void cog_legacy_node_set_sprite(cog_legacy_node node, cog_gfx_sprite sprite, cog_vec2 size) {
    static const char call[] = "cog_legacy_node_set_sprite";
    if (!cog_scene_node_usable(node, call) || !sprite.id) return;
    cog_resource_state state;
    cog_gfx_sprite_info info;
    // A stale sprite fails the call; one that failed was logged where it failed.
    if (!cog_gfx_sprite_placed(sprite, call, &info, &state) && state == COG_RESOURCE_FAILED) return;
    cog_sprite value = sprite_of(node, call);
    value.sprite = sprite;
    value.size = size;
    cog_scene_node_write(node, COG_SPRITE, &value, call);
}

void cog_legacy_node_set_sprite_color(cog_legacy_node node, cog_color color) {
    if (!cog_scene_node_usable(node, __func__)) return;
    cog_sprite value = sprite_of(node, __func__);
    value.color = color;
    cog_scene_node_write(node, COG_SPRITE, &value, __func__);
}
