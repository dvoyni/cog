// Drawing a scene (api.md, scene; architecture.md, Scene, Render pipelines, Materials and Cameras): the forward
// pipeline, a "color" pass per camera in order, each drawn by cog_scene_draw in one gfx pass, in the render callback.
//
// Group 0 of a pass is one buffer made for it, filled before its draws and let go once the pass ends, since WebGPU
// applies a frame's buffer writes before its draws: the scene's data, the lights, the animation data, then the
// material instance data of each node drawn that has some, cut to its material's instance_size, with zeroed room the
// rest share, and each node drawn, each at an offset WebGPU can bind. Each draw binds its node's ranges, so its nodes and instances start at index 0, and its material's group 1
// where the material changes. The scene's time, ambient light, lights and animations read zero until their tickets
// fill them (#1550, #1556, #1561); culling, sorting and batching are #1551's, and depth #1552's.

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>
#include <string.h>

// cog:wgsl/scene's structs, as WGSL lays them out.
typedef struct gpu_scene {
    cog_mat4 view, projection;
    cog_vec3 camera_position;
    float time;
    cog_vec3 ambient_light;
    uint32_t light_count;
} gpu_scene;

typedef struct gpu_animation {
    uint32_t data_offset;
    float start, speed, duration;
    uint32_t looping;
} gpu_animation;

typedef struct gpu_node {
    cog_mat4 world;
    uint32_t layers;
    gpu_animation animation, previous_animation;
    float fade_start, fade_length;
    uint32_t padding[3];
} gpu_node;

static_assert(sizeof(gpu_scene) == 160);
static_assert(sizeof(gpu_node) == 128);

constexpr uint32_t light_size = 64, animation_data_size = 16;

// WebGPU's default minimum offset alignment for uniform and storage bindings, which every device accepts.
constexpr uint32_t binding_alignment = 256;

// Where group 0's ranges start in a pass's buffer; the nodes follow the instance data.
constexpr uint32_t lights_at = binding_alignment, animation_data_at = 2 * binding_alignment,
                   instances_at = 3 * binding_alignment;

static uint32_t aligned(uint32_t size, uint32_t to) {
    return (size + to - 1) / to * to;
}

// A node to draw: its pipeline, material and mesh, its world transform, its instance data, cut to its material's
// instance_size, and the range of the pass's buffer its instance binding reads.
typedef struct draw {
    cog_gfx_pipeline pipeline;
    cog_material material;
    const cog_scene_mesh *mesh;
    cog_mat4 world;
    uint32_t layers;
    cog_bytes instance;
    uint32_t instance_size;          // its material's
    uint32_t instance_at, instance_room;
} draw;

// What a pass draws from: its view and projection, and the layers it draws.
typedef struct view {
    cog_mat4 view, projection;
    cog_vec3 position;
    uint32_t layers;
} view;

// pass's view, false, failing call, when its camera node has no camera or is in another scene.
static bool view_of(cog_scene scene, const cog_scene_pass *pass, const char *call, view *v) {
    if (!pass->camera_node.id) {
        cog_mat4 world = cog_mat4_invert(pass->view);
        *v = (view){pass->view, pass->projection, {world.m[12], world.m[13], world.m[14]}, pass->layers};
        return true;
    }
    const cog_camera *camera = cog_scene_get_record(pass->camera_node, COG_SCENE_CAMERA, call);
    if (!camera) {
        if (cog_node_is_valid(pass->camera_node)) cog_fail_at_call(call, "pass->camera_node has no camera");
        return false;
    }
    if (cog_node_get_scene(pass->camera_node).id != scene.id) {
        cog_fail_at_call(call, "pass->camera_node is in another scene");
        return false;
    }
    // Only the render callback's target is drawn into yet; render targets come with gfx's (#1523, #1524). A camera's
    // viewport waits for gfx's viewports (#1531).
    cog_size size = cog_gfx_target_size();
    if (size.w <= 0 || size.h <= 0) return false;
    cog_mat4 world = cog_node_get_world_transform(pass->camera_node);
    *v = (view){
        .view = cog_mat4_invert(world),
        .projection = cog_scene_camera_projection(camera, (float)size.w, (float)size.h),
        .position = {world.m[12], world.m[13], world.m[14]},
        .layers = camera->layers,
    };
    return true;
}

// What a pass draws: the nodes, and the largest instance size of their materials.
typedef struct gathered {
    draw *draws;
    uint32_t count, instance_size;
} gathered;

// The nodes of meshes that v draws in pass, into color, from arena: each visible node in v's layers with a mesh and a
// material both ready, whose material draws the pass.
static gathered gather(const cog_scene_table *meshes, const cog_scene_pass *pass, const view *v, cog_gfx_format color,
                       cog_arena *arena, const char *call) {
    gathered g = {COG_ARENA_ALLOC_ARRAY(arena, draw, meshes->count)};
    for (uint32_t i = 0; i < meshes->count; i++) {
        cog_node node = meshes->nodes[i];
        if (!cog_scene_node_drawn(node, v->layers)) continue;
        cog_material material = cog_node_get_material(node);
        const cog_scene_mesh *mesh = cog_scene_mesh_ready(((const cog_mesh *)meshes->records)[i], call);
        // A node with no material draws "cog:materials/default", which comes with #1549. A mesh not ready yet, such as
        // one whose id still loads, is skipped silently. An indexed mesh is skipped until gfx draws indexed (#1533).
        if (!material.id || !mesh || mesh->index_count) continue;
        uint32_t size = 0;
        cog_gfx_pipeline pipeline = cog_scene_material_pipeline(material, pass->name, mesh, color, &size, call);
        if (!pipeline.id) continue;
        if (size > g.instance_size) g.instance_size = size;
        cog_bytes instance = cog_scene_node_instance_data(node);
        if (instance.size > size) instance.size = size;
        g.draws[g.count++] = (draw){pipeline, material, mesh, cog_node_get_world_transform(node),
                                    cog_node_get_layers(node), instance, size};
    }
    return g;
}

// Room for instance data of size, at least a vec4f's, as the built-in shaders declare, at a bindable offset.
static uint32_t room_for(uint32_t size) {
    return aligned(size > 16 ? size : 16, binding_alignment);
}

// Places g's draws' instance data from instances_at: each draw with data its own room for its material's
// instance_size, and those without one zeroed room for the largest, shared. Gives where the nodes start, after it.
static uint32_t place_instances(gathered *g) {
    uint32_t at = instances_at;
    for (uint32_t i = 0; i < g->count; i++) {
        draw *d = &g->draws[i];
        if (!d->instance.size) continue;
        d->instance_at = at;
        d->instance_room = room_for(d->instance_size);
        at += d->instance_room;
    }
    uint32_t zeroed = room_for(g->instance_size);
    for (uint32_t i = 0; i < g->count; i++) {
        draw *d = &g->draws[i];
        if (d->instance.size) continue;
        d->instance_at = at;
        d->instance_room = zeroed;
    }
    return at + zeroed;
}

// A buffer of group 0's data for g's draws, their nodes from nodes_at: 0 if the device refused it.
static cog_gfx_buffer group_0(const view *v, const gathered *g, uint32_t nodes_at, cog_arena *arena) {
    uint32_t size = nodes_at + g->count * binding_alignment;
    unsigned char *data = memset(cog_arena_alloc(arena, size, 16), 0, size);
    gpu_scene scene = {.view = v->view, .projection = v->projection, .camera_position = v->position};
    memcpy(data, &scene, sizeof scene);
    for (uint32_t i = 0; i < g->count; i++) {
        const draw *d = &g->draws[i];
        if (d->instance.size) memcpy(data + d->instance_at, d->instance.ptr, d->instance.size);
        gpu_node node = {.world = d->world, .layers = d->layers};
        memcpy(data + nodes_at + i * binding_alignment, &node, sizeof node);
    }
    return cog_gfx_buffer_create(cog_new_resource_id(), COG_GFX_BUFFER_UNIFORM | COG_GFX_BUFFER_STORAGE,
                                 (cog_bytes){data, size});
}

// Draws g's draws into the pass begun, group 0 bound from buffer, their nodes from nodes_at. A pipeline, a material's
// group 1 or a mesh is set only where it changes.
static void draw_all(cog_gfx_buffer buffer, const gathered *g, uint32_t nodes_at, const char *call) {
    cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = buffer, .size = sizeof(gpu_scene)});
    cog_gfx_set_binding((cog_gfx_slot){0, 3},
                        (cog_gfx_bind){.buffer = buffer, .offset = lights_at, .size = light_size});
    cog_gfx_set_binding((cog_gfx_slot){0, 4},
                        (cog_gfx_bind){.buffer = buffer, .offset = animation_data_at, .size = animation_data_size});
    for (uint32_t i = 0; i < g->count; i++) {
        const draw *d = &g->draws[i];
        if (!i || d->pipeline.id != d[-1].pipeline.id) cog_gfx_set_pipeline(d->pipeline);
        if (!i || d->material.id != d[-1].material.id) cog_scene_material_set_group_1(d->material, call);
        if (!i || d->mesh != d[-1].mesh) cog_gfx_set_vertex_buffers(&d->mesh->vertices, 1);
        cog_gfx_set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.buffer = buffer,
                                                                 .offset = nodes_at + i * binding_alignment,
                                                                 .size = sizeof(gpu_node)});
        cog_gfx_set_binding((cog_gfx_slot){0, 2},
                            (cog_gfx_bind){.buffer = buffer, .offset = d->instance_at, .size = d->instance_room});
        cog_gfx_draw(0, d->mesh->vertex_count, 1);
    }
}

// Whether the render callback runs, failing call if not.
static bool rendering(const char *call) {
    if (cog_gfx_rendering()) return true;
    cog_fail_at_call(call, "valid only inside the render callback");
    return false;
}

void cog_scene_draw(cog_scene scene, const cog_scene_pass *pass) {
    static const char call[] = "cog_scene_draw";
    if (!rendering(call)) return;
    if (!pass || !pass->name || !pass->name[0]) {
        cog_fail_at_call(call, !pass ? "pass is NULL" : "pass->name is empty");
        return;
    }
    const cog_scene_table *meshes = cog_scene_get_table(scene, COG_SCENE_MESH, call);
    view v;
    if (!meshes || !view_of(scene, pass, call, &v)) return;
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    gathered g = gather(meshes, pass, &v, cog_gfx_get_screen_format(), arena, call);
    uint32_t nodes_at = place_instances(&g);
    cog_gfx_buffer buffer = g.count ? group_0(&v, &g, nodes_at, arena) : (cog_gfx_buffer){};
    cog_gfx_pass_begin(&pass->targets);
    if (buffer.id) draw_all(buffer, &g, nodes_at, call);
    cog_gfx_pass_end();
    cog_gfx_buffer_destroy(buffer);
    cog_arena_reset_to(arena, start);
}

// An sRGB-encoded channel made linear.
static float linear(uint8_t channel) {
    float c = channel / 255.0f;
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

void cog_scene_render_forward(cog_scene scene, cog_gfx_texture target) {
    static const char call[] = "cog_scene_render_forward";
    if (!rendering(call)) return;
    const cog_scene_table *cameras = cog_scene_get_table(scene, COG_SCENE_CAMERA, call);
    if (!cameras) return;
    cog_scene_prepare(scene);
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    // In ascending order, those of one order as they were given cameras.
    const cog_camera *records = (const cog_camera *)cameras->records;
    uint32_t *order = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, cameras->count);
    for (uint32_t i = 0; i < cameras->count; i++) {
        uint32_t at = i;
        for (; at > 0 && records[order[at - 1]].order > records[i].order; at--) order[at] = order[at - 1];
        order[at] = i;
    }
    for (uint32_t i = 0; i < cameras->count; i++) {
        const cog_camera *camera = &records[order[i]];
        cog_color clear = camera->clear_color;
        cog_scene_pass pass = {
            .name = "color",
            .camera_node = cameras->nodes[order[i]],
            .targets.color[0] = {.texture = camera->target.id ? camera->target : target,
                                 .keep = camera->keep_color,
                                 .clear = {linear(clear.r), linear(clear.g), linear(clear.b), clear.a / 255.0f}},
        };
        cog_scene_draw(scene, &pass);
    }
    cog_arena_reset_to(arena, start);
}
