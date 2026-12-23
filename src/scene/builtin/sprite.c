// Sprites (api.md, scene; architecture.md, Scene, Sprites and Flipbooks): what each scene update derives from the
// cog_sprite components of its world, through scene's own buffer.
//
// A CHANGED query hands out the chunks whose cog_sprite was stamped since the last update, rows arriving among them.
// Each of their entities whose sprite is placed gets the quad, scene's sprite material unless its material is its own,
// one that is none of the materials scene keeps, its cog_sprite_data and the scene_atlas of its sprite's atlas, which
// render binds in group 3 for its batch, each only where it
// differs from what the entity has, so deriving again changes nothing: rows arriving in a chunk stamp it, as scene's
// own buffer moves them. The data of an entity that has it is written in place, stamping that column alone, where a
// buffer's set would stamp every column of its chunk; what it lacks is added through the buffer. A mesh the game set
// holds while the cog_sprite_data derived stays as it was. Scene keeps one sprite material, scene_kept_material's for
// cog:shaders/sprite, serving every atlas.
//
// An entity whose sprite is not placed yet, its image decoding or its id loading, loses its mesh and waits: each
// update checks the entities waiting, deriving each whose sprite is placed now and dropping each whose cog_sprite went
// or whose sprite failed. One whose sprite is 0, failed or stale, the stale one logged, loses what scene derived, as on
// the removal of its cog_sprite, which a REMOVED query finds: its cog_sprite_data, the quad, and a material scene
// keeps, a material of its own staying, and its scene_atlas.
//
// A sprite entity playing a flipbook keeps its cog_sprite_data: cog:wgsl/sprite takes the current frame's page, UV,
// size and pivot from the flipbook's table, the size only where the data's flags hold scene_sprite_design_size, and
// the entity's bounds cover every frame.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static const char call[] = "scene_api->update";

// The terms of the CHANGED query, in order.
enum { SPRITE_TERM, MESH_TERM, MATERIAL_TERM, DATA_TERM, ATLAS_TERM };

struct scene_sprites {
    cog_world world;
    cog_query changed, removed;
    scene_waiting waiting; // entities whose sprite is not placed yet
};

scene_sprites *scene_sprites_make(cog_world world) {
    const cog_term changed_terms[] = {
        [SPRITE_TERM] = {scene_components.sprite, COG_TERM_READONLY | COG_TERM_CHANGED},
        [MESH_TERM] = {scene_components.mesh, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [MATERIAL_TERM] = {scene_components.material, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [DATA_TERM] = {scene_components.sprite_data, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [ATLAS_TERM] = {scene_components.atlas, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    };

    const cog_term removed_terms[] = {{scene_components.sprite, COG_TERM_REMOVED}};

    scene_sprites *system = core_api->alloc_zero(sizeof *system);
    system->world = world;
    system->changed = ecs_api->query_create(world, changed_terms, sizeof changed_terms / sizeof *changed_terms);
    system->removed = ecs_api->query_create(world, removed_terms, 1);
    return system;
}

void scene_sprites_free(scene_sprites *system) {
    scene_query_destroy(system->world, system->changed);
    scene_query_destroy(system->world, system->removed);
    scene_waiting_free(&system->waiting);
    core_api->free(system);
}

// What an entity has of what scene derives for its sprite, each NULL where it lacks it.
typedef struct derived {
    const cog_mesh *mesh;
    const cog_material *material;
    const cog_sprite_data *data;
    const scene_atlas *atlas;
} derived;

// "cog:meshes/quad" and "cog:shaders/sprite": embedded, so loaded for good.
static cog_mesh quad(void) {
    static cog_mesh mesh;
    if (!mesh.id) mesh = scene_mesh_get("cog:meshes/quad");
    return mesh;
}

static cog_gfx_shader sprite_shader(void) {
    static cog_gfx_shader shader;
    if (!shader.id) shader = gfx_api->shader_get("cog:shaders/sprite");
    return shader;
}

// Records into buffer the removal of what scene derived for entity's sprite, of what it has: true where it has any.
static bool strip(cog_command_buffer buffer, cog_entity entity, derived has) {
    bool any = false;
    if (has.data) ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.sprite_data), any = true;
    if (has.mesh && has.mesh->id == quad().id)
        ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.mesh), any = true;
    if (has.material && scene_material_kept(*has.material))
        ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.material), any = true;
    if (has.atlas) ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.atlas), any = true;
    return any;
}

// The CogSprite of the placed sprite of info, at size, {0, 0} its design size, in color.
static cog_sprite_data data_of(const cog_gfx_sprite_info *info, cog_vec2 size, cog_color color) {
    cog_size design = info->desc.size;
    bool design_size = size.x == 0 && size.y == 0;
    if (design_size) size = (cog_vec2){(float)design.w, (float)design.h};
    return (cog_sprite_data){
        .uv = info->uv,
        .nine_slice = info->desc.nine_slice,
        .size = size,
        .pivot = info->desc.pivot,
        .page = info->layer,
        .flags = info->desc.flags | (design_size ? scene_sprite_design_size : 0),
        .color = color,
        .design_size = {(uint16_t)design.w, (uint16_t)design.h},
    };
}

// What deriving an entity's sprite came to.
typedef enum outcome {
    DERIVED, // it draws its sprite, or nothing where it has none
    WAITS,   // its sprite is not placed yet
} outcome;

// Records into buffer what entity of world, carrying sprite and has, needs to draw it, but for its cog_sprite_data's
// new value where it has one, written in place with ecs_api->entity_write, which stamps that column of its chunk alone
// where a buffer's set would stamp all of them: true where it recorded any.
static bool derive(cog_world world, cog_command_buffer buffer, cog_entity entity, const cog_sprite *sprite, derived has,
                   outcome *result) {
    *result = DERIVED;
    cog_resource_state state;
    cog_gfx_sprite_info info;
    // A stale sprite fails the update; one that failed was logged where it failed.
    if (!scene_sprite_get_placement(sprite->sprite, call, &info, &state)) {
        if (!sprite->sprite.id || state == COG_RESOURCE_FAILED) return strip(buffer, entity, has);
        *result = WAITS;
        if (!has.mesh) return false;
        ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.mesh);
        return true;
    }
    bool any = false;
    cog_sprite_data data = data_of(&info, sprite->size, sprite->color);
    bool same = has.data && !memcmp(has.data, &data, sizeof data);
    if (!same && has.data) {
        *(cog_sprite_data *)ecs_api->entity_write(world, entity, scene_components.sprite_data) = data;
    } else if (!same) {
        ecs_api->command_buffer_add(buffer, &entity, 1, scene_components.sprite_data, &data);
        any = true;
    }
    cog_mesh mesh = quad();
    if (!has.mesh || (!same && has.mesh->id != mesh.id)) {
        ecs_api->command_buffer_set_or_add(buffer, &entity, 1, scene_components.mesh, &mesh);
        any = true;
    }
    if (!has.material || !has.material->id || scene_material_kept(*has.material)) {
        cog_material material = scene_kept_material(sprite_shader());
        if (!has.material || has.material->id != material.id) {
            ecs_api->command_buffer_set_or_add(buffer, &entity, 1, scene_components.material, &material);
            any = true;
        }
    }
    scene_atlas atlas = scene_atlas_of(info.atlas, call);
    if (!has.atlas || memcmp(has.atlas, &atlas, sizeof atlas)) {
        ecs_api->command_buffer_set_or_add(buffer, &entity, 1, scene_components.atlas, &atlas);
        any = true;
    }
    return any;
}

static derived derived_of(cog_world world, cog_entity entity) {
    return (derived){ecs_api->entity_read(world, entity, scene_components.mesh),
                     ecs_api->entity_read(world, entity, scene_components.material),
                     ecs_api->entity_read(world, entity, scene_components.sprite_data),
                     ecs_api->entity_read(world, entity, scene_components.atlas)};
}

void scene_sprites_update(scene_sprites *system, cog_command_buffer buffer) {
    const cog_world_head *world = ecs_api->world_head(system->world, call);
    if (!world) return;
    bool recorded = false;
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(system->removed, &count);
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            cog_entity entity = cog_chunk_ids(&chunks[i])[row];
            // A destroyed entity leaves nothing, and one given cog_sprite again since keeps what it has.
            if (!cog_world_record(world, entity) ||
                ecs_api->entity_read(system->world, entity, scene_components.sprite))
                continue;
            recorded |= strip(buffer, entity, derived_of(system->world, entity));
        }
    // Those still waiting, and those of changed chunks, are listed again as they are derived.
    uint32_t waiting = scene_waiting_take(&system->waiting);
    for (uint32_t i = 0; i < waiting; i++) {
        cog_entity entity = system->waiting.entities[i];
        const cog_sprite *sprite = ecs_api->entity_read(system->world, entity, scene_components.sprite);
        outcome result;
        if (!sprite) continue;
        recorded |= derive(system->world, buffer, entity, sprite, derived_of(system->world, entity), &result);
        if (result == WAITS) scene_waiting_add(&system->waiting, world->next_index, entity);
    }
    chunks = ecs_api->query_chunks(system->changed, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_chunk *chunk = &chunks[i];
        const cog_sprite *sprites = cog_chunk_column(chunk, SPRITE_TERM);
        const cog_mesh *meshes = cog_chunk_column(chunk, MESH_TERM);
        const cog_material *materials = cog_chunk_column(chunk, MATERIAL_TERM);
        const cog_sprite_data *data = cog_chunk_column(chunk, DATA_TERM);
        const scene_atlas *atlases = cog_chunk_column(chunk, ATLAS_TERM);
        for (uint32_t row = 0; row < chunk->count; row++) {
            cog_entity entity = cog_chunk_ids(chunk)[row];
            derived has = {meshes ? &meshes[row] : nullptr, materials ? &materials[row] : nullptr,
                           data ? &data[row] : nullptr, atlases ? &atlases[row] : nullptr};
            outcome result;
            recorded |= derive(system->world, buffer, entity, &sprites[row], has, &result);
            if (result == WAITS) scene_waiting_add(&system->waiting, world->next_index, entity);
        }
    }
    if (recorded) ecs_api->command_buffer_apply(buffer, call);
}

// The span from low to high scaled by size around pivot, (position - pivot) * size, as cog_sprite_position places it,
// widening *min and *max to it.
static void widen(float low, float high, float size, float pivot, float *min, float *max) {
    float from = (low - pivot) * size, to = (high - pivot) * size;
    *min = fminf(*min, fminf(from, to));
    *max = fmaxf(*max, fmaxf(from, to));
}

cog_box scene_sprite_bounds(const cog_sprite_data *sprite, const cog_animation_state *playing, cog_box bounds,
                            const char *call) {
    uint32_t count = 0;
    const scene_flipbook_frame *frames = playing ? scene_flipbook_of(playing, &count, call) : nullptr;
    bool design_size = sprite->flags & scene_sprite_design_size;
    cog_box placed = {{INFINITY, INFINITY, bounds.min.z}, {-INFINITY, -INFINITY, bounds.max.z}};
    // The sprite's own place, or every frame's, so the largest counts.
    for (uint32_t i = 0; i < (frames ? count : 1); i++) {
        const uint16_t *own = frames && design_size ? frames[i].design_size : nullptr;
        cog_vec2 size = own ? (cog_vec2){own[0], own[1]} : sprite->size;
        cog_vec2 pivot = frames ? frames[i].pivot : sprite->pivot;
        widen(bounds.min.x, bounds.max.x, size.x, pivot.x, &placed.min.x, &placed.max.x);
        widen(bounds.min.y, bounds.max.y, size.y, pivot.y, &placed.min.y, &placed.max.y);
    }
    return placed;
}
