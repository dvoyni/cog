// Drawing a scene (api.md, scene; architecture.md, Scene, Render pipelines, Time and animation, Materials and Cameras):
// the work all pipelines share, done by cog_scene_prepare once per frame per scene, and the forward pipeline, a
// "color" pass per camera in order, each drawn by cog_scene_draw in one gfx pass, in the render callback.
//
// A scene's prepare advances its clock by the time since the previous frame times its time scale, then puts the nodes
// any view may draw in one buffer of group 0, kept until its next prepare: the data of each animation they play, once,
// the material instance data of each node that has some, cut to its material's instance_size, with zeroed room the
// rest share, and each node, each at an offset WebGPU can bind. It also collects the lights in world space and keeps
// each camera's visible ones. A pass's own part of group 0, its view with the scene's time and ambient light, and the
// lights its view sees, is one more buffer made for it and let go once the pass ends, since WebGPU applies a frame's
// buffer writes before its draws. Each draw binds its node's ranges, so its nodes and instances start at index 0, and
// its material's group 1 where the material changes. Culling, sorting and batching are #1551's, and depth #1552's.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

// cog:wgsl/scene's structs, as WGSL lays them out.
typedef struct gpu_scene {
    cog_mat4 view, projection;
    cog_vec3 camera_position;
    float time;
    cog_vec3 ambient_light;
    uint32_t light_count;
} gpu_scene;

typedef struct gpu_node {
    cog_mat4 world;
    uint32_t layers;
    cog_scene_gpu_animations animations;
    uint32_t padding[3];
} gpu_node;

static_assert(sizeof(gpu_scene) == 160);
static_assert(sizeof(gpu_node) == 128);
static_assert(offsetof(gpu_node, animations) == 68);


// WebGPU's default minimum offset alignment for uniform and storage bindings, which every device accepts.
constexpr uint32_t binding_alignment = 256;

// Where group 0's ranges start: in a pass's buffer, the scene's data at 0 and the lights; in a prepare's, the
// animation data at 0, then the instance data, which the nodes follow.
constexpr uint32_t lights_at = binding_alignment;

static uint32_t aligned(uint32_t size, uint32_t to) {
    return (size + to - 1) / to * to;
}

// The bytes the lights binding spans for count lights: at least one, zeroed where there are none, since a binding
// cannot be empty.
static uint32_t lights_size(uint32_t count) {
    return (count ? count : 1) * (uint32_t)sizeof(cog_scene_light);
}

// A node a prepare put in group 0's buffer, at its index there: its material and mesh, the range its instance binding
// reads, and its animation fields.
typedef struct prepared {
    cog_node node;
    cog_material material;
    const cog_scene_mesh *mesh;
    uint32_t instance_at, instance_room;
    cog_scene_gpu_animations animations;
} prepared;

struct cog_scene_render {
    double time; // on the scene clock
    float time_scale;
    cog_vec3 ambient_light;
    uint64_t frame; // the loop's frame it was last prepared in, 0 for none
    // What that prepare made: its nodes, and their buffer, the animation data from 0, the instance data from
    // instances_at and the nodes from nodes_at.
    prepared *nodes;
    uint32_t count, capacity;
    cog_scene_animation_data animation_data;
    cog_gfx_buffer buffer;
    uint32_t instances_at, nodes_at;
    cog_scene_lights lights;
};

static uint64_t frames_prepared, group_0_uploads;

cog_scene_render *cog_scene_render_make(void) {
    cog_scene_render *r = cog_alloc_zero(sizeof *r);
    r->time_scale = 1;
    return r;
}

void cog_scene_render_free(cog_scene_render *r) {
    cog_gfx_buffer_destroy(r->buffer);
    cog_free(r->nodes);
    cog_free(r->animation_data.bytes);
    cog_scene_lights_free(&r->lights);
    cog_free(r);
}

uint64_t cog_scene_frames_prepared(void) {
    return frames_prepared;
}

uint64_t cog_scene_group_0_uploads(void) {
    return group_0_uploads;
}

cog_scene_lights *cog_scene_get_lights(cog_scene scene, const char *call) {
    cog_scene_render *r = cog_scene_get_render(scene, call);
    return r ? &r->lights : nullptr;
}

// The clock and the ambient light.

void cog_scene_set_time_scale(cog_scene scene, float scale) {
    cog_scene_render *r = cog_scene_get_render(scene, __func__);
    if (!r) return;
    if (!isfinite(scale)) {
        cog_fail_at_call(__func__, "scale is %g, not a finite number", (double)scale);
        return;
    }
    r->time_scale = scale;
}

double cog_scene_get_time(cog_scene scene) {
    cog_scene_render *r = cog_scene_get_render(scene, __func__);
    return r ? r->time : 0;
}

void cog_scene_set_ambient_light(cog_scene scene, cog_vec3 color) {
    cog_scene_render *r = cog_scene_get_render(scene, __func__);
    if (r) r->ambient_light = color;
}

// Preparing.

// Room for instance data of size, at least a vec4f's, as the built-in shaders declare, at a bindable offset.
static uint32_t room_for(uint32_t size) {
    return aligned(size > 16 ? size : 16, binding_alignment);
}

// "cog:materials/default", which a node with a mesh and no material draws: an embedded id, whose handle never changes.
static cog_material default_material(void) {
    static cog_material material; // the main thread's
    if (!material.id) material = cog_material_get("cog:materials/default");
    return material;
}

// Puts the nodes of meshes into r, their instance data, cut, into instances, and their animations' data into r's: each
// node some view may draw, with a mesh and a material both ready. Gives the largest instance size of their materials.
static uint32_t gather(cog_scene_render *r, const cog_scene_table *meshes, cog_bytes *instances, const char *call) {
    if (meshes->count > r->capacity) {
        r->capacity = meshes->count;
        r->nodes = cog_realloc(r->nodes, r->capacity * sizeof *r->nodes);
    }
    uint32_t largest = 0;
    for (uint32_t i = 0; i < meshes->count; i++) {
        cog_node node = meshes->nodes[i];
        if (!cog_scene_node_drawn(node, UINT32_MAX)) continue;
        cog_material material = cog_node_get_material(node);
        if (!material.id) material = default_material();
        const cog_scene_mesh *mesh = cog_scene_mesh_ready(((const cog_mesh *)meshes->records)[i], call);
        // A mesh not ready yet, such as one whose id still loads, is skipped silently.
        uint32_t size = 0;
        if (!mesh || !cog_scene_material_ready(material, &size, call)) continue;
        if (size > largest) largest = size;
        cog_bytes instance = cog_scene_node_instance_data(node);
        if (instance.size > size) instance.size = size;
        instances[r->count] = instance;
        r->nodes[r->count++] = (prepared){node, material, mesh, .instance_room = room_for(size),
                                          .animations = cog_scene_node_animations(node, &r->animation_data, call)};
    }
    return largest;
}

// Places r's nodes' instance data after the animation data's room: each node with data its own room, and those
// without one zeroed room for the largest instance size, shared. Gives where the nodes start, after it.
static uint32_t place_instances(cog_scene_render *r, const cog_bytes *instances, uint32_t largest) {
    r->instances_at = room_for(r->animation_data.size);
    uint32_t at = r->instances_at;
    for (uint32_t i = 0; i < r->count; i++) {
        if (!instances[i].size) continue;
        r->nodes[i].instance_at = at;
        at += r->nodes[i].instance_room;
    }
    uint32_t zeroed = room_for(largest);
    for (uint32_t i = 0; i < r->count; i++) {
        if (instances[i].size) continue;
        r->nodes[i].instance_at = at;
        r->nodes[i].instance_room = zeroed;
    }
    return at + zeroed;
}

// Uploads r's nodes, with their instance data, into a buffer of their own: 0 if the device refused it.
static cog_gfx_buffer upload(const cog_scene_render *r, const cog_bytes *instances, cog_arena *arena) {
    uint32_t size = r->nodes_at + r->count * binding_alignment;
    unsigned char *data = memset(cog_arena_alloc(arena, size, 16), 0, size);
    if (r->animation_data.size) memcpy(data, r->animation_data.bytes, r->animation_data.size);
    for (uint32_t i = 0; i < r->count; i++) {
        const prepared *p = &r->nodes[i];
        if (instances[i].size) memcpy(data + p->instance_at, instances[i].ptr, instances[i].size);
        gpu_node node = {.world = cog_node_get_world_transform(p->node),
                         .layers = cog_node_get_layers(p->node),
                         .animations = p->animations};
        memcpy(data + r->nodes_at + i * binding_alignment, &node, sizeof node);
    }
    group_0_uploads++;
    return cog_gfx_buffer_create(cog_new_resource_id(), COG_GFX_BUFFER_STORAGE, (cog_bytes){data, size});
}

// What a view draws from: its view and projection, and the layers it draws.
typedef struct view {
    cog_mat4 view, projection;
    cog_vec3 position;
    uint32_t layers;
} view;

// The view of camera on camera_node, over the render callback's target: false while the target has no size.
static bool camera_view(cog_node camera_node, const cog_camera *camera, view *v) {
    // Only the render callback's target is drawn into yet; render targets come with gfx's (#1523, #1524). A camera's
    // viewport waits for gfx's viewports (#1531).
    cog_size size = cog_gfx_target_size();
    if (size.w <= 0 || size.h <= 0) return false;
    cog_mat4 world = cog_node_get_world_transform(camera_node);
    *v = (view){
        .view = cog_mat4_invert(world),
        .projection = cog_scene_camera_projection(camera, (float)size.w, (float)size.h),
        .position = {world.m[12], world.m[13], world.m[14]},
        .layers = camera->layers,
    };
    return true;
}

// Collects scene's lights into r, and keeps each camera's visible ones.
static void prepare_lights(cog_scene scene, cog_scene_render *r, const char *call) {
    const cog_scene_table *lights = cog_scene_get_table(scene, COG_SCENE_LIGHT, call);
    const cog_scene_table *cameras = cog_scene_get_table(scene, COG_SCENE_CAMERA, call);
    cog_scene_lights_collect(&r->lights, lights, cameras->count);
    for (uint32_t i = 0; i < cameras->count; i++) {
        view v;
        if (camera_view(cameras->nodes[i], &((const cog_camera *)cameras->records)[i], &v))
            cog_scene_lights_keep_visible(&r->lights, cameras->nodes[i], cog_mat4_mul(v.projection, v.view));
    }
}

// scene's work for the frame, unless done already: its clock advanced, its nodes put in group 0's buffer, the last
// frame's let go, and its lights collected.
static void prepare(cog_scene scene, cog_scene_render *r, const char *call) {
    uint64_t frame = cog_loop_frames();
    if (r->frame == frame) return;
    const cog_scene_table *meshes = cog_scene_get_table(scene, COG_SCENE_MESH, call);
    if (!meshes) return;
    r->frame = frame;
    r->time += cog_loop_frame_delta() * r->time_scale;
    frames_prepared++;
    cog_gfx_buffer_destroy(r->buffer);
    r->buffer = (cog_gfx_buffer){};
    r->count = 0;
    r->animation_data.size = 0;
    r->animation_data.pack = frames_prepared;
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    cog_bytes *instances = COG_ARENA_ALLOC_ARRAY(arena, cog_bytes, meshes->count);
    uint32_t largest = gather(r, meshes, instances, call);
    r->nodes_at = place_instances(r, instances, largest);
    if (r->count) r->buffer = upload(r, instances, arena);
    cog_arena_reset_to(arena, start);
    prepare_lights(scene, r, call);
}

// Drawing.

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
    return camera_view(pass->camera_node, camera, v);
}

// A node to draw: its pipeline, and its index among those prepared.
typedef struct draw {
    cog_gfx_pipeline pipeline;
    uint32_t index;
} draw;

// The prepared nodes that v draws in pass, into color, from arena, and their count in *count: each in v's layers whose
// material draws the pass.
static draw *gather_draws(const cog_scene_render *r, const cog_scene_pass *pass, const view *v, cog_gfx_format color,
                          cog_arena *arena, uint32_t *count, const char *call) {
    draw *draws = COG_ARENA_ALLOC_ARRAY(arena, draw, r->count);
    *count = 0;
    for (uint32_t i = 0; i < r->count; i++) {
        const prepared *p = &r->nodes[i];
        if (!cog_scene_node_drawn(p->node, v->layers)) continue;
        cog_gfx_pipeline pipeline = cog_scene_material_pipeline(p->material, pass->name, p->mesh, color, call);
        if (pipeline.id) draws[(*count)++] = (draw){pipeline, i};
    }
    return draws;
}

// A buffer of the pass's part of group 0, from arena: v with the scene's time and ambient light, then the lights v
// sees, and their count in *lights. 0 if the device refused it.
static cog_gfx_buffer pass_buffer(const cog_scene_render *r, const view *v, cog_arena *arena, uint32_t *lights) {
    uint32_t *indices = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, r->lights.count);
    *lights = cog_scene_lights_cull(&r->lights, cog_mat4_mul(v->projection, v->view), indices);
    uint32_t size = lights_at + lights_size(*lights);
    unsigned char *data = memset(cog_arena_alloc(arena, size, 16), 0, size);
    gpu_scene scene = {
        .view = v->view,
        .projection = v->projection,
        .camera_position = v->position,
        .time = (float)r->time,
        .ambient_light = r->ambient_light,
        .light_count = *lights,
    };
    memcpy(data, &scene, sizeof scene);
    cog_scene_light *visible = (cog_scene_light *)(data + lights_at);
    for (uint32_t i = 0; i < *lights; i++) visible[i] = r->lights.lights[indices[i]];
    return cog_gfx_buffer_create(cog_new_resource_id(), COG_GFX_BUFFER_UNIFORM | COG_GFX_BUFFER_STORAGE,
                                 (cog_bytes){data, size});
}

// Draws draws into the pass begun, group 0 bound from the pass's buffer and r's. A pipeline, a material's group 1 or
// a mesh is set only where it changes.
static void draw_all(const cog_scene_render *r, cog_gfx_buffer pass, uint32_t lights, const draw *draws,
                     uint32_t count, const char *call) {
    cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = pass, .size = sizeof(gpu_scene)});
    cog_gfx_set_binding((cog_gfx_slot){0, 3},
                        (cog_gfx_bind){.buffer = pass, .offset = lights_at, .size = lights_size(lights)});
    cog_gfx_set_binding((cog_gfx_slot){0, 4}, (cog_gfx_bind){.buffer = r->buffer, .size = r->instances_at});
    const prepared *previous = nullptr;
    for (uint32_t i = 0; i < count; i++) {
        const prepared *p = &r->nodes[draws[i].index];
        if (!i || draws[i].pipeline.id != draws[i - 1].pipeline.id) cog_gfx_set_pipeline(draws[i].pipeline);
        if (!previous || p->material.id != previous->material.id) cog_scene_material_set_group_1(p->material, call);
        if (!previous || p->mesh != previous->mesh) {
            // Slot 1 for the pipelines reading more attributes than one vertex layout holds.
            cog_gfx_buffer vertices[2] = {p->mesh->vertices, p->mesh->vertices};
            cog_gfx_set_vertex_buffers(vertices, p->mesh->slots);
            if (p->mesh->index_count) cog_gfx_set_index_buffer(p->mesh->indices, p->mesh->index_format);
        }
        cog_gfx_set_binding((cog_gfx_slot){0, 1},
                            (cog_gfx_bind){.buffer = r->buffer,
                                           .offset = r->nodes_at + draws[i].index * binding_alignment,
                                           .size = sizeof(gpu_node)});
        cog_gfx_set_binding((cog_gfx_slot){0, 2},
                            (cog_gfx_bind){.buffer = r->buffer, .offset = p->instance_at, .size = p->instance_room});
        if (p->mesh->index_count)
            cog_gfx_draw_indexed(0, p->mesh->index_count, 1);
        else
            cog_gfx_draw(0, p->mesh->vertex_count, 1);
        previous = p;
    }
}

// Whether the render callback runs, failing call if not.
static bool rendering(const char *call) {
    if (cog_gfx_rendering()) return true;
    cog_fail_at_call(call, "valid only inside the render callback");
    return false;
}

void cog_scene_prepare(cog_scene scene) {
    static const char call[] = "cog_scene_prepare";
    if (!scene.id || !rendering(call)) return;
    cog_scene_render *r = cog_scene_get_render(scene, call);
    if (r) prepare(scene, r, call);
}

void cog_scene_draw(cog_scene scene, const cog_scene_pass *pass) {
    static const char call[] = "cog_scene_draw";
    if (!rendering(call)) return;
    if (!pass || !pass->name || !pass->name[0]) {
        cog_fail_at_call(call, !pass ? "pass is NULL" : "pass->name is empty");
        return;
    }
    cog_scene_render *r = cog_scene_get_render(scene, call);
    view v;
    if (!r || !view_of(scene, pass, call, &v)) return;
    // A pipeline that did not prepare the scene first draws what a prepare would have.
    prepare(scene, r, call);
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    uint32_t count;
    draw *draws = gather_draws(r, pass, &v, cog_gfx_get_screen_format(), arena, &count, call);
    uint32_t lights = 0;
    cog_gfx_buffer buffer = count ? pass_buffer(r, &v, arena, &lights) : (cog_gfx_buffer){};
    cog_gfx_pass_begin(&pass->targets);
    if (buffer.id && r->buffer.id) draw_all(r, buffer, lights, draws, count, call);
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
