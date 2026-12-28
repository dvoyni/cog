// Sprites (api.md, scene; architecture.md, Scene, Sprites and Flipbooks): what each scene update derives from the
// cog_sprite components of its world, through scene's own buffer.
//
// A CHANGED query hands out the chunks whose cog_sprite was stamped since the last update, rows arriving among them.
// Each of their entities whose sprite is placed gets the quad, scene's sprite material unless its material is its own,
// one that is none of the materials scene keeps, its cog_sprite_data and the scene_atlas of its sprite's atlas, which
// render binds in group 3 for its batch, each only where it differs from what the entity has (find_changes), so
// deriving again changes nothing: rows arriving in a chunk stamp it, as scene's own buffer moves them. What an entity
// has is written in place, stamping that column alone, where a buffer's set would stamp every column of its chunk; what
// it lacks is added through the buffer. A mesh the game set holds while the cog_sprite_data derived stays as it was.
// Scene keeps one sprite material, scene_kept_material's for cog:shaders/sprite, serving every atlas.
//
// Sprites that change every frame, fading, animated by the game or resized, have all of it since their first update, so
// a chunk is walked column by column, many of them on several threads at once (scene_split_chunks), each column stamped
// once. Each sprite they show is looked up once an update, before the split (find_shown), so the threads take no lock
// for it. The rows a chunk leaves, their sprites not placed, and the chunks that lack a column are derived one entity
// at a time after, on the thread that called the update.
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

// A sprite the changed chunks show, and what scene gives the entities showing it once it is placed.
typedef struct shown_sprite {
    cog_gfx_sprite sprite;
    bool placed;
    cog_sprite_data data; // at its design size, its colour 0
    scene_atlas atlas;
} shown_sprite;

struct scene_sprites {
    cog_world world;
    cog_query changed, removed;
    scene_waiting waiting; // entities whose sprite is not placed yet
    // The sprites this update's changed chunks show, each once; and by a sprite's handle's index, its place among them
    // where it is one, left from an earlier update where not.
    shown_sprite *shown;
    uint32_t shown_count, shown_capacity;
    uint32_t *places;
    uint32_t place_capacity;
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
    core_api->free(system->shown);
    core_api->free(system->places);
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

bool scene_sprite_is_quad(cog_mesh mesh) {
    return mesh.id == quad().id;
}

// Records into buffer the removal of what scene derived for entity's sprite, of what it has: true where it has any.
static bool strip(cog_command_buffer buffer, cog_entity entity, derived has) {
    bool any = false;
    if (has.data) ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.sprite_data), any = true;
    if (has.mesh && scene_sprite_is_quad(*has.mesh))
        ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.mesh), any = true;
    if (has.material && scene_material_kept(*has.material))
        ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.material), any = true;
    if (has.atlas) ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.atlas), any = true;
    return any;
}

// The CogSprite of the placed sprite of info at its design size, its colour 0.
static cog_sprite_data data_of(const cog_gfx_sprite_info *info) {
    cog_size design = info->design_size;
    return (cog_sprite_data){
        .uv = info->uv,
        .nine_slice = info->desc.nine_slice,
        .size = {(float)design.w, (float)design.h},
        .pivot = info->desc.pivot,
        .page = info->layer,
        .flags = info->desc.flags | scene_sprite_design_size,
        .design_size = {(uint16_t)design.w, (uint16_t)design.h},
    };
}

// Looks sprite up, failing call where it is stale, its state in *state.
static shown_sprite look_up(cog_gfx_sprite sprite, const char *call, cog_resource_state *state) {
    cog_gfx_sprite_info info;
    if (!scene_sprite_get_placement(sprite, call, &info, state)) return (shown_sprite){.sprite = sprite};
    return (shown_sprite){sprite, true, data_of(&info), scene_atlas_of(info.atlas, call)};
}

// The one of system->shown that is sprite, NULL for none.
static inline const shown_sprite *shown_at(const scene_sprites *system, cog_gfx_sprite sprite) {
    uint32_t index = (uint32_t)sprite.id;
    uint32_t place = index < system->place_capacity ? system->places[index] : UINT32_MAX;
    return place < system->shown_count && system->shown[place].sprite.id == sprite.id ? &system->shown[place] : nullptr;
}

// Adds sprite to system->shown.
static void add_shown(scene_sprites *system, cog_gfx_sprite sprite) {
    uint32_t index = (uint32_t)sprite.id;
    if (index >= system->place_capacity) {
        uint32_t capacity = system->place_capacity ? system->place_capacity : 64;
        while (capacity <= index) capacity *= 2;
        system->places = core_api->realloc(system->places, capacity * sizeof *system->places);
        memset(system->places + system->place_capacity, 0,
               (capacity - system->place_capacity) * sizeof *system->places);
        system->place_capacity = capacity;
    }
    if (system->shown_count == system->shown_capacity) {
        system->shown_capacity = system->shown_capacity ? system->shown_capacity * 2 : 16;
        system->shown = core_api->realloc(system->shown, system->shown_capacity * sizeof *system->shown);
    }
    system->places[index] = system->shown_count;
    // Silent: a stale one is logged as an entity showing it is derived by itself.
    system->shown[system->shown_count++] = look_up(sprite, nullptr, &(cog_resource_state){});
}

// Fills system->shown with the sprites the count chunks show.
static void find_shown(scene_sprites *system, const cog_chunk *chunks, uint32_t count) {
    system->shown_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        const cog_sprite *sprites = cog_chunk_column(&chunks[i], SPRITE_TERM);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            if (row && sprites[row].sprite.id == sprites[row - 1].sprite.id) continue;
            if (!shown_at(system, sprites[row].sprite)) add_shown(system, sprites[row].sprite);
        }
    }
}

// What scene gives every entity showing a sprite.
typedef struct common {
    cog_mesh mesh;
    cog_material material;
} common;

static common common_get(void) {
    return (common){quad(), scene_kept_material(sprite_shader())};
}

// What an entity's derived components differ in from what its sprite asks for.
enum { DATA_CHANGES = 1, MESH_CHANGES = 2, MATERIAL_CHANGES = 4, ATLAS_CHANGES = 8 };

// Which of what an entity has, showing sprite, looked up as shown, is to be written: *data, all's mesh and material and
// shown's atlas.
static inline uint32_t find_changes(const cog_sprite *sprite, const shown_sprite *shown, const common *all, derived has,
                                    cog_sprite_data *data) {
    *data = shown->data;
    data->color = sprite->color;
    if (sprite->size.x != 0 || sprite->size.y != 0) {
        data->size = sprite->size;
        data->flags &= ~scene_sprite_design_size;
    }
    uint32_t changes = 0;
    if (!has.data || memcmp(has.data, data, sizeof *data)) changes |= DATA_CHANGES;
    if (!has.mesh || (changes && has.mesh->id != all->mesh.id)) changes |= MESH_CHANGES;
    if (!has.material ||
        (has.material->id != all->material.id && (!has.material->id || scene_material_kept(*has.material))))
        changes |= MATERIAL_CHANGES;
    if (!has.atlas || memcmp(has.atlas, &shown->atlas, sizeof shown->atlas)) changes |= ATLAS_CHANGES;
    return changes;
}

// The changed chunks being derived in place, and the version they are stamped at.
typedef struct in_place {
    const scene_sprites *system;
    const cog_world_head *world;
    const cog_chunk *chunks;
    common all;
    uint64_t version;
    bool *left; // by chunk: whether it is left, or rows of it, to be derived one by one
} in_place;

// Derives chunk's rows whose sprites are placed: false where it left any, or the whole of a chunk that lacks a column.
static bool derive_in_place(const in_place *d, const cog_chunk *chunk) {
    const cog_sprite *sprites = cog_chunk_column(chunk, SPRITE_TERM);
    // Read-only to the query, so its own writes stamp nothing but the stamps below.
    cog_mesh *meshes = cog_chunk_column(chunk, MESH_TERM);
    cog_material *materials = cog_chunk_column(chunk, MATERIAL_TERM);
    cog_sprite_data *data = cog_chunk_column(chunk, DATA_TERM);
    scene_atlas *atlases = cog_chunk_column(chunk, ATLAS_TERM);
    if (!meshes || !materials || !data || !atlases) return false;
    bool whole = true;
    uint32_t changed = 0;
    const shown_sprite *shown = nullptr;
    for (uint32_t row = 0; row < chunk->count; row++) {
        const cog_sprite *sprite = &sprites[row];
        if (!row || sprite->sprite.id != sprites[row - 1].sprite.id) shown = shown_at(d->system, sprite->sprite);
        if (!shown->placed) {
            whole = false;
            continue;
        }
        cog_sprite_data own;
        derived has = {&meshes[row], &materials[row], &data[row], &atlases[row]};
        uint32_t changes = find_changes(sprite, shown, &d->all, has, &own);
        if (changes & DATA_CHANGES) data[row] = own;
        if (changes & MESH_CHANGES) meshes[row] = d->all.mesh;
        if (changes & MATERIAL_CHANGES) materials[row] = d->all.material;
        if (changes & ATLAS_CHANGES) atlases[row] = shown->atlas;
        changed |= changes;
    }
    const cog_table *table = cog_world_record(d->world, cog_chunk_ids(chunk)[0])->table;
    if (changed & DATA_CHANGES) cog_chunk_stamp(table, chunk->base, scene_components.sprite_data, d->version);
    if (changed & MESH_CHANGES) cog_chunk_stamp(table, chunk->base, scene_components.mesh, d->version);
    if (changed & MATERIAL_CHANGES) cog_chunk_stamp(table, chunk->base, scene_components.material, d->version);
    if (changed & ATLAS_CHANGES) cog_chunk_stamp(table, chunk->base, scene_components.atlas, d->version);
    return whole;
}

// Those from first to end, each chunk written and stamped by the one thread that takes it.
static void derive_chunks_in_place(void *payload, uint32_t first, uint32_t end) {
    const in_place *d = payload;
    for (uint32_t i = first; i < end; i++) d->left[i] = !derive_in_place(d, &d->chunks[i]);
}

// What deriving an entity's sprite came to.
typedef enum outcome {
    DERIVED, // it draws its sprite, or nothing where it has none
    WAITS,   // its sprite is not placed yet
} outcome;

// Gives entity of world the size bytes of value as its component: in place where it has it, stamping that column of its
// chunk alone, else through buffer: true where it recorded it.
static bool give(cog_world world, cog_command_buffer buffer, cog_entity entity, cog_component component, bool has,
                 const void *value, size_t size) {
    if (has) memcpy(ecs_api->entity_write(world, entity, component), value, size);
    else ecs_api->command_buffer_add(buffer, &entity, 1, component, value);
    return !has;
}

// Gives entity of world, carrying sprite and has, what it needs to draw it, what it lacks through buffer: true where it
// recorded any.
static bool derive(cog_world world, cog_command_buffer buffer, cog_entity entity, const cog_sprite *sprite, derived has,
                   outcome *result) {
    *result = DERIVED;
    cog_resource_state state;
    // A stale sprite fails the update; one that failed was logged where it failed.
    shown_sprite shown = look_up(sprite->sprite, call, &state);
    if (!shown.placed) {
        if (!sprite->sprite.id || state == COG_RESOURCE_FAILED) return strip(buffer, entity, has);
        *result = WAITS;
        if (!has.mesh) return false;
        ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.mesh);
        return true;
    }
    common all = common_get();
    cog_sprite_data data;
    uint32_t changes = find_changes(sprite, &shown, &all, has, &data);
    bool any = false;
    if (changes & DATA_CHANGES)
        any |= give(world, buffer, entity, scene_components.sprite_data, has.data, &data, sizeof data);
    if (changes & MESH_CHANGES)
        any |= give(world, buffer, entity, scene_components.mesh, has.mesh, &all.mesh, sizeof all.mesh);
    if (changes & MATERIAL_CHANGES)
        any |= give(world, buffer, entity, scene_components.material, has.material, &all.material, sizeof all.material);
    if (changes & ATLAS_CHANGES)
        any |= give(world, buffer, entity, scene_components.atlas, has.atlas, &shown.atlas, sizeof shown.atlas);
    return any;
}

static derived derived_of(cog_world world, cog_entity entity) {
    return (derived){ecs_api->entity_read(world, entity, scene_components.mesh),
                     ecs_api->entity_read(world, entity, scene_components.material),
                     ecs_api->entity_read(world, entity, scene_components.sprite_data),
                     ecs_api->entity_read(world, entity, scene_components.atlas)};
}

// Derives chunk's entities one by one, listing those that wait: true where it recorded any into buffer.
static bool derive_rows(scene_sprites *system, const cog_world_head *world, cog_command_buffer buffer,
                        const cog_chunk *chunk) {
    const cog_sprite *sprites = cog_chunk_column(chunk, SPRITE_TERM);
    const cog_mesh *meshes = cog_chunk_column(chunk, MESH_TERM);
    const cog_material *materials = cog_chunk_column(chunk, MATERIAL_TERM);
    const cog_sprite_data *data = cog_chunk_column(chunk, DATA_TERM);
    const scene_atlas *atlases = cog_chunk_column(chunk, ATLAS_TERM);
    bool recorded = false;
    for (uint32_t row = 0; row < chunk->count; row++) {
        cog_entity entity = cog_chunk_ids(chunk)[row];
        derived has = {meshes ? &meshes[row] : nullptr, materials ? &materials[row] : nullptr,
                       data ? &data[row] : nullptr, atlases ? &atlases[row] : nullptr};
        outcome result;
        recorded |= derive(system->world, buffer, entity, &sprites[row], has, &result);
        if (result == WAITS) scene_waiting_add(&system->waiting, world->next_index, entity);
    }
    return recorded;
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
    if (count) {
        cog_arena *arena = core_api->get_thread_arena();
        size_t mark = core_api->arena_mark(arena);
        bool *left = COG_ARENA_ALLOC_ARRAY(arena, bool, count);
        find_shown(system, chunks, count);
        in_place d = {system, world, chunks, common_get(), ecs_api->world_take_version(system->world), left};
        scene_split_chunks(count, derive_chunks_in_place, &d);
        for (uint32_t i = 0; i < count; i++)
            if (left[i]) recorded |= derive_rows(system, world, buffer, &chunks[i]);
        core_api->arena_reset_to(arena, mark);
    }
    if (recorded) ecs_api->command_buffer_apply(buffer, call);
}

cog_box scene_flipbook_bounds(const cog_sprite_data *sprite, const cog_animation_state *playing, cog_box bounds,
                              const char *call) {
    uint32_t count = 0;
    const scene_flipbook_frame *frames = scene_flipbook_of(playing, &count, call);
    if (!frames) return scene_sprite_place(bounds, sprite->size, sprite->pivot);
    bool design_size = sprite->flags & scene_sprite_design_size;
    cog_box widest = {{INFINITY, INFINITY, bounds.min.z}, {-INFINITY, -INFINITY, bounds.max.z}};
    for (uint32_t i = 0; i < count; i++) {
        const uint16_t *own = frames[i].design_size;
        cog_vec2 size = design_size ? (cog_vec2){own[0], own[1]} : sprite->size;
        cog_box placed = scene_sprite_place(bounds, size, frames[i].pivot);
        widest.min.x = fminf(widest.min.x, placed.min.x);
        widest.min.y = fminf(widest.min.y, placed.min.y);
        widest.max.x = fmaxf(widest.max.x, placed.max.x);
        widest.max.y = fmaxf(widest.max.y, placed.max.y);
    }
    return widest;
}
