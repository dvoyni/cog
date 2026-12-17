// Scenes over worlds (api.md, scene; architecture.md, Scene and Errors).
//
// A scene is an object over a world, one per world, kept in the world so that destroying the world destroys it. Its
// calls on entities write components through the scene's own command buffer and apply it at once, so every call after
// sees what they did.
//
// Scene calls are not thread-safe: the game calls them from its update, or from main() before cog_run, and render
// reads the world, never at once. So nothing here locks, and a call from a background job's item does nothing.

#include "core/core.h"
#include "ecs/ecs.h"
#include "scene/scene.h"
#include "cog.h"

#include <inttypes.h>
#include <string.h>

// The terms of the queries cameras, lights and picking keep.
static const struct {
    cog_term terms[3];
    uint32_t count;
} query_terms[COG_SCENE_QUERY_COUNT] = {
    [COG_SCENE_QUERY_CAMERAS] = {{{COG_CAMERA, COG_TERM_READONLY}}, 1},
    [COG_SCENE_QUERY_LIGHTS] = {{{COG_LIGHT, COG_TERM_READONLY}, {COG_WORLD_TRANSFORM, COG_TERM_READONLY}}, 2},
    [COG_SCENE_QUERY_PICKS] = {{{COG_BOUNDS, COG_TERM_READONLY},
                                {COG_WORLD_TRANSFORM, COG_TERM_READONLY},
                                {COG_VISIBILITY, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
                               3},
};

typedef struct scene {
    cog_scene handle;
    cog_world world;
    ecs_world *ecs; // the world's, live while the scene is
    cog_command_buffer buffer;
    cog_scene_derived *derived;
    cog_scene_sprites *sprites;
    cog_scene_texts *texts;
    cog_scene_sounds *sounds;
    cog_query queries[COG_SCENE_QUERY_COUNT];
    cog_scene_render *render;
    cog_scene_debug debug;
} scene;

static cog_handles scenes = {.name = "scene"};

// The live scenes in the order they were created, which the default render draws them in.
static struct {
    scene **scenes;
    uint32_t count, capacity;
} created;

// False, failing call, on a background job's item.
static bool usable(const char *call) {
    if (!cog_job_in_background_item()) return true;
    cog_fail_at_call(call, "scene calls do nothing in a background job");
    return false;
}

// The scene id names, or NULL: silently for 0, failing call otherwise.
static scene *find_scene(cog_scene id, const char *call) {
    if (!id.id || !usable(call)) return nullptr;
    return cog_handle_get(&scenes, id.id, call, nullptr);
}

// Applies what s's buffer holds, at once.
static void apply(scene *s) {
    ecs_command_buffer_apply(s->buffer, "cog_scene_update");
}

// Sets entity's component to value, adding it where it lacks it, or removes it for a NULL value, at once.
static void put(scene *s, cog_entity entity, cog_component component, const void *value) {
    if (value) cog_command_buffer_set_or_add(s->buffer, &entity, 1, component, value);
    else cog_command_buffer_remove(s->buffer, &entity, 1, component);
    apply(s);
}

// Scenes.

// Destroys the scene of a world being destroyed.
static void destroy_with_world(void *payload) {
    cog_scene_destroy(((scene *)payload)->handle);
}

cog_scene cog_scene_create(cog_world world) {
    if (!world.id || !usable(__func__)) return (cog_scene){};
    ecs_world *ecs = ecs_world_use(world, __func__);
    if (!ecs) return (cog_scene){};
    if (ecs->scene) {
        cog_fail_at_call(__func__, "world 0x%016" PRIx64 " has a scene already, scene 0x%016" PRIx64, world.id,
                         ((scene *)ecs->scene)->handle.id);
        return (cog_scene){};
    }
    cog_scene_embed();
    scene *s = cog_alloc_zero(sizeof *s);
    s->handle = (cog_scene){cog_handle_make(&scenes, s)};
    s->world = world;
    s->ecs = ecs;
    s->buffer = cog_world_get_command_buffer(world);
    s->derived = cog_scene_derived_make(world);
    s->sprites = cog_scene_sprites_make(world);
    s->texts = cog_scene_texts_make(world);
    s->sounds = cog_scene_sounds_make(world);
    for (cog_scene_query which = 0; which < COG_SCENE_QUERY_COUNT; which++)
        s->queries[which] = cog_query_create(world, query_terms[which].terms, query_terms[which].count);
    s->render = cog_scene_render_make(world);
    s->debug.layers = UINT32_MAX;
    ecs->scene = s;
    ecs->scene_destroy = destroy_with_world;
    if (created.count == created.capacity) {
        created.capacity = created.capacity ? created.capacity * 2 : 4;
        created.scenes = cog_realloc(created.scenes, created.capacity * sizeof *created.scenes);
    }
    created.scenes[created.count++] = s;
    return s->handle;
}

void cog_scene_destroy(cog_scene id) {
    if (!id.id || !usable(__func__)) return;
    scene *s = cog_handle_retire(&scenes, id.id, __func__);
    if (!s) return;
    uint32_t i = 0;
    while (created.scenes[i] != s) i++;
    memmove(&created.scenes[i], &created.scenes[i + 1], (--created.count - i) * sizeof *created.scenes);
    cog_command_buffer_discard(s->buffer);
    cog_scene_derived_free(s->derived);
    cog_scene_sprites_free(s->sprites);
    cog_scene_texts_free(s->texts);
    cog_scene_sounds_free(s->sounds);
    for (cog_scene_query which = 0; which < COG_SCENE_QUERY_COUNT; which++) cog_query_destroy(s->queries[which]);
    s->ecs->scene = nullptr;
    cog_scene_render_free(s->render);
    cog_scene_debug_free(&s->debug);
    cog_free(s);
}

void cog_scene_tree_settle(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) ecs_tree_settle(s->ecs);
}

void cog_scene_sprites_derive(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) cog_scene_sprites_update(s->sprites, s->buffer);
}

void cog_scene_texts_derive(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) cog_scene_texts_update(s->texts, s->buffer);
}

void cog_scene_derive(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) cog_scene_derived_update(s->derived, s->buffer);
}

void cog_scene_sounds_follow(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) cog_scene_sounds_update(s->sounds, id, s->buffer);
}

bool cog_scene_entity_get(cog_scene id, cog_entity entity, cog_component component, const void **value,
                          const char *call) {
    scene *s = find_scene(id, call);
    ecs_record *record = s ? ecs_entity_record(s->ecs, entity) : nullptr;
    if (!record || !record->table) return false;
    char *column = ecs_chunk_column(record->table, record->chunk, component);
    *value = column ? column + (size_t)record->row * ecs_component_size(component) : nullptr;
    return true;
}

void cog_scene_entity_put(cog_scene id, cog_entity entity, cog_component component, const void *value) {
    scene *s = find_scene(id, nullptr);
    if (s) put(s, entity, component, value);
}

void cog_scene_render_default(cog_gfx_texture target) {
    for (uint32_t i = 0; i < created.count; i++) cog_scene_render_forward(created.scenes[i]->handle, target);
}

cog_world cog_scene_get_world(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? s->world : (cog_world){};
}

cog_query cog_scene_get_query(cog_scene id, cog_scene_query which, const char *call) {
    scene *s = find_scene(id, call);
    return s ? s->queries[which] : (cog_query){};
}

cog_scene_render *cog_scene_get_render(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? s->render : nullptr;
}

cog_scene_debug *cog_scene_get_debug(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? &s->debug : nullptr;
}

bool cog_scene_is_live(cog_scene id, const char *call) {
    return cog_handle_get(&scenes, id.id, call, nullptr);
}

// Waiting entities.

void cog_scene_waiting_add(cog_scene_waiting *waiting, uint32_t index_count, cog_entity entity) {
    if (index_count > waiting->listed_capacity) {
        uint32_t capacity = waiting->listed_capacity ? waiting->listed_capacity : 64;
        while (capacity < index_count) capacity *= 2;
        waiting->listed = cog_realloc(waiting->listed, capacity * sizeof *waiting->listed);
        memset(waiting->listed + waiting->listed_capacity, 0,
               (capacity - waiting->listed_capacity) * sizeof *waiting->listed);
        waiting->listed_capacity = capacity;
    }
    if (waiting->listed[entity.index] == entity.generation) return;
    waiting->listed[entity.index] = entity.generation;
    if (waiting->count == waiting->capacity) {
        waiting->capacity = waiting->capacity ? waiting->capacity * 2 : 16;
        waiting->entities = cog_realloc(waiting->entities, waiting->capacity * sizeof *waiting->entities);
    }
    waiting->entities[waiting->count++] = entity;
}

uint32_t cog_scene_waiting_take(cog_scene_waiting *waiting) {
    uint32_t count = waiting->count;
    for (uint32_t i = 0; i < count; i++) waiting->listed[waiting->entities[i].index] = 0;
    waiting->count = 0;
    return count;
}

void cog_scene_waiting_free(cog_scene_waiting *waiting) {
    cog_free(waiting->entities);
    cog_free(waiting->listed);
    *waiting = (cog_scene_waiting){};
}
