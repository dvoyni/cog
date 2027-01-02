// What scene's tests that run the engine share, whichever gfx they compose on: a cog_test_run of a 640 by 200 target,
// whose render callback updates one scene and renders it through the forward pipeline, the scene's camera entity, an
// entity drawing the quad, sprite and text entities and the writes and buffers that change them, stepping until a
// shader and scene's variants, a sprite, or an id, are ready, reads held until released, a shader drawing each entity
// in its instance component's colour, and the passes the inspection hook kept and whether it saw an entity drawn. What
// reads the target, or waits for a GPU's answers, is in offscreen.h.

#pragma once

#include "gfx/builtin/base/base.h"
#include "gfx/resources.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "test.h"

#include <stdio.h>

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// The target: its centre is the world's origin under the camera, one unit a pixel, +Y up.
constexpr int32_t target_width = 640, target_height = 200;

static inline void run_offscreen(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {target_width, target_height}}, body,
                                 nullptr));
}

// The scene the render callback updates, then draws through the forward pipeline, its world and its camera.
static cog_scene scene;
static cog_world scene_world;
static cog_entity scene_camera;

static inline void draw_scene(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    scene_api->render_forward(scene, target);
}

// An entity of scene_world made with count components of values.
static inline cog_entity make_entity(const cog_component *components, const void *const *values, uint32_t count) {
    return entity_in(scene_world, components, values, count);
}

// Makes the scene, with an orthographic camera of height 0 at the origin clearing to clear.
static inline void make_scene_clearing_to(cog_color clear) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    const cog_transform transform = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = clear};
    scene_camera = make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                               (const void *const[]){&transform, &camera}, 2);
}

// A node under parent, a root for {0}, last among its children, drawing the quad, 100 by 100, at x, y, with material,
// the default for {0}.
static inline cog_entity square(cog_entity parent, float x, float y, cog_material material) {
    const cog_transform transform = {{x, y, 0}, cog_quat_identity(), {100, 100, 1}};
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/quad");
    const cog_node node = {.parent = parent};
    cog_component components[4] = {scene_api->node_component(), scene_api->transform_component(), scene_api->mesh_component(),
                                   scene_api->material_component()};
    const void *values[4] = {&node, &transform, &mesh, &material};
    return make_entity(components, values, material.id ? 4 : 3);
}

// Sets one field of how levels of detail are picked, and leaves the others.
#define CHANGE_DETAIL(field, value)                                                                                    \
    do {                                                                                                               \
        cog_detail_settings changed_ = scene_api->get_detail_settings();                                               \
        changed_.field = (value);                                                                                      \
        scene_api->set_detail_settings(&changed_);                                                                     \
    } while (0)

// Steps while a variant a render asked for is pending.
static inline bool step_until_variants_ready(void) {
    while (scene_variants_pending())
        if (!platform_api->test_step()) return false;
    return true;
}

// Steps until shader is ready, then once more, so the materials made with it are too and a render asks for the
// variants it draws through, then until those are ready, so the next render draws with them, but for what a GPU has
// yet to answer, which offscreen.h's settle_shader waits for.
static inline bool step_until_shader_ready(cog_gfx_shader shader) {
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return platform_api->test_step() && step_until_variants_ready();
}

// Steps until mesh is ready.
static inline bool step_until_mesh_ready(cog_mesh mesh) {
    while (!scene_mesh_ready(mesh, "test"))
        if (!platform_api->test_step()) return false;
    return true;
}

// Steps until sprite is ready, then step_until_shader_ready for cog:shaders/sprite, so a render draws it.
static inline bool step_until_sprite_ready(cog_gfx_sprite sprite) {
    while (state_of(sprite.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return step_until_shader_ready(gfx_api->shader_get("cog:shaders/sprite"));
}

// Reads under "held", each held until release_read completes it: a file system mounted by mount_held.
static struct {
    cog_mutex lock;
    bool asked;
    cog_fs_request request;
} held;

static inline void hold_read(void *, cog_fs_request request, const char *) {
    core_api->mutex_lock(&held.lock);
    held.asked = true;
    held.request = request;
    core_api->mutex_unlock(&held.lock);
}

static inline void answer_none(void *, cog_fs_request request, const char *) {
    fs_api->complete(request, COG_FS_NOT_FOUND);
}

static inline void mount_held(void) {
    cog_fs fs = fs_api->create(&(cog_fs_reader){.read = hold_read, .stat = answer_none, .list = answer_none}, nullptr);
    fs_api->mount_read_only(fs, "held", 10);
}

// Steps until a held read is asked, then completes it with 4 bytes.
static inline bool release_read(void) {
    for (;;) {
        core_api->mutex_lock(&held.lock);
        bool asked = held.asked;
        held.asked = false;
        core_api->mutex_unlock(&held.lock);
        if (asked) break;
        if (!platform_api->test_step()) return false;
    }
    fs_api->complete_read(held.request, COG_FS_OK, (cog_bytes){"held", 4});
    return true;
}

// A sprite entity of world, outside the tree, drawing sprite at size, {0, 0} its pixel size, in white, at x, y: created
// through a buffer drained at once.
static inline cog_entity sprite_entity(cog_world world, cog_gfx_sprite sprite, cog_vec2 size, float x, float y) {
    const cog_transform transform = {{x, y, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_sprite value = {sprite, size, {255, 255, 255, 255}};
    const cog_component components[] = {scene_api->transform_component(), scene_api->sprite_component()};
    const void *values[] = {&transform, &value};
    cog_entity entity;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, 2, &entity);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return entity;
}

// A text entity of world, outside the tree, showing text in color at x, y: created through a buffer drained at once.
static inline cog_entity text_entity(cog_world world, cog_gfx_text text, cog_color color, float x, float y) {
    const cog_transform transform = {{x, y, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_text value = {.text = text, .color = color};
    const cog_component components[] = {scene_api->transform_component(), scene_api->text_component()};
    const void *values[] = {&transform, &value};
    cog_entity entity;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, 2, &entity);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return entity;
}

// Writes entity's cog_sprite's sprite and size, which it carries.
static inline void write_sprite(cog_world world, cog_entity entity, cog_gfx_sprite sprite, cog_vec2 size) {
    cog_sprite *value = ecs_api->entity_write(world, entity, scene_api->sprite_component());
    value->sprite = sprite;
    value->size = size;
}

static inline void write_sprite_color(cog_world world, cog_entity entity, cog_color color) {
    ((cog_sprite *)ecs_api->entity_write(world, entity, scene_api->sprite_component()))->color = color;
}

// Gives entity of scene_world a cog_draw_order of order.
static inline void set_draw_order(cog_entity entity, int32_t order) {
    put(scene_world, entity, scene_api->draw_order_component(), &(cog_draw_order){order});
}

// Writes entity's cog_transform, which it carries: at x, y, scaled by scale.
static inline void write_transform(cog_world world, cog_entity entity, float x, float y, cog_vec3 scale) {
    *(cog_transform *)ecs_api->entity_write(world, entity, scene_api->transform_component()) =
        (cog_transform){{x, y, 0}, cog_quat_identity(), scale};
}

// Records into a buffer, drained at once, the addition of entity's component, of value, where add is set, else its
// removal.
static inline void change_component(cog_world world, cog_entity entity, cog_component component, const void *value,
                                    bool add) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    if (add) ecs_api->command_buffer_add(buffer, &entity, 1, component, value);
    else ecs_api->command_buffer_remove(buffer, &entity, 1, component);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

// Steps while id reads PENDING. Never a cog: id, which reads READY by its id alone: settle_embedded reads one.
static inline bool settle_id(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

// The state of what embedded id, a cog: id, holds, read through its handle as type: the id alone reads READY, always
// loaded, while what it holds may be pending, as until there is a device, or as a device loss's reload leaves it.
static inline cog_resource_state embedded_get_state(const char *id, const cog_resource_type *type) {
    return state_of(core_api->resource_id(id).id, type);
}

// Steps while what embedded id holds reads PENDING through its handle as type.
static inline bool settle_embedded(const char *id, const cog_resource_type *type) {
    while (embedded_get_state(id, type) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

// Draws each entity of the color pass in the linear colour of its instance component, a vec4f.
[[maybe_unused]] static const char colored_wgsl[] =
    "#include cog:wgsl/scene\n"
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) i: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f { return instances[cog_slot(in.i)]; }\n";

static inline cog_light *write_light(cog_entity light) {
    return ecs_api->entity_write(scene_world, light, scene_api->light_component());
}

// Has each shadow's map drawn in every frame, for a test that looks at the passes that draw them.
static inline void redraw_every_map(void) {
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.always_redraw = true;
    scene_api->set_shadow_settings(&settings);
}

// The passes the last frame that drew any drew, read through scene's inspection hook, failing the test unless there
// are count.
static inline const scene_inspected_pass *passes_drawn(uint32_t count) {
    uint32_t drawn;
    const scene_inspected_pass *passes = scene_inspection(&drawn);
    char message[64];
    snprintf(message, sizeof message, "%u passes drawn, not %u", drawn, count);
    return test_check(drawn == count, __FILE__, __LINE__, message) ? passes : nullptr;
}

// The first of pass's draws that has entity, NULL for none, and for no pass.
static inline const scene_inspected_draw *find_draw(const scene_inspected_pass *pass, cog_entity entity) {
    for (uint32_t d = 0; pass && d < pass->draw_count; d++)
        for (uint32_t i = 0; i < pass->draws[d].instance_count; i++)
            if (same_entity(pass->draws[d].entities[i], entity)) return &pass->draws[d];
    return nullptr;
}

// Its mesh where pass draws entity, 0 where it does not.
static inline uint64_t find_drawn_mesh(const scene_inspected_pass *pass, cog_entity entity) {
    const scene_inspected_draw *draw = find_draw(pass, entity);
    return draw ? draw->mesh.id : 0;
}

// Whether entity was drawn by the last frame, as the inspection hook saw it.
[[maybe_unused]] static bool was_drawn(cog_entity entity) {
    uint32_t count;
    const scene_inspected_pass *passes = scene_inspection(&count);
    for (uint32_t p = 0; p < count; p++)
        for (uint32_t d = 0; d < passes[p].draw_count; d++)
            for (uint32_t i = 0; i < passes[p].draws[d].instance_count; i++)
                if (passes[p].draws[d].entities[i].index == entity.index &&
                    passes[p].draws[d].entities[i].generation == entity.generation)
                    return true;
    return false;
}
