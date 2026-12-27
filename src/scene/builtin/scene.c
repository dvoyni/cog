// Scenes over worlds (api.md, scene; architecture.md, Scene and Errors).
//
// A scene is an object over a world, one per world, which scene finds in its own list of scenes. The world knows
// nothing of it: whoever creates a scene destroys it, before its world, and a scene whose world is gone does nothing
// but log until it is destroyed. Its calls on entities write components through the scene's own command buffer and
// apply it at once, so every call after sees what they did.
//
// Scene calls are not thread-safe: the game calls them from its update, or from main() before cog_run, and render
// reads the world, never at once. So nothing here locks, and a call from a background job's item does nothing.

#include "core/builtin/core.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <string.h>

// Scene's components (architecture.md, ECS, Components), registered at the first scene_create in the process, in
// this order, its own last: 0 before.
scene_component_ids scene_components;

static const struct {
    cog_component *id;
    const char *name;
    uint32_t size;
} components[] = {
    {&scene_components.transform, "cog_transform", sizeof(cog_transform)},
    {&scene_components.node, "cog_node", sizeof(cog_node)},
    {&scene_components.visibility, "cog_visibility", sizeof(cog_visibility)},
    {&scene_components.draw_order, "cog_draw_order", sizeof(cog_draw_order)},
    {&scene_components.mesh, "cog_mesh", sizeof(cog_mesh)},
    {&scene_components.material, "cog_material", sizeof(cog_material)},
    {&scene_components.camera, "cog_camera", sizeof(cog_camera)},
    {&scene_components.light, "cog_light", sizeof(cog_light)},
    {&scene_components.sprite, "cog_sprite", sizeof(cog_sprite)},
    {&scene_components.text, "cog_text", sizeof(cog_text)},
    {&scene_components.sound_emitter, "cog_sound_emitter", sizeof(cog_sound_emitter)},
    {&scene_components.animation_state, "cog_animation_state", sizeof(cog_animation_state)},
    {&scene_components.world_transform, "cog_world_transform", sizeof(cog_world_transform)},
    {&scene_components.bounds, "cog_bounds", sizeof(cog_bounds)},
    {&scene_components.sprite_data, "cog_sprite_data", sizeof(cog_sprite_data)},
    {&scene_components.text_data, "cog_text_data", sizeof(cog_text_data)},
    {&scene_components.clip, "cog_clip", sizeof(cog_clip)},
    {&scene_components.entity, "cog_scene_entity", sizeof(scene_gpu_entity)},
    {&scene_components.atlas, "cog_scene_atlas", sizeof(scene_atlas)},
};

cog_component scene_transform_component(void) {
    return scene_components.transform;
}

cog_component scene_node_component(void) {
    return scene_components.node;
}

cog_component scene_visibility_component(void) {
    return scene_components.visibility;
}

cog_component scene_draw_order_component(void) {
    return scene_components.draw_order;
}

cog_component scene_mesh_component(void) {
    return scene_components.mesh;
}

cog_component scene_material_component(void) {
    return scene_components.material;
}

cog_component scene_camera_component(void) {
    return scene_components.camera;
}

cog_component scene_light_component(void) {
    return scene_components.light;
}

cog_component scene_sprite_component(void) {
    return scene_components.sprite;
}

cog_component scene_text_component(void) {
    return scene_components.text;
}

cog_component scene_sound_emitter_component(void) {
    return scene_components.sound_emitter;
}

cog_component scene_animation_state_component(void) {
    return scene_components.animation_state;
}

cog_component scene_world_transform_component(void) {
    return scene_components.world_transform;
}

cog_component scene_bounds_component(void) {
    return scene_components.bounds;
}

cog_component scene_sprite_data_component(void) {
    return scene_components.sprite_data;
}

cog_component scene_text_data_component(void) {
    return scene_components.text_data;
}

cog_component scene_clip_component(void) {
    return scene_components.clip;
}

// Registers scene's components, once: false, failing call, where a name is taken.
static bool register_components(const char *call) {
    bool registered = true;
    for (size_t i = 0; i < sizeof components / sizeof *components; i++) {
        if (!*components[i].id) *components[i].id = ecs_api->component_register(components[i].name, components[i].size);
        registered &= *components[i].id != 0;
    }
    if (!registered) core_api->fail_at_call(call, "a name of scene's components is a component's name already");
    return registered;
}

typedef struct scene {
    cog_scene handle;
    cog_world world;
    cog_command_buffer buffer;
    scene_tree tree;
    scene_derived *derived;
    scene_entities *entities;
    scene_sprites *sprites;
    scene_texts *texts;
    scene_sounds *sounds;
    cog_query queries[SCENE_QUERY_COUNT];
    scene_render *render;
    scene_debug debug;
} scene;

static cog_handles scenes = {.name = "scene"};

// The live scenes in the order they were created, which the default render draws them in, and which a world's scene
// is found in.
static struct {
    scene **scenes;
    uint32_t count, capacity;
} created;

// False, failing call, on a background job's item.
static bool usable(const char *call) {
    if (!cog_job_in_background_item()) return true;
    core_api->fail_at_call(call, "scene calls do nothing in a background job");
    return false;
}

// s's world, NULL where it is gone, failing call, where given.
static const cog_world_head *world_of(const scene *s, const char *call) {
    const cog_world_head *world = ecs_api->world_head(s->world, nullptr);
    if (!world && call)
        core_api->fail_at_call(call, "the world 0x%016" PRIx64 " of scene 0x%016" PRIx64 " is destroyed", s->world.id,
                         s->handle.id);
    return world;
}

// The scene id names whose world lives, or NULL: silently for 0, failing call otherwise. From any thread.
static scene *live_scene(cog_scene id, const char *call) {
    scene *s = cog_handle_get(&scenes, id.id, call, nullptr);
    return s && world_of(s, call) ? s : nullptr;
}

// live_scene for a scene call, which a background job's item may not make.
static scene *find_scene(cog_scene id, const char *call) {
    return id.id && usable(call) ? live_scene(id, call) : nullptr;
}

// The scene over world, NULL for none.
static scene *scene_over(cog_world world) {
    for (uint32_t i = 0; i < created.count; i++)
        if (created.scenes[i]->world.id == world.id) return created.scenes[i];
    return nullptr;
}

// Applies what s's buffer holds, at once.
static void apply(scene *s) {
    ecs_api->command_buffer_apply(s->buffer, "scene_api->update");
}

// Sets entity's component to value, adding it where it lacks it, or removes it for a NULL value, at once.
static void put(scene *s, cog_entity entity, cog_component component, const void *value) {
    if (value) ecs_api->command_buffer_set_or_add(s->buffer, &entity, 1, component, value);
    else ecs_api->command_buffer_remove(s->buffer, &entity, 1, component);
    apply(s);
}

// Scenes.

cog_scene scene_create(cog_world world) {
    if (!world.id || !usable("scene_api->create")) return (cog_scene){};
    if (!ecs_api->world_head(world, "scene_api->create")) return (cog_scene){};
    const scene *over = scene_over(world);
    if (over) {
        core_api->fail_at_call("scene_api->create", "world 0x%016" PRIx64 " has a scene already, scene 0x%016" PRIx64, world.id,
                         over->handle.id);
        return (cog_scene){};
    }
    if (!register_components("scene_api->create")) return (cog_scene){};
    scene_embed();
    scene *s = core_api->alloc_zero(sizeof *s);
    s->handle = (cog_scene){core_api->handle_make(&scenes, s)};
    s->world = world;
    s->buffer = ecs_api->world_get_command_buffer(world);
    scene_tree_make(&s->tree, world);
    s->derived = scene_derived_make(world);
    s->entities = scene_entities_make(world);
    s->sprites = scene_sprites_make(world);
    s->texts = scene_texts_make(world);
    s->sounds = scene_sounds_make(world);
    // The terms of the queries cameras, lights and picking keep.
    const struct {
        cog_term terms[3];
        uint32_t count;
    } query_terms[SCENE_QUERY_COUNT] = {
        [SCENE_QUERY_CAMERAS] = {{{scene_components.camera, COG_TERM_READONLY}}, 1},
        [SCENE_QUERY_LIGHTS] = {{{scene_components.light, COG_TERM_READONLY},
                                 {scene_components.world_transform, COG_TERM_READONLY}},
                                2},
        [SCENE_QUERY_PICKS] = {{{scene_components.bounds, COG_TERM_READONLY},
                                {scene_components.world_transform, COG_TERM_READONLY},
                                {scene_components.visibility, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
                               3},
    };
    for (scene_query which = 0; which < SCENE_QUERY_COUNT; which++)
        s->queries[which] = ecs_api->query_create(world, query_terms[which].terms, query_terms[which].count);
    s->render = scene_render_make(world);
    s->debug.layers = UINT32_MAX;
    if (created.count == created.capacity) {
        created.capacity = created.capacity ? created.capacity * 2 : 4;
        created.scenes = core_api->realloc(created.scenes, created.capacity * sizeof *created.scenes);
    }
    created.scenes[created.count++] = s;
    return s->handle;
}

void scene_destroy(cog_scene id) {
    if (!id.id || !usable("scene_api->destroy")) return;
    scene *s = core_api->handle_retire(&scenes, id.id, "scene_api->destroy");
    if (!s) return;
    uint32_t i = 0;
    while (created.scenes[i] != s) i++;
    memmove(&created.scenes[i], &created.scenes[i + 1], (--created.count - i) * sizeof *created.scenes);
    // A world destroyed took the buffer and the queries with it.
    if (world_of(s, nullptr)) ecs_api->command_buffer_discard(s->buffer);
    scene_tree_free(&s->tree, s->world);
    scene_derived_free(s->derived);
    scene_entities_free(s->entities);
    scene_sprites_free(s->sprites);
    scene_texts_free(s->texts);
    scene_sounds_free(s->sounds);
    for (scene_query which = 0; which < SCENE_QUERY_COUNT; which++) scene_query_destroy(s->world, s->queries[which]);
    scene_render_free(s->render);
    scene_debug_free(&s->debug);
    core_api->free(s);
}

scene_tree *scene_tree_of(cog_world world, const char *call) {
    scene *s = scene_over(world);
    if (s) return &s->tree;
    core_api->fail_at_call(call, "world 0x%016" PRIx64 " has no scene", world.id);
    return nullptr;
}

scene_tree *scene_get_tree(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? &s->tree : nullptr;
}

void scene_query_destroy(cog_world world, cog_query query) {
    if (ecs_api->world_head(world, nullptr)) ecs_api->query_destroy(query);
}

void scene_sprites_derive(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) scene_sprites_update(s->sprites, s->buffer);
}

void scene_texts_derive(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) scene_texts_update(s->texts, s->buffer);
}

void scene_texts_sync(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) scene_texts_upload(s->texts);
}

void scene_settle_components(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (!s) return;
    scene_entities_strip(s->entities, s->buffer);
    scene_derived_give(s->derived, s->buffer);
}

void scene_derive(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) scene_derived_update(s->derived, s->buffer);
}

void scene_entities_derive(cog_scene id, const scene_animation_data *data, const char *call) {
    scene *s = find_scene(id, call);
    if (s) scene_entities_update(s->entities, data);
}

void scene_sounds_follow(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) scene_sounds_update(s->sounds, id);
}

bool scene_entity_get(cog_scene id, cog_entity entity, cog_component component, const void **value,
                      const char *call) {
    scene *s = find_scene(id, call);
    const cog_world_head *world = s ? world_of(s, call) : nullptr;
    const cog_record *record = world ? cog_world_record(world, entity) : nullptr;
    if (!record || !record->table) return false;
    *value = cog_record_value(record, component);
    return true;
}

void scene_entity_put(cog_scene id, cog_entity entity, cog_component component, const void *value) {
    scene *s = find_scene(id, nullptr);
    if (s) put(s, entity, component, value);
}

void scene_render_default(cog_gfx_texture target) {
    for (uint32_t i = 0; i < created.count; i++)
        if (world_of(created.scenes[i], nullptr)) scene_render_forward(created.scenes[i]->handle, target);
}

cog_world scene_get_world(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? s->world : (cog_world){};
}

cog_query scene_get_query(cog_scene id, scene_query which, const char *call) {
    scene *s = find_scene(id, call);
    return s ? s->queries[which] : (cog_query){};
}

scene_render *scene_get_render(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? s->render : nullptr;
}

scene_debug *scene_get_debug(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? &s->debug : nullptr;
}

bool scene_is_live(cog_scene id, const char *call) {
    return live_scene(id, call);
}

// Waiting entities.

void scene_waiting_add(scene_waiting *waiting, uint32_t index_count, cog_entity entity) {
    if (index_count > waiting->listed_capacity) {
        uint32_t capacity = waiting->listed_capacity ? waiting->listed_capacity : 64;
        while (capacity < index_count) capacity *= 2;
        waiting->listed = core_api->realloc(waiting->listed, capacity * sizeof *waiting->listed);
        memset(waiting->listed + waiting->listed_capacity, 0,
               (capacity - waiting->listed_capacity) * sizeof *waiting->listed);
        waiting->listed_capacity = capacity;
    }
    if (waiting->listed[entity.index] == entity.generation) return;
    waiting->listed[entity.index] = entity.generation;
    if (waiting->count == waiting->capacity) {
        waiting->capacity = waiting->capacity ? waiting->capacity * 2 : 16;
        waiting->entities = core_api->realloc(waiting->entities, waiting->capacity * sizeof *waiting->entities);
    }
    waiting->entities[waiting->count++] = entity;
}

uint32_t scene_waiting_take(scene_waiting *waiting) {
    uint32_t count = waiting->count;
    for (uint32_t i = 0; i < count; i++) waiting->listed[waiting->entities[i].index] = 0;
    waiting->count = 0;
    return count;
}

void scene_waiting_free(scene_waiting *waiting) {
    core_api->free(waiting->entities);
    core_api->free(waiting->listed);
    *waiting = (scene_waiting){};
}

// ---- chunks over threads

// A split being run, chunks_an_item to an item.
typedef struct split {
    void (*fn)(void *payload, uint32_t first, uint32_t end);
    void *payload;
    uint32_t count;
} split;

// Some thousands of entities: work enough to be worth another thread.
constexpr uint32_t chunks_an_item = 64;

static bool run_item(void *payload, uint32_t index) {
    const split *s = payload;
    uint32_t first = index * chunks_an_item;
    s->fn(s->payload, first, s->count - first > chunks_an_item ? first + chunks_an_item : s->count);
    return true;
}

void scene_split_chunks(uint32_t count, void (*fn)(void *payload, uint32_t first, uint32_t end), void *payload) {
    if (count <= chunks_an_item) {
        if (count) fn(payload, 0, count);
        return;
    }
    split s = {fn, payload, count};
    cog_job job = core_api->job_run(run_item, &s, (count - 1) / chunks_an_item + 1, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
}
