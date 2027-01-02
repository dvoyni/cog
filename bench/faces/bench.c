// Morph targets' proof on the GPU (spec-v0.3.0.md, The proof): what a mesh's targets add to a frame, for ten faces with
// 30 of 52 on, a crowd of skinned bodies with 2 on, and ten faces in one scene with skinned bodies, sprites and texts,
// drawn offscreen at 1080p on the machine's GPU.
//
// What targets add is the difference of two frames: the same scene is made once with meshes that have no targets, once
// with every weight at 0 and once with some on, and the three take turns, so that a clock of the GPU that changes, or
// another program, touches all alike. In each round what one adds is its turn's time less that of the scene without
// targets, and the median of the rounds is printed.
//
// A frame is timed in two ways. By the clock: of many frames drawn one after another as fast as they go, up to when
// the GPU has done the last, which every system can tell. And by cog.gpu, the GPU's own count, where the system has it.
// A browser has none, and there the processor may be the slower of the two, which would hide what the GPU does, so on
// the web each frame has a dispatch more, the same in every scene, that keeps the GPU busy for a few milliseconds.
//
// Prints a row for each scene. Fails where one moves, or draws, other meshes than it should.

#include "bench.h"

#include <stdio.h>
#include <stdlib.h>

const cog_core_api *core_api;
const cog_platform_api *platform_api;
const cog_gfx_api *gfx_api;
const cog_ecs_api *ecs_api;
const cog_scene_api *scene_api;
const cog_mesh_anim_api *mesh_anim_api;

enum { ROUND_COUNT = 15, LEAST_TURN_FRAMES = 16, MOST_TURN_FRAMES = 200, OTHER_BODY_COUNT = 100, SPRITE_COUNT = 1000,
       TEXT_COUNT = 100 };

// Frames of a turn whose count of the GPU's may still be of the turn before: it trails by up to 4.
enum { TRAILING_FRAME_COUNT = 6 };

// ---- the GPU kept busy

#ifdef __wasm__
static const bool is_kept_busy = true;
#else
static const bool is_kept_busy = false;
#endif

enum { BUSY_GROUP_COUNT = 512 };

// Some 2.5 ms on the small Radeon.
static const char busy_wgsl[] =
    "@group(0) @binding(0) var<storage, read_write> sums: array<f32>;\n"
    "@compute @workgroup_size(64) fn cs_main(@builtin(global_invocation_id) id: vec3u) {\n"
    "    var sum = f32(id.x);\n"
    "    for (var i = 0; i < 4000; i++) { sum = fract(sum * 1.37 + 0.11); }\n"
    "    sums[id.x] = sum;\n"
    "}\n";

static cog_gfx_pipeline busy_pipeline;
static cog_gfx_buffer busy_sums;

static void create_busy_work(void) {
    if (!is_kept_busy) return;
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), busy_wgsl, NULL, 0);
    busy_pipeline = gfx_api->pipeline_create(core_api->new_resource_id(),
                                             &(cog_gfx_pipeline_desc){.shader = shader, .compute = "cs_main"});
    busy_sums = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE,
                                       (cog_bytes){NULL, BUSY_GROUP_COUNT * 64 * sizeof(float)});
}

static void keep_busy(void) {
    if (!is_kept_busy) return;
    gfx_api->set_pipeline(busy_pipeline);
    COG_GFX_SET_GROUP(0, {.buffer = busy_sums});
    gfx_api->dispatch(BUSY_GROUP_COUNT, 1, 1);
}

// ---- a frame

static cog_metric gpu_time, morphed_count, drawn_count;
static cog_scene scene; // 0 = nothing is drawn
static bool is_read_asked;
static cog_gfx_readback read_back;

static void render(void *, cog_gfx_texture target) {
    if (scene.id) {
        scene_api->update(scene);
        scene_api->render_forward(scene, target);
        keep_busy();
    }
    if (!is_read_asked) return;
    is_read_asked = false;
    read_back = gfx_api->read_texture(target, &(cog_gfx_texture_region){.size = {1, 1}});
}

// Runs a frame and goes on once the GPU has done it and all before it. A browser tells that some frames later, which
// draw nothing.
static void run_last_frame(void) {
    is_read_asked = true;
    platform_api->test_step();
    const cog_scene drawn = scene;
    scene = (cog_scene){0};
    while (gfx_api->readback_poll(read_back) == COG_GFX_READBACK_PENDING) platform_api->test_step();
    gfx_api->readback_close(read_back);
    scene = drawn;
}

// ---- the scenes

typedef struct load {
    const char *name;
    const model *shown;
    uint32_t count, columns;
    cog_vec2 spacing;
    uint32_t target_count, on_count;
    bool has_others;     // skinned bodies, sprites and texts beside them
    const char *at_most; // NULL = no limit
} load;

// What the meshes of a load are, and what they show.
typedef enum showing {
    SHOWING_NO_TARGETS, SHOWING_ALL_AT_0, SHOWING_TARGETS, SHOWING_SCATTERED, SHOWING_COUNT
} showing;

typedef struct stage {
    cog_world world;
    cog_scene scene;
} stage;

static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

static cog_entity put_entity(cog_command_buffer buffer, const cog_component *components, const void *const *values,
                             uint32_t count) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &entity);
    return entity;
}

// The place of number of count in rows of columns, about the middle, at depth.
static cog_transform make_place(uint32_t number, uint32_t count, uint32_t columns, cog_vec2 spacing, float depth) {
    cog_transform place = unmoved;
    const uint32_t rows = (count + columns - 1) / columns;
    place.position = (cog_vec3){((float)(number % columns) - (float)(columns - 1) / 2) * spacing.x,
                                ((float)(number / columns) - (float)(rows - 1) / 2) * spacing.y, depth};
    return place;
}

static void put_face(cog_command_buffer buffer, const cog_transform *place, cog_mesh mesh,
                     const cog_morph_weights *weights) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component(), mesh_anim_api->morph_weights_component()};
    put_entity(buffer, components, (const void *[]){place, &mesh, &material, weights}, 4);
}

static void put_body(cog_command_buffer buffer, const cog_transform *place, cog_mesh mesh,
                     const cog_morph_weights *weights) {
    const cog_motion_state state = {.motions = {{.motion = pose, .end = COG_MOTION_HOLD, .weight = 1, .speed = 1}}};
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        mesh_anim_api->skeleton_component(), mesh_anim_api->motion_state_component(),
                                        mesh_anim_api->morph_weights_component()};
    const cog_node below = {.parent = put_entity(
        buffer, components, (const void *[]){place, &(cog_node){0}, &skeleton, &state, weights}, 5)};
    const cog_component parts[] = {scene_api->transform_component(), scene_api->node_component(),
                                   scene_api->mesh_component(), scene_api->material_component(),
                                   mesh_anim_api->skin_component()};
    put_entity(buffer, parts, (const void *[]){&unmoved, &below, &mesh, &material, &skin}, 5);
}

// Skinned bodies behind the faces, and sprites and texts before them.
static void put_others(cog_command_buffer buffer) {
    static const cog_morph_weights none;
    for (uint32_t i = 0; i < OTHER_BODY_COUNT; i++) {
        const cog_transform place = make_place(i, OTHER_BODY_COUNT, 25, (cog_vec2){.33f, 1}, -5);
        put_body(buffer, &place, body.plain, &none);
    }
    const cog_component sprite_components[] = {scene_api->transform_component(), scene_api->sprite_component()};
    for (uint32_t i = 0; i < SPRITE_COUNT; i++) {
        const cog_transform place = make_place(i, SPRITE_COUNT, 50, (cog_vec2){.16f, .21f}, 3);
        const cog_sprite sprite = {gfx_api->sprite_get("cog:sprites/white"), {.03f, .03f}, {90, 160, 220, 255}};
        put_entity(buffer, sprite_components, (const void *[]){&place, &sprite}, 2);
    }
    static cog_gfx_text words;
    if (!words.id)
        words = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "a face",
                                     &(cog_gfx_text_style){.size = .12f});
    const cog_component text_components[] = {scene_api->transform_component(), scene_api->text_component()};
    for (uint32_t i = 0; i < TEXT_COUNT; i++) {
        const cog_transform place = make_place(i, TEXT_COUNT, 10, (cog_vec2){.8f, .42f}, 4);
        const cog_text text = {.text = words, .color = {255, 255, 255, 255}};
        put_entity(buffer, text_components, (const void *[]){&place, &text}, 2);
    }
}

static void put_camera_and_sun(cog_command_buffer buffer, const load *seen) {
    cog_transform place = unmoved;
    place.position.z = 20;
    const float rows = (float)((seen->count + seen->columns - 1) / seen->columns);
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = rows * seen->spacing.y,
                               .near_plane = 1, .far_plane = 40, .clear_color = {40, 44, 52, 255}};
    put_entity(buffer, (cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
               (const void *[]){&place, &camera}, 2);
    const cog_transform sun_place = {.rotation = cog_quat_from_euler(-.6f, .5f, 0), .scale = {1, 1, 1}};
    const cog_light sun = {.type = COG_LIGHT_DIRECTIONAL, .intensity = 2.6f};
    put_entity(buffer, (cog_component[]){scene_api->transform_component(), scene_api->light_component()},
               (const void *[]){&sun_place, &sun}, 2);
}

static stage open_stage(const load *opened, showing shows) {
    const cog_world world = ecs_api->world_create();
    const stage made = {world, scene_api->create(world)};
    scene_api->set_ambient_light(made.scene, (cog_vec3){.25f, .28f, .33f});
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    put_camera_and_sun(buffer, opened);
    const model *shown = opened->shown;
    const cog_mesh mesh = shows == SHOWING_NO_TARGETS  ? shown->plain
                          : shows == SHOWING_SCATTERED ? shown->scattered
                                                       : shown->targeted;
    const uint32_t on_count = shows >= SHOWING_TARGETS ? opened->on_count : 0;
    for (uint32_t i = 0; i < opened->count; i++) {
        const cog_transform place = make_place(i, opened->count, opened->columns, opened->spacing, 0);
        const cog_morph_weights weights = make_weights(i, opened->target_count, on_count);
        (shown == &body ? put_body : put_face)(buffer, &place, mesh, &weights);
    }
    if (opened->has_others) put_others(buffer);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return made;
}

static void close_stage(const stage *closed) {
    scene_api->destroy(closed->scene);
    ecs_api->world_destroy(closed->world);
}

// Runs frames of the stage until it draws and moves all it should, as shaders compile and glyphs come, and is as it was
// for a while; false where it does not come to that in a minute.
static bool wait_until_whole(const load *opened, const stage *waited, showing shows) {
    const double morphed = shows >= SHOWING_TARGETS ? opened->count : 0;
    const double drawn = opened->count + (opened->has_others ? OTHER_BODY_COUNT + SPRITE_COUNT + TEXT_COUNT : 0);
    scene = waited->scene;
    const double began = core_api->get_time();
    double whole_since = began;
    while (core_api->get_time() - whole_since < .3) {
        run_last_frame();
        // The frames after it drew nothing, so it is told by one more.
        platform_api->test_step();
        const double now = core_api->get_time(), moved = core_api->metric_read(morphed_count);
        const double shown = core_api->metric_read(drawn_count);
        if (moved == morphed && shown == drawn) continue;
        whole_since = now;
        if (now - began < 60) continue;
        printf("%s: %.0f meshes moved, not %.0f, and %.0f drawn, not %.0f\n", opened->name, moved, morphed, shown,
               drawn);
        return false;
    }
    return true;
}

// What targets are held to on a desktop, by what they add; on a phone a whole frame is, by 60 of them a second.
#ifdef __ANDROID__
static const char at_most_of_faces[] = "a whole frame at most 16.7", *const at_most_of_bodies = at_most_of_faces;
#else
static const char at_most_of_faces[] = "adds at most 0.6, the small Radeon",
                  at_most_of_bodies[] = "adds at most 1.2, the small Radeon";
#endif

// ---- times

static int compare_times(const void *a, const void *b) {
    const double first = *(const double *)a, second = *(const double *)b;
    return (first > second) - (first < second);
}

static double sort_and_get_median(double *times, uint32_t count) {
    qsort(times, count, sizeof *times, compare_times);
    return times[count / 2];
}

// A scene's times, of each of its turns, in milliseconds; a count of the GPU's of 0 = the system has none.
typedef struct times {
    double frames[ROUND_COUNT], counts[ROUND_COUNT];
} times;

static void take_turn(const stage *shown, uint32_t frame_count, double *frame, double *gpu) {
    static double counts[MOST_TURN_FRAMES];
    uint32_t count = 0;
    scene = shown->scene;
    run_last_frame();
    const double began = core_api->get_time();
    for (uint32_t i = 0; i < frame_count; i++) {
        if (i + 1 < frame_count) platform_api->test_step();
        else run_last_frame();
        if (i >= TRAILING_FRAME_COUNT && i + 1 < frame_count) counts[count++] = core_api->metric_read(gpu_time) * 1e3;
    }
    *frame = (core_api->get_time() - began) / frame_count * 1e3;
    *gpu = sort_and_get_median(counts, count);
}

// The least and the median of a scene's turns, and what it adds to those of the scene without targets.
static void print_times(const double *own, const double *without, bool is_base) {
    double sorted[ROUND_COUNT], added[ROUND_COUNT];
    for (int i = 0; i < ROUND_COUNT; i++) sorted[i] = own[i], added[i] = own[i] - without[i];
    const double median = sort_and_get_median(sorted, ROUND_COUNT);
    if (!median) printf("  %7s %7s %7s", "-", "-", "-");
    else if (is_base) printf("  %7.3f %7.3f %7s", sorted[0], median, "");
    else printf("  %7.3f %7.3f %+7.3f", sorted[0], median, sort_and_get_median(added, ROUND_COUNT));
}

static bool time_load(const load *timed) {
    static times taken[SHOWING_COUNT];
    stage stages[SHOWING_COUNT];
    const uint32_t stage_count = timed->shown == &face && !timed->has_others ? SHOWING_COUNT : SHOWING_SCATTERED;
    bool is_whole = true;
    uint32_t turn_frames[SHOWING_COUNT];
    for (uint32_t i = 0; i < stage_count; i++) {
        stages[i] = open_stage(timed, (showing)i);
        is_whole = is_whole && wait_until_whole(timed, &stages[i], (showing)i);
        double frame, count;
        take_turn(&stages[i], LEAST_TURN_FRAMES, &frame, &count);
        turn_frames[i] = (uint32_t)cog_clamp((float)(150 / frame), LEAST_TURN_FRAMES, MOST_TURN_FRAMES);
    }
    for (uint32_t round = 0; is_whole && round < ROUND_COUNT; round++)
        for (uint32_t i = 0; i < stage_count; i++) {
            const uint32_t next = (round + i) % stage_count;
            take_turn(&stages[next], turn_frames[next], &taken[next].frames[round], &taken[next].counts[round]);
        }
    scene = (cog_scene){0};
    for (uint32_t i = 0; i < stage_count; i++) close_stage(&stages[i]);
    if (!is_whole) return false;

    char on[48];
    snprintf(on, sizeof on, "  %u of %u on", timed->on_count, timed->target_count);
    const char *const names[SHOWING_COUNT] = {timed->name, "  every weight at 0", on, "  the same, scattered"};
    for (uint32_t i = 0; i < stage_count; i++) {
        printf("%-40s", names[i]);
        print_times(taken[i].frames, taken[0].frames, !i);
        print_times(taken[i].counts, taken[0].counts, !i);
        if (i == SHOWING_TARGETS && timed->at_most) printf("  %s", timed->at_most);
        printf("\n");
    }
    fflush(stdout);
    return true;
}

static int run_benchmark(void *) {
    // Of the 1000 bodies some would be moved less than a pixel, and so not at all.
    cog_detail_settings detail = scene_api->get_detail_settings();
    detail.detail = 100;
    scene_api->set_detail_settings(&detail);
    static const load loads[] = {
        {"10 faces, no targets", &face, 10, 5, {1.7f, 2.2f}, FACE_TARGET_COUNT, FACE_TARGETS_ON,
         .at_most = at_most_of_faces},
        {"100 skinned bodies, no targets", &body, 100, 20, {.85f, 2}, BODY_TARGET_COUNT, BODY_TARGETS_ON,
         .at_most = at_most_of_bodies},
#if !defined(__wasm__) && !defined(__ANDROID__)
        {"1000 skinned bodies, no targets", &body, 1000, 60, {1, 2}, BODY_TARGET_COUNT, BODY_TARGETS_ON,
         .at_most = "adds at most 0.5, the GeForce"},
#endif
        {"10 faces beside others, no targets", &face, 10, 5, {1.7f, 2.2f}, FACE_TARGET_COUNT, FACE_TARGETS_ON,
         .has_others = true},
    };
    platform_api->on_render(render, NULL);
    gpu_time = core_api->metric_get("cog.gpu", COG_METRIC_SECONDS, true);
    morphed_count = core_api->metric_get("cog.mesh_anim.morphed_meshes", COG_METRIC_COUNT, false);
    drawn_count = core_api->metric_get("cog.scene.drawn", COG_METRIC_COUNT, false);
    create_busy_work();
    create_models();
    printf("%s %s, 1920 x 1080\n\n", gfx_api->adapter_vendor(), gfx_api->adapter_name());
    printf("%-40s  %-23s  %-23s\n%-40s  %7s %7s %7s  %7s %7s %7s\n", "ms", "a whole frame", "the GPU's count", "",
           "least", "median", "added", "least", "median", "added");
    fflush(stdout);
    for (size_t i = 0; i < sizeof loads / sizeof *loads; i++)
        if (!time_load(&loads[i])) return 1;
    return 0;
}

int main(void) {
    cog_core_builtin_register();
    cog_core_metrics_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_gfx_default_font_register();
    cog_audio_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_mesh_anim_builtin_register();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    mesh_anim_api = cog_mesh_anim_api_get();
    return cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {1920, 1080}}, run_benchmark,
                        NULL);
}
