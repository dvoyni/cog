// Headless gfx's frames, with no GPU (architecture.md, Headless gfx): each in a child composing headless gfx over the
// other builtins, a target in RGBA8_SRGB with no device behind it, none while its surface is dropped; readbacks pending
// until their frame's present, then failed, silently, closed before it or not, and a whole frame's failed at its call;
// frames that leave nothing behind; a loss taken by the next frame's acquire, which renders nothing; a real window
// opened and never drawn into, whose frames under cog_run the loop sleeps between on Linux and Windows; and a scene
// whose draws scene's inspection hook sees the same as on builtin gfx.

#include "allocations.h"
#include "cog.h"
#include "gfx/builtin/gpu.h"
#include "gfx/compose.h"
#include "gfx/resources.h"
#include "platform/builtin/platform.h"
#include "run.h"
#include "scene/builtin/scene.h"
#include "scene/entities.h"
#include "test.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Headless gfx in builtin gfx's place, among the builtins.
static void compose_headless_gfx(void) {
    compose_with_gfx(cog_gfx_headless_register);
    test_get_apis();
}

static void run_offscreen(cog_render_fn render, cog_test_fn body) {
    platform_api->on_render(render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {320, 200}}, body, nullptr));
}

// The targets rendered into, and the last one's size.
static uint32_t renders;
static cog_size target_size;

static void render_counting(void *, cog_gfx_texture) {
    renders++;
    target_size = gfx_api->target_size();
}

// ---- The target

static void targeting(void) {
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8_SRGB, gfx_api->get_screen_format());
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, renders);
    CHECK_EQ_INT(320, target_size.w);
    CHECK_EQ_INT(200, target_size.h);
    // Dropped, nothing renders until it is opened again, and a loss waits for a frame that could.
    gfx_api->drop_surface();
    gfx_api->lose_device();
    uint64_t losses = 0;
    for (int i = 0; i < 2; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, renders);
    CHECK(!gfx_api->lost_since(&losses));
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8_SRGB, gfx_api->get_screen_format());
    gfx_api->open_window(&(cog_gfx_window){});
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, renders);
    CHECK(gfx_api->lost_since(&losses));
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(2, renders);
    CHECK_EQ_INT(320, target_size.w);
    CHECK(!cog_gfx_device());
}

BODY(targeting)

TEST_CHILD(renders_into_no_device) {
    compose_headless_gfx();
    CHECK_EQ_INT(COG_GFX_FORMAT_NONE, gfx_api->get_screen_format());
    run_offscreen(render_counting, body_targeting);
}

TEST(on_headless_gfx_the_target_is_rgba8_srgb_with_no_device_behind_it_and_a_dropped_surface_leaves_none) {
    struct test_child child;
    SPAWN(renders_into_no_device, &child);
    check_child(&child);
}

// ---- Readbacks

static struct {
    cog_gfx_buffer buffer;
    cog_gfx_readback texture_read, buffer_read, closed;
    cog_gfx_readback_state states[2]; // after another pass of the same frame
    bool started;
} reading;

static void render_reading(void *, cog_gfx_texture target) {
    if (reading.started) return;
    reading.started = true;
    reading.texture_read = gfx_api->read_texture(target, &(cog_gfx_texture_region){.x = 3, .size = {5, 5}});
    reading.buffer_read = gfx_api->read_buffer(reading.buffer, 0, 8);
    reading.closed = gfx_api->read_texture(target, nullptr);
    gfx_api->readback_close(reading.closed);
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
    gfx_api->pass_end();
    reading.states[0] = gfx_api->readback_poll(reading.texture_read);
    reading.states[1] = gfx_api->readback_poll(reading.buffer_read);
}

static void reading_back(void) {
    reading.buffer =
        gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, (cog_bytes){"01234567", 8});
    CHECK(platform_api->test_step());
    CHECK(reading.texture_read.id && reading.buffer_read.id && reading.closed.id);
    cog_gfx_readback reads[] = {reading.texture_read, reading.buffer_read};
    for (int i = 0; i < 2; i++) {
        CHECK_EQ_INT(COG_GFX_READBACK_PENDING, reading.states[i]);
        CHECK_EQ_INT(COG_GFX_READBACK_FAILED, gfx_api->readback_poll(reads[i]));
        CHECK_EQ_PTR(nullptr, gfx_api->readback_get_data(reads[i]).ptr);
        gfx_api->readback_close(reads[i]);
    }
}

BODY(reading_back)

TEST_CHILD(reads_back_nothing) {
    compose_headless_gfx();
    run_offscreen(render_reading, body_reading_back);
}

TEST(on_headless_gfx_a_readback_is_pending_until_its_frames_present_then_failed_with_nothing_logged) {
    struct test_child child;
    SPAWN(reads_back_nothing, &child);
    check_child(&child);
}

static void reading_a_frame(void) {
    cog_gfx_readback readback = gfx_api->read_frame();
    CHECK_EQ_UINT(0, readback.id);
    CHECK_EQ_INT(COG_GFX_READBACK_FAILED, gfx_api->readback_poll(readback));
    CHECK_EQ_INT(0, gfx_api->readback_get_size(readback).w);
}

BODY(reading_a_frame)

TEST_CHILD(reads_no_frame) {
    compose_headless_gfx();
    run_offscreen(render_counting, body_reading_a_frame);
}

TEST(on_headless_gfx_a_frame_asked_for_fails_at_the_call_saying_why) {
    struct test_child child;
    SPAWN(reads_no_frame, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: gfx_api->read_frame: headless gfx draws nothing, so there is no frame to read\n",
                 after_version(&child));
}

// ---- Frames that leave nothing behind

static cog_gfx_atlas atlas;
static cog_gfx_sprite sprite;

static const uint8_t sprite_pixels[8 * 8 * 4] = {255};

// A read, a data binding and a sprite's update, whose page's mips a frame generates, each frame.
static void render_repeating(void *, cog_gfx_texture target) {
    gfx_api->readback_close(gfx_api->read_texture(target, nullptr));
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = COG_BYTES(sprite_pixels)});
    gfx_api->sprite_update(sprite, COG_BYTES(sprite_pixels));
    // Left begun, for the present to end.
}

static void repeating(void) {
    test_allocations_wait_for_workers();
    atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                  &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64, .mips = 3});
    sprite = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(sprite_pixels), (cog_size){8, 8},
                                   nullptr);
    // The first frames grow what is kept for good.
    for (int i = 0; i < 8; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(sprite));
    int64_t live = test_allocations_count_live();
    for (int i = 0; i < 100; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(live, test_allocations_count_live());
}

BODY(repeating)

TEST_CHILD(repeats_a_frame) {
    compose_with_gfx(cog_gfx_headless_register);
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    test_get_apis();
    run_offscreen(render_repeating, body_repeating);
}

TEST(on_headless_gfx_frames_that_read_bind_and_write_leave_nothing_behind) {
    struct test_child child;
    SPAWN(repeats_a_frame, &child);
    check_child(&child);
}

// ---- A loss

// The calls made in order, a letter each: U for an update, L for the lost event, R for a render.
static char calls[16];

static void hear(char letter) {
    size_t length = strlen(calls);
    if (length + 1 < sizeof calls) calls[length] = letter;
}

static void hear_update(void *) {
    hear('U');
}

static void hear_render(void *, cog_gfx_texture) {
    hear('R');
}

static void hear_loss(void *) {
    hear('L');
}

static void losing(void) {
    cog_gfx_sampler sampler = gfx_api->sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){});
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("UR", calls);
    memset(calls, 0, sizeof calls);
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    // The loss's own frame renders nothing, and the event comes before the next update.
    CHECK_EQ_STR("U", calls);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(sampler.id, &cog_gfx_sampler_resource));
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("ULUR", calls);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("ULURUR", calls);
}

BODY(losing)

TEST_CHILD(loses_no_device) {
    compose_headless_gfx();
    platform_api->on_update(hear_update, nullptr);
    gfx_api->on_lost(hear_loss, nullptr);
    run_offscreen(hear_render, body_losing);
}

TEST(on_headless_gfx_a_loss_is_taken_by_the_next_frame_which_renders_nothing_and_its_event_comes_once) {
    struct test_child child;
    SPAWN(loses_no_device, &child);
    check_child(&child);
}

// ---- Under builtin platform, a real window

static void opening_a_window(void) {
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK(cog_window_is_open());
    CHECK_EQ_UINT(3, renders);
    cog_size size = platform_api->window_reported_size();
    CHECK(size.w >= 320 && size.h >= 240);
    CHECK_EQ_INT(size.w, target_size.w);
    CHECK_EQ_INT(size.h, target_size.h);
    CHECK(!cog_loop_has_presented());
    // No device was made, so nothing could be drawn into it.
    CHECK(!cog_gfx_device());
}

BODY(opening_a_window)

TEST_CHILD(opens_a_window) {
    compose_headless_gfx();
    platform_api->on_render(render_counting, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_opening_a_window, nullptr));
}

TEST(on_headless_gfx_builtin_platform_opens_a_real_window_which_is_never_drawn_into) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(opens_a_window, &child);
    check_child(&child);
}

#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))

// On Linux and Windows nothing but its sleeps paces cog_run's loop here: elsewhere the display's ticks pace the frames.
constexpr uint64_t updates_wanted = 30;

static void update_until_wanted(void *) {
    if (++updates == updates_wanted) platform_api->quit();
}

TEST_CHILD(runs_in_a_window) {
    compose_headless_gfx();
    platform_api->on_update(update_until_wanted, nullptr);
    platform_api->on_render(render_counting, nullptr);
    platform_api->set_window_title("cog");
    cog_run();
    CHECK(renders > 0);
    // A frame renders as an update falls due and one more as it ends, and each sleep may end a tick of the system's
    // clock early, on Windows, for one more each: without the sleeps an update's step has thousands.
    CHECK(renders <= 4 * updates);
}

TEST(on_headless_gfx_cog_run_in_a_real_window_sleeps_between_frames) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(runs_in_a_window, &child);
    check_child(&child);
}

#endif

// ---- A scene's draws

static cog_scene scene;

static void render_scene(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    scene_api->render_forward(scene, target);
}

// Three quads, one out of the camera's sight, and the passes the last frame drew, printed.
static void drawing_a_scene(void) {
    cog_world world = ecs_api->world_create();
    scene = scene_api->create(world);
    scene_inspect(true);
    const cog_transform origin = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 0, 1}};
    entity_in(world, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
              (const void *const[]){&origin, &camera}, 2);
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/quad");
    for (int i = 0; i < 3; i++) {
        const cog_transform transform = {{(float)i * 120, 0, 0}, cog_quat_identity(), {100, 100, 1}};
        entity_in(world,
                  (const cog_component[]){scene_api->node_component(), scene_api->transform_component(),
                                          scene_api->mesh_component()},
                  (const void *const[]){&(cog_node){}, &transform, &mesh}, 3);
    }
    uint32_t count = 0;
    const scene_inspected_pass *passes = nullptr;
    // Drawn once its shader's variant is ready, on the web some frames after it is asked for.
    do {
        CHECK(platform_api->test_step());
        passes = scene_inspection(&count);
    } while (!count || !passes[0].draw_count);
    for (uint32_t i = 0; i < count; i++) {
        printf("pass %s: %" PRIu32 " draws, %" PRIu32 " culled\n", passes[i].name, passes[i].draw_count,
               passes[i].culled_count);
        for (uint32_t j = 0; j < passes[i].draw_count; j++) {
            const scene_inspected_draw *draw = &passes[i].draws[j];
            printf("  %" PRIu32 " instances:", draw->instance_count);
            for (uint32_t k = 0; k < draw->instance_count; k++) printf(" %" PRIu32, draw->entities[k].index);
            printf("\n");
        }
    }
}

BODY(drawing_a_scene)

TEST_CHILD(draws_a_scene_on_builtin) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(render_scene, body_drawing_a_scene);
}

TEST_CHILD(draws_a_scene_on_headless) {
    compose_headless_gfx();
    run_offscreen(render_scene, body_drawing_a_scene);
}

TEST(on_headless_gfx_scenes_inspection_hook_sees_the_draws_it_sees_on_builtin) {
    struct test_child builtin, headless;
    SPAWN(draws_a_scene_on_builtin, &builtin);
    SPAWN(draws_a_scene_on_headless, &headless);
    CHECK_EQ_INT(0, builtin.exit_code);
    CHECK_EQ_INT(0, headless.exit_code);
    CHECK(strstr(after_version(&headless), "2 instances:"));
    CHECK_EQ_STR(after_version(&builtin), after_version(&headless));
}
