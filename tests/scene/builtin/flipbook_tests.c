// Flipbooks (api.md, scene; architecture.md, Scene, Flipbooks): the frame at a time from uneven durations or one frame
// rate, refused creates, the frame of 0, a stale animation or one of another format, a flipbook of frames still
// decoding returned at once, and an entity's bounds covering every frame, in this process; then, each in a child
// stepping an offscreen cog_test_run a quarter of a second at a time, frames shown for exactly their durations,
// looping, held, at a new speed and in copies made at different times, as scene_api->animation_get_flipbook_frame names
// them, frames at their own sizes and pivots, an entity drawn while its largest frame reaches into the view, a flipbook
// batched with still sprites and tinted, cuts and stops, and frames that decode later, read back at probe pixels.

#include "gfx/builtin/gfx.h"
#include "gfx/images.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// An atlas of RGBA8_SRGB pages of 64 pixels, sampled with nearest filtering.
static cog_gfx_atlas make_atlas(void) {
    return gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                              .filter = COG_GFX_FILTER_NEAREST,
                                                                              .page_size = 64});
}

// A w by h sprite of one RGBA colour, pivoted at pivot, inserted into atlas.
static cog_gfx_sprite solid(cog_gfx_atlas atlas, int w, int h, const uint8_t rgba[4], cog_vec2 pivot) {
    uint8_t pixels[32 * 32][4];
    for (int i = 0; i < w * h; i++) memcpy(pixels[i], rgba, 4);
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, (cog_bytes){pixels, (size_t)(w * h * 4)},
                                 (cog_size){w, h}, &(cog_gfx_sprite_desc){.pivot = pivot});
}

static const uint8_t red_rgba[4] = {255, 0, 0, 255}, green_rgba[4] = {0, 255, 0, 255},
                     blue_rgba[4] = {0, 0, 255, 255}, white_rgba[4] = {255, 255, 255, 255},
                     cyan_rgba[4] = {0, 255, 255, 255}, yellow_rgba[4] = {255, 255, 0, 255};

// An 8 by 8 sprite of one colour, pivoted at its centre.
static cog_gfx_sprite square_of(cog_gfx_atlas atlas, const uint8_t rgba[4]) {
    return solid(atlas, 8, 8, rgba, (cog_vec2){0, 0});
}

// Uneven durations, as Aseprite exports them: frames end at 0.5, 0.75 and 1.5 seconds.
static const float uneven[] = {0.5f, 0.25f, 0.75f};

// ---- the frame at a time, with no device

TEST(a_flipbook_of_uneven_durations_or_one_frame_rate_names_the_frame_shown_at_each_time_and_the_last_past_its_end) {
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite frames[] = {square_of(atlas, red_rgba), square_of(atlas, green_rgba), square_of(atlas, blue_rgba)};
    cog_animation run = scene_api->animation_create_flipbook(core_api->new_resource_id(), frames, 3, uneven, 0);
    CHECK(run.id != 0);
    const float times[] = {-1, 0, 0.49f, 0.5f, 0.74f, 0.75f, 1.49f, 1.5f, 100};
    const uint32_t shown[] = {0, 0, 0, 1, 1, 2, 2, 2, 2};
    for (size_t i = 0; i < sizeof times / sizeof times[0]; i++)
        CHECK_EQ_UINT(shown[i], scene_api->animation_get_flipbook_frame(run, times[i]));
    // One rate for all: frames end at 0.25, 0.5 and 0.75; durations given win over it.
    cog_animation even = scene_api->animation_create_flipbook(core_api->new_resource_id(), frames, 3, nullptr, 4);
    CHECK_EQ_UINT(0, scene_api->animation_get_flipbook_frame(even, 0.24f));
    CHECK_EQ_UINT(1, scene_api->animation_get_flipbook_frame(even, 0.25f));
    CHECK_EQ_UINT(2, scene_api->animation_get_flipbook_frame(even, 0.5f));
    CHECK_EQ_UINT(2, scene_api->animation_get_flipbook_frame(even, 0.8f));
    cog_animation both = scene_api->animation_create_flipbook(core_api->new_resource_id(), frames, 3, uneven, 4);
    CHECK_EQ_UINT(0, scene_api->animation_get_flipbook_frame(both, 0.3f));
    cog_animation one = scene_api->animation_create_flipbook(core_api->new_resource_id(), frames, 1, nullptr, 10);
    CHECK_EQ_UINT(0, scene_api->animation_get_flipbook_frame(one, 5));
    scene_api->animation_destroy(run);
    scene_api->animation_destroy(even);
    scene_api->animation_destroy(both);
    scene_api->animation_destroy(one);
    gfx_api->atlas_destroy(atlas);
}

// Checks that a flipbook's create returned 0 and set the last error to expected.
#define REFUSED(expected, animation)                                                                                   \
    do {                                                                                                               \
        CHECK_EQ_UINT(0, (animation).id);                                                                              \
        CHECK_EQ_STR(expected, core_api->get_last_error());                                                                  \
    } while (0)

#define CREATE "scene_api->animation_create_flipbook: "

TEST(a_flipbook_of_no_frames_frames_of_several_atlases_a_stale_or_0_frame_or_no_timing_is_0_and_sets_the_last_error) {
    EXPECT_ERROR(CREATE "frames is NULL");
    EXPECT_ERROR(CREATE "count is 0");
    EXPECT_ERROR(CREATE "durations is NULL and fps is 0, not a finite number above 0");
    EXPECT_ERROR(CREATE "durations is NULL and fps is nan, not a finite number above 0");
    EXPECT_ERROR(CREATE "durations[1] is -1, not a finite number above 0");
    EXPECT_ERROR(CREATE "frames[1] is 0");
    EXPECT_ERROR(CREATE "frames[0] and frames[2] are of different atlases");
    EXPECT_ERROR(CREATE "resource 0x");
    cog_gfx_atlas atlas = make_atlas(), other = make_atlas(), doomed = make_atlas();
    cog_gfx_sprite a = square_of(atlas, red_rgba), b = square_of(atlas, green_rgba),
                   elsewhere = square_of(other, red_rgba), stale = square_of(doomed, red_rgba);
    gfx_api->atlas_destroy(doomed);
    cog_resource res = core_api->new_resource_id();
    cog_gfx_sprite frames[] = {a, b, elsewhere};
    REFUSED(CREATE "frames is NULL", scene_api->animation_create_flipbook(res, nullptr, 2, nullptr, 10));
    REFUSED(CREATE "count is 0", scene_api->animation_create_flipbook(res, frames, 0, nullptr, 10));
    REFUSED(CREATE "durations is NULL and fps is 0, not a finite number above 0",
            scene_api->animation_create_flipbook(res, frames, 2, nullptr, 0));
    REFUSED(CREATE "durations is NULL and fps is nan, not a finite number above 0",
            scene_api->animation_create_flipbook(res, frames, 2, nullptr, NAN));
    REFUSED(CREATE "durations[1] is -1, not a finite number above 0",
            scene_api->animation_create_flipbook(res, frames, 2, (const float[]){1, -1}, 0));
    REFUSED(CREATE "frames[1] is 0", scene_api->animation_create_flipbook(res, (cog_gfx_sprite[]){a, {}}, 2, nullptr, 10));
    REFUSED(CREATE "frames[0] and frames[2] are of different atlases",
            scene_api->animation_create_flipbook(res, frames, 3, nullptr, 10));
    char expected[160];
    snprintf(expected, sizeof expected, CREATE "resource 0x%016llx is stale", (unsigned long long)stale.id);
    REFUSED(expected, scene_api->animation_create_flipbook(res, (cog_gfx_sprite[]){a, stale}, 2, nullptr, 10));
    // Refused, res is still free for a flipbook.
    CHECK_EQ_UINT(res.id, scene_api->animation_create_flipbook(res, frames, 2, nullptr, 10).id);
    scene_api->animation_destroy((cog_animation){res.id});
    gfx_api->atlas_destroy(atlas);
    gfx_api->atlas_destroy(other);
}

TEST(the_frame_of_animation_0_is_0_silently_and_of_a_stale_animation_or_one_of_another_format_0_and_logged) {
    EXPECT_ERROR("scene_api->animation_get_flipbook_frame: resource 0x");
    EXPECT_ERROR("is no flipbook");
    char before[256];
    snprintf(before, sizeof before, "%s", core_api->get_last_error());
    CHECK_EQ_UINT(0, scene_api->animation_get_flipbook_frame((cog_animation){}, 1));
    CHECK_EQ_STR(before, core_api->get_last_error());
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite frames[] = {square_of(atlas, red_rgba), square_of(atlas, green_rgba)};
    cog_animation gone = scene_api->animation_create_flipbook(core_api->new_resource_id(), frames, 2, nullptr, 10);
    scene_api->animation_destroy(gone);
    char expected[128];
    snprintf(expected, sizeof expected, "scene_api->animation_get_flipbook_frame: resource 0x%016llx is stale",
             (unsigned long long)gone.id);
    CHECK_EQ_UINT(0, scene_api->animation_get_flipbook_frame(gone, 0.15f));
    CHECK_EQ_STR(expected, core_api->get_last_error());
    const float data[] = {1, 2, 3};
    cog_animation plain = scene_api->animation_create(core_api->new_resource_id(), COG_BYTES(data), 1);
    snprintf(expected, sizeof expected, "scene_api->animation_get_flipbook_frame: animation 0x%016llx is no flipbook",
             (unsigned long long)plain.id);
    CHECK_EQ_UINT(0, scene_api->animation_get_flipbook_frame(plain, 0.5f));
    CHECK_EQ_STR(expected, core_api->get_last_error());
    scene_api->animation_destroy(plain);
    gfx_api->atlas_destroy(atlas);
}

TEST(a_flipbook_of_a_frame_still_decoding_returns_its_handle_at_once_with_no_error_and_gives_frame_0_until_ready) {
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite decoding =
        gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(quadrants_jpg), nullptr);
    cog_gfx_sprite frames[] = {square_of(atlas, red_rgba), decoding};
    char before[256];
    snprintf(before, sizeof before, "%s", core_api->get_last_error());
    cog_animation run = scene_api->animation_create_flipbook(core_api->new_resource_id(), frames, 2, nullptr, 10);
    CHECK(run.id != 0);
    CHECK_EQ_STR(before, core_api->get_last_error());
    CHECK_EQ_UINT(0, scene_api->animation_get_flipbook_frame(run, 0.15f));
    scene_api->animation_destroy(run);
    // Gone before its decode is let go, so its item ends without reading the atlas destroyed next.
    gfx_api->sprite_destroy(decoding);
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    gfx_api->atlas_destroy(atlas);
}

// entity's bounds as its sprite places quad's, at the scene's update, from its cog_sprite_data and what it plays.
static cog_box sprite_bounds(cog_scene scene, cog_world world, cog_entity entity, cog_box quad) {
    scene_api->update(scene);
    return scene_sprite_bounds(ecs_api->entity_read(world, entity, scene_api->sprite_data_component()),
                               ecs_api->entity_read(world, entity, scene_api->animation_state_component()), quad, "test");
}

// Sets entity's cog_sprite to sprite at size, in white.
static void show_sprite(cog_world world, cog_entity entity, cog_gfx_sprite sprite, cog_vec2 size) {
    put(world, entity, scene_api->sprite_component(), &(cog_sprite){sprite, size, {255, 255, 255, 255}});
}

TEST(a_sprite_entity_playing_a_flipbook_is_bounded_by_every_frame_at_its_own_size_and_pivot_or_at_its_size) {
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite small = solid(atlas, 4, 4, red_rgba, (cog_vec2){0, 0}),
                   wide = solid(atlas, 32, 8, green_rgba, (cog_vec2){0.5f, 0});
    cog_animation run =
        scene_api->animation_create_flipbook(core_api->new_resource_id(), (cog_gfx_sprite[]){small, wide}, 2, nullptr, 4);
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->transform_component()}, nullptr, 1,
                                            &entity);
    drain(world, buffer);
    show_sprite(world, entity, small, (cog_vec2){0, 0});
    const cog_box quad = {{-0.5f, -0.5f, 0}, {0.5f, 0.5f, 0}};
    cog_box bounds = sprite_bounds(scene, world, entity, quad);
    CHECK_EQ_FLOAT(-2, bounds.min.x, 1e-5f);
    CHECK_EQ_FLOAT(2, bounds.max.x, 1e-5f);
    // The small frame about the entity, the wide one to its left, its right edge at the entity.
    scene_api->animation_play(scene, entity, run, true, 0);
    bounds = sprite_bounds(scene, world, entity, quad);
    CHECK_EQ_FLOAT(-32, bounds.min.x, 1e-5f);
    CHECK_EQ_FLOAT(2, bounds.max.x, 1e-5f);
    CHECK_EQ_FLOAT(-4, bounds.min.y, 1e-5f);
    CHECK_EQ_FLOAT(4, bounds.max.y, 1e-5f);
    // A size given: every frame at it, around its own pivot.
    show_sprite(world, entity, small, (cog_vec2){10, 10});
    bounds = sprite_bounds(scene, world, entity, quad);
    CHECK_EQ_FLOAT(-10, bounds.min.x, 1e-5f);
    CHECK_EQ_FLOAT(5, bounds.max.x, 1e-5f);
    CHECK_EQ_FLOAT(-5, bounds.min.y, 1e-5f);
    CHECK_EQ_FLOAT(5, bounds.max.y, 1e-5f);
    // Stopped, its own sprite's.
    scene_api->animation_stop(scene, entity);
    bounds = sprite_bounds(scene, world, entity, quad);
    CHECK_EQ_FLOAT(-5, bounds.min.x, 1e-5f);
    CHECK_EQ_FLOAT(5, bounds.max.x, 1e-5f);
    scene_api->destroy(scene);
    scene_api->animation_destroy(run);
    gfx_api->atlas_destroy(atlas);
}

#include "offscreen.h"

// A cog_test_run of the offscreen target stepping a quarter of a second, exact in a float and a double, at a time.
static void run_in_quarters(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true,
                                                  .size = {target_width, target_height},
                                                  .frame_time = 0.25f},
                                 body, nullptr));
}

// Steps once, checking that entity, playing flipbook, has frame named shown on the CPU, as drawn at the probe points.
#define SHOWS(entity, flipbook, frame, ...)                                                                            \
    do {                                                                                                               \
        PROBE(__VA_ARGS__);                                                                                            \
        CHECK_EQ_UINT(frame, scene_api->animation_get_flipbook_frame(flipbook, scene_api->animation_get_time(scene, entity)));       \
    } while (0)

// ---- uneven durations, each frame drawn for exactly its own, looping, held, and at a new speed

static void timing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite frames[] = {square_of(atlas, red_rgba), square_of(atlas, green_rgba), square_of(atlas, blue_rgba)};
    cog_animation run = scene_api->animation_create_flipbook(core_api->new_resource_id(), frames, 3, uneven, 0);
    cog_entity looping = sprite_entity(scene_world, frames[0], (cog_vec2){0, 0}, -100, 0),
               held = sprite_entity(scene_world, frames[0], (cog_vec2){0, 0}, 100, 0);
    CHECK(settle_sprite(frames[2]));
    scene_api->animation_play(scene, looping, run, true, 0);
    scene_api->animation_play(scene, held, run, false, 0);
    // Each step draws a quarter of a second on: red for 0.5, green for 0.25, blue for 0.75.
    SHOWS(looping, run, 0, {AT(-100, 0), RED}, {AT(100, 0), RED});
    CHECK_EQ_UINT(0, scene_api->animation_get_flipbook_frame(run, scene_api->animation_get_time(scene, held)));
    SHOWS(looping, run, 1, {AT(-100, 0), GREEN}, {AT(100, 0), GREEN});
    SHOWS(looping, run, 2, {AT(-100, 0), BLUE}, {AT(100, 0), BLUE});
    SHOWS(looping, run, 2, {AT(-100, 0), BLUE}, {AT(100, 0), BLUE});
    SHOWS(looping, run, 2, {AT(-100, 0), BLUE}, {AT(100, 0), BLUE});
    // Looping, it wraps to the first frame at 1.5; not, the last stays.
    SHOWS(looping, run, 0, {AT(-100, 0), RED}, {AT(100, 0), BLUE});
    CHECK_EQ_UINT(2, scene_api->animation_get_flipbook_frame(run, scene_api->animation_get_time(scene, held)));
    SHOWS(looping, run, 0, {AT(-100, 0), RED}, {AT(100, 0), BLUE});
    SHOWS(looping, run, 1, {AT(-100, 0), GREEN}, {AT(100, 0), BLUE});
    // At twice the speed, from 0.5: 1, then 1.5 wrapped to 0, then 0.5.
    scene_api->animation_set_speed(scene, looping, 2);
    SHOWS(looping, run, 2, {AT(-100, 0), BLUE});
    SHOWS(looping, run, 0, {AT(-100, 0), RED});
    SHOWS(looping, run, 1, {AT(-100, 0), GREEN});
    // Backwards at half speed, from 0.5: 0.375, then 0.25.
    scene_api->animation_set_speed(scene, looping, -0.5f);
    SHOWS(looping, run, 0, {AT(-100, 0), RED});
    SHOWS(looping, run, 0, {AT(-100, 0), RED});
}

BODY(timing)

TEST_CHILD(flipbook_times) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_in_quarters(body_timing);
}

TEST(a_flipbook_shows_each_frame_for_exactly_its_duration_wraps_when_looping_holds_the_last_frame_and_follows_its_speed) {
    struct test_child child;
    SPAWN(flipbook_times, &child);
    check_child(&child);
}

// ---- a prefab's copies, each playing the flipbook from when it appears

static cog_entity copy_at(cog_prefab prefab, float x) {
    const cog_transform transform = {{x, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_entity root;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = 1, .components = (const cog_component[]){scene_api->transform_component()},
        .values = (const void *const[]){&transform}, .component_count = 1, .roots = &root});
    drain(scene_world, buffer);
    return root;
}

// A prefab of one entity showing sprite and playing flipbook once, from start.
static cog_prefab create_playing_prefab(cog_gfx_sprite sprite, cog_animation flipbook, float start) {
    const cog_sprite shown = {.sprite = sprite, .color = {255, 255, 255, 255}};
    const cog_animation_state state = {.current = {flipbook, start, 1, false}};
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity root;
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->sprite_component(), scene_api->animation_state_component()},
        (const void *const[]){&shown, &state}, 2, &root);
    return ecs_api->prefab_create(core_api->new_resource_id(), buffer, root);
}

static void copying(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite frames[] = {square_of(atlas, red_rgba), square_of(atlas, green_rgba), square_of(atlas, blue_rgba)};
    cog_animation run = scene_api->animation_create_flipbook(core_api->new_resource_id(), frames, 3, uneven, 0);
    cog_prefab prefab = create_playing_prefab(frames[0], run, 0), delayed = create_playing_prefab(frames[0], run, 0.5f);
    sprite_entity(scene_world, frames[0], (cog_vec2){0, 0}, 0, 0);
    CHECK(settle_sprite(frames[2]));
    copy_at(prefab, -200);
    PROBE({AT(-200, 0), RED});
    PROBE({AT(-200, 0), GREEN});
    copy_at(prefab, -100);
    cog_entity last = copy_at(delayed, 100);
    PROBE({AT(-200, 0), BLUE}, {AT(-100, 0), RED}, {AT(100, 0), RED});
    PROBE({AT(-200, 0), BLUE}, {AT(-100, 0), GREEN}, {AT(100, 0), RED});
    PROBE({AT(-200, 0), BLUE}, {AT(-100, 0), BLUE}, {AT(100, 0), RED});
    SHOWS(last, run, 1, {AT(-200, 0), BLUE}, {AT(-100, 0), BLUE}, {AT(100, 0), GREEN});
}

BODY(copying)

TEST_CHILD(flipbook_copies) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_in_quarters(body_copying);
}

TEST(copies_of_a_prefab_made_at_different_times_each_show_a_flipbook_from_its_first_frame_and_a_start_delays_it) {
    struct test_child child;
    SPAWN(flipbook_copies, &child);
    check_child(&child);
}

// ---- each frame at its own size and pivot, and culled by its largest frame

static bool listed(cog_entity entity, const cog_entity *list, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (same_entity(list[i], entity)) return true;
    return false;
}

static void sizing(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_gfx_atlas atlas = make_atlas();
    // The small frame about its entity, the wide one to its left, its right edge at its entity.
    cog_gfx_sprite small = solid(atlas, 4, 4, red_rgba, (cog_vec2){0, 0}),
                   wide = solid(atlas, 32, 8, green_rgba, (cog_vec2){0.5f, 0});
    cog_animation run =
        scene_api->animation_create_flipbook(core_api->new_resource_id(), (cog_gfx_sprite[]){small, wide}, 2, nullptr, 4);
    cog_entity entity = sprite_entity(scene_world, small, (cog_vec2){0, 0}, 0, 0);
    // Past the target's right edge, at 320: its small frame lies outside the view, its wide one reaches into it. The
    // still sprite beside it, of the small frame alone, is culled.
    cog_entity edge = sprite_entity(scene_world, small, (cog_vec2){0, 0}, 330, 0),
               still = sprite_entity(scene_world, small, (cog_vec2){0, 0}, 330, 50);
    CHECK(settle_sprite(wide));
    scene_api->animation_play(scene, entity, run, true, 0);
    scene_api->animation_play(scene, edge, run, true, 0);
    // Played from now, the next render is 0.25 in: the wide frame, then the small one.
    PROBE({AT(-1, 0), GREEN}, {AT(-31, 3), GREEN}, {AT(-31, -3), GREEN}, {AT(1, 0), MAGENTA}, {AT(-33, 0), MAGENTA},
          {AT(-16, 5), MAGENTA}, {AT(310, 0), GREEN});
    scene_inspect(true);
    PROBE({AT(0, 0), RED}, {AT(-2, 1), RED}, {AT(1, -1), RED}, {AT(2, 0), MAGENTA}, {AT(-3, 0), MAGENTA},
          {AT(-10, 0), MAGENTA}, {AT(310, 0), MAGENTA});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK(!listed(edge, pass->culled, pass->culled_count));
    CHECK(listed(still, pass->culled, pass->culled_count));
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK(listed(edge, pass->draws[0].entities, pass->draws[0].instance_count));
}

BODY(sizing)

TEST_CHILD(flipbook_sizes) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_in_quarters(body_sizing);
}

TEST(frames_at_their_own_sizes_and_pivots_each_draw_at_their_own_and_an_entity_whose_largest_frame_reaches_the_view_is_drawn) {
    struct test_child child;
    SPAWN(flipbook_sizes, &child);
    check_child(&child);
}

// ---- one draw with still sprites of its atlas, tinted by its entity's colour

static void batching(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite white = square_of(atlas, white_rgba), cyan = square_of(atlas, cyan_rgba);
    cog_animation run = scene_api->animation_create_flipbook(core_api->new_resource_id(), (cog_gfx_sprite[]){white, cyan}, 2,
                                                      nullptr, 4);
    cog_entity before = sprite_entity(scene_world, white, (cog_vec2){0, 0}, -100, 0),
               entity = sprite_entity(scene_world, white, (cog_vec2){0, 0}, 0, 0),
               after = sprite_entity(scene_world, cyan, (cog_vec2){0, 0}, 100, 0);
    write_sprite_color(scene_world, entity, (cog_color){255, 255, 0, 255});
    write_sprite_color(scene_world, before, (cog_color){255, 0, 0, 255});
    CHECK(settle_sprite(cyan));
    scene_api->animation_play(scene, entity, run, true, 0);
    scene_inspect(true);
    // Its cyan frame and its white one, each tinted yellow.
    PROBE({AT(0, 0), GREEN}, {AT(-100, 0), RED}, {AT(100, 0), CYAN});
    PROBE({AT(0, 0), YELLOW}, {AT(-100, 0), RED}, {AT(100, 0), CYAN});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(3, pass->draws[0].instance_count);
    CHECK_EQ_UINT(material_of(scene_world, after).id, pass->draws[0].material.id);
}

BODY(batching)

TEST_CHILD(flipbook_batches) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_in_quarters(body_batching);
}

TEST(a_flipbook_entity_and_still_sprites_of_its_atlas_are_one_draw_and_its_colour_tints_every_frame) {
    struct test_child child;
    SPAWN(flipbook_batches, &child);
    check_child(&child);
}

// ---- another flipbook played with a fade cuts, and a stop shows the entity's own sprite

static void cutting(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite own = square_of(atlas, yellow_rgba), red = square_of(atlas, red_rgba),
                   blue = square_of(atlas, blue_rgba);
    cog_animation reds = scene_api->animation_create_flipbook(core_api->new_resource_id(), &red, 1, nullptr, 1),
                  blues = scene_api->animation_create_flipbook(core_api->new_resource_id(), &blue, 1, nullptr, 1);
    cog_entity entity = sprite_entity(scene_world, own, (cog_vec2){0, 0}, 0, 0);
    CHECK(settle_sprite(blue));
    PROBE({AT(0, 0), YELLOW});
    scene_api->animation_play(scene, entity, reds, true, 0);
    PROBE({AT(0, 0), RED});
    // A fade of a second would show a quarter of the way, mixed; a flipbook cuts.
    scene_api->animation_play(scene, entity, blues, true, 1);
    PROBE({AT(0, 0), BLUE});
    scene_api->animation_stop(scene, entity);
    PROBE({AT(0, 0), YELLOW});
}

BODY(cutting)

TEST_CHILD(flipbook_cuts) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_in_quarters(body_cutting);
}

TEST(playing_another_flipbook_with_a_fade_cuts_at_once_and_stopping_shows_the_entitys_own_sprite) {
    struct test_child child;
    SPAWN(flipbook_cuts, &child);
    check_child(&child);
}

// ---- frames decoding when it is made: played at its timings once ready; failed by a frame or by mixed atlases

// A flipbook's frames and durations, made by the loader of its id.
typedef struct flipbook_of {
    cog_gfx_sprite frames[2];
    float durations[2];
} flipbook_of;

static void load_flipbook(void *payload, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    flipbook_of *of = payload;
    scene_api->animation_create_flipbook(res, of->frames, 2, of->durations, 0);
}

static const char ready_id[] = "gen/ready.flipbook", mixed_id[] = "gen/mixed.flipbook",
                  broken_id[] = "gen/broken.flipbook";

static void waiting(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_atlas atlas = make_atlas(), other = make_atlas();
    cog_gfx_sprite own = square_of(atlas, yellow_rgba), green = square_of(atlas, green_rgba);
    cog_gfx_sprite decoding =
                       gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(quadrants_jpg), nullptr),
                   elsewhere =
                       gfx_api->atlas_insert_image(core_api->new_resource_id(), other, COG_BYTES(quadrants_jpg), nullptr);
    const uint8_t garbage[] = {0xff, 0xd8, 1, 2, 3};
    cog_gfx_sprite failing = gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(garbage), nullptr);
    static flipbook_of ready, mixed, broken;
    ready = (flipbook_of){{decoding, green}, {0.5f, 0.25f}};
    mixed = (flipbook_of){{elsewhere, green}, {0.5f, 0.25f}};
    broken = (flipbook_of){{green, failing}, {0.5f, 0.25f}};
    core_api->loader_register(ready_id, 0, load_flipbook, &ready);
    core_api->loader_register(mixed_id, 0, load_flipbook, &mixed);
    core_api->loader_register(broken_id, 0, load_flipbook, &broken);
    cog_animation run = scene_api->animation_get(ready_id);
    scene_api->animation_get(mixed_id);
    scene_api->animation_get(broken_id);
    cog_entity entity = sprite_entity(scene_world, own, (cog_vec2){0, 0}, 0, 0);
    scene_api->animation_play(scene, entity, run, true, 0);
    CHECK(settle_sprite(own));
    // While its frames decode, it is PENDING, the entity shows its own sprite, and the frame at any time is 0.
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state(ready_id));
    PROBE({AT(0, 0), YELLOW});
    CHECK_EQ_UINT(0, scene_api->animation_get_flipbook_frame(run, 0.6f));
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    CHECK(settle_id(ready_id) && settle_id(mixed_id) && settle_id(broken_id));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(ready_id));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(mixed_id));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(broken_id));
    CHECK_EQ_STR("", core_api->get_last_error());
    // Played from now at its timings: the decoded quadrants for 0.5, then green for 0.25.
    scene_api->animation_play(scene, entity, run, true, 0);
    const uint8_t t = jpeg_tolerance;
    SHOWS(entity, run, 0, {AT(-4, 4), RED, t}, {AT(4, 4), GREEN, t}, {AT(-4, -4), BLUE, t}, {AT(4, -4), WHITE, t});
    SHOWS(entity, run, 1, {AT(0, 0), GREEN}, {AT(-6, 0), BLACK});
    SHOWS(entity, run, 0, {AT(-4, 4), RED, t}, {AT(4, -4), WHITE, t});
}

BODY(waiting)

TEST_CHILD(flipbook_waits) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_in_quarters(body_waiting);
}

TEST(a_flipbook_of_frames_decoding_plays_at_its_timings_once_ready_and_a_failed_frame_or_mixed_atlases_fail_it_logged) {
    struct test_child child;
    SPAWN(flipbook_waits, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "\"gen/mixed.flipbook\": animation: frames 0 and 1 are of different atlases"));
    CHECK(strstr(child.output, "\"gen/broken.flipbook\": animation: frame 1 failed"));
}
