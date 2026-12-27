// What background work made, uploaded within the background budget (architecture.md, Jobs): each in a child stepping
// an offscreen cog_test_run. On builtin gfx and on headless alike, uploads take a step's budget in the order they were
// made, at least one a step and none with a budget of 0, and hold the background items back, while what the game makes
// is there in the same step. On a device, with a budget of 0 keeping them waiting: the game's writes into what waits,
// from the update and from the render, land after it, a texture's, an image's and a sprite's; a destroyed one is never
// uploaded; the game's sprite in the same atlas waits for none; a read of one that waits gives nothing, silently; and
// a device loss leaves a texture that waits to land on the new device, its id not requested again, and the reload of
// one that was there waits as its load did, and takes the game's update.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"
#include "gfx/compose.h"
#include "gfx/images.h"
#include "gfx/resources.h"
#include "run.h"
#include "test.h"

#include <string.h>

#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

static const uint8_t red[] = {255, 0, 0, 255}, green[] = {0, 255, 0, 255}, blue[] = {0, 0, 255, 255},
                     clear[] = {0, 0, 0, 0};

// A texture of one pixel.
static cog_gfx_texture create_pixel(cog_resource res, const uint8_t pixel[4]) {
    return gfx_api->texture_create(
        res, &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {1, 1}, .data = {pixel, 4}});
}

static bool create_red_item(void *textures, uint32_t index) {
    ((cog_gfx_texture *)textures)[index] = create_pixel(core_api->new_resource_id(), red);
    return true;
}

static bool is_ready(cog_gfx_texture texture) {
    return gfx_api->texture_get_state(texture) == COG_RESOURCE_READY;
}

// ---- the budget, on both implementations

static const cog_platform_api *wrapped_platform;
static cog_platform_api ticking_platform;

// The steps' clock, a second later each time it is read, so that every upload takes a second: gfx's alone, the
// background items keeping to the steps' own.
static double read_ticking_clock(void) {
    static double ticks;
    return wrapped_platform->clock() + ticks++;
}

static void *construct_ticking_platform(void *, const void *current, uint32_t *) {
    wrapped_platform = current;
    ticking_platform = *wrapped_platform;
    ticking_platform.clock = read_ticking_clock;
    return &ticking_platform;
}

static bool finish_item(void *, uint32_t) {
    return true;
}

// How many of the first count textures are ready, the rest pending: UINT32_MAX where a later one is ready before.
static uint32_t count_ready(const cog_gfx_texture *textures, uint32_t count) {
    uint32_t ready = 0;
    while (ready < count && is_ready(textures[ready])) ready++;
    for (uint32_t i = ready; i < count; i++)
        if (is_ready(textures[i])) return UINT32_MAX;
    return ready;
}

static void spending_the_budget(void) {
    cog_gfx_texture textures[6];
    run_job(create_red_item, textures, 6);
    // Two uploads of a second pass 1.5 s, and one passes half a second.
    core_api->set_background_budget(1.5f);
    cog_gfx_texture own = create_pixel(core_api->new_resource_id(), red);
    cog_job items = core_api->job_run(finish_item, nullptr, 1, COG_JOB_BACKGROUND);
    CHECK(platform_api->test_step());
    CHECK(is_ready(own));
    CHECK_EQ_UINT(2, count_ready(textures, 6));
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(4, count_ready(textures, 6));
    core_api->set_background_budget(0.5f);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(5, count_ready(textures, 6));
    core_api->set_background_budget(0);
    own = create_pixel(core_api->new_resource_id(), red);
    CHECK(platform_api->test_step());
    CHECK(is_ready(own));
    CHECK_EQ_UINT(5, count_ready(textures, 6));
    // The items waited for the uploads, and run once these leave some of the budget.
    CHECK(!core_api->job_is_done(items));
    core_api->set_background_budget(1.5f);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(6, count_ready(textures, 6));
    CHECK(core_api->job_is_done(items));
}

BODY(spending_the_budget)

static void spend_the_budget_on(void (*register_gfx)(void)) {
    compose_with_gfx(register_gfx);
    cog_api_register(COG_PLATFORM_API, construct_ticking_platform, nullptr);
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {8, 8}}, body_spending_the_budget,
                                 nullptr));
}

TEST_CHILD(spends_the_budget_on_builtin) {
    spend_the_budget_on(cog_gfx_builtin_register);
}

TEST_CHILD(spends_the_budget_on_headless) {
    spend_the_budget_on(cog_gfx_headless_register);
}

TEST(uploads_from_background_work_take_the_budget_in_order_before_its_items_and_the_games_wait_for_none) {
    struct test_child builtin, headless;
    SPAWN(spends_the_budget_on_builtin, &builtin);
    check_child(&builtin);
    SPAWN(spends_the_budget_on_headless, &headless);
    check_child(&headless);
}

// ---- pixels read back, and writes from the render callback

static struct {
    cog_gfx_texture texture; // read by the next render
    cog_gfx_texture_region region;
    cog_gfx_readback readback;
    bool tried;
    cog_gfx_texture written; // turned green by the next render
} render_work;

static void render(void *, cog_gfx_texture) {
    if (render_work.written.id) gfx_api->texture_update(render_work.written, nullptr, COG_BYTES(green));
    render_work.written = (cog_gfx_texture){};
    if (!render_work.texture.id || render_work.tried) return;
    render_work.readback = gfx_api->read_texture(render_work.texture, &render_work.region);
    render_work.tried = true;
}

// Reads the pixel of texture's layer at x, y in the next render, and checks it.
static void check_pixel(cog_gfx_texture texture, uint32_t layer, int32_t x, int32_t y, const uint8_t expected[4]) {
    render_work.texture = texture;
    render_work.region = (cog_gfx_texture_region){.layer = layer, .x = x, .y = y, .size = {1, 1}};
    render_work.tried = false;
    while (!render_work.tried || gfx_api->readback_poll(render_work.readback) == COG_GFX_READBACK_PENDING)
        CHECK(platform_api->test_step());
    cog_bytes data = gfx_api->readback_get_data(render_work.readback);
    CHECK_EQ_UINT(4, data.size);
    CHECK(!memcmp(expected, data.ptr, 4));
    gfx_api->readback_close(render_work.readback);
    render_work.texture = (cog_gfx_texture){};
}

// Checks the top left pixel of sprite, on a page of 16 pixels a side.
static void check_sprite(cog_gfx_sprite sprite, const uint8_t expected[4]) {
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    check_pixel(gfx_api->atlas_get_texture(info.atlas), info.layer, (int32_t)(info.uv.x * 16),
                (int32_t)(info.uv.y * 16), expected);
}

static cog_gfx_atlas atlas;

static void create_atlas(void) {
    atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                  &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 16});
}

static cog_gfx_sprite insert_pixel(cog_resource res, const uint8_t pixel[4]) {
    return gfx_api->atlas_insert(res, atlas, (cog_bytes){pixel, 4}, (cog_size){1, 1}, nullptr);
}

static void run_offscreen(cog_test_fn body) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {8, 8}}, body, nullptr));
}

// ---- writes into, destroys and reads of what waits

static bool (*make_on_device)(cog_gfx_object *object, char why[cog_gfx_why_size]);
static uint32_t made_count;

static bool make_counted(cog_gfx_object *object, char why[cog_gfx_why_size]) {
    made_count++;
    return make_on_device(object, why);
}

enum { updated, updated_in_render, destroyed, waiting_count };

static struct {
    cog_gfx_texture textures[waiting_count];
    cog_gfx_sprite sprites[waiting_count];
} waiting;

static bool create_waiting_item(void *, uint32_t index) {
    waiting.sprites[index] = insert_pixel(core_api->new_resource_id(), red);
    return create_red_item(waiting.textures, index);
}

static void touching_what_waits(void) {
    create_atlas();
    const cog_gfx_texture *textures = waiting.textures;
    const cog_gfx_sprite *sprites = waiting.sprites;
    cog_gfx_texture image = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(rgba_png),
                                                          &(cog_gfx_image_desc){.linear = true});
    // The image is decoded and the rest made in the one step, after its uploads.
    run_job(create_waiting_item, nullptr, waiting_count);
    const cog_gfx_object *decoded =
        core_api->resource_object(image.id, &cog_gfx_texture_resource, "test", nullptr, nullptr);
    CHECK(!decoded->decoding && !is_ready(image));
    core_api->set_background_budget(0);
    make_on_device = cog_gfx_hooks.make;
    cog_gfx_hooks.make = make_counted;
    cog_gfx_sprite_info hole = gfx_api->sprite_get_info(sprites[destroyed]);

    gfx_api->texture_update(textures[updated], nullptr, COG_BYTES(green));
    gfx_api->texture_update(image, &(cog_gfx_texture_region){.size = {1, 1}}, COG_BYTES(green));
    gfx_api->texture_destroy(textures[destroyed]);
    gfx_api->sprite_update(sprites[updated], COG_BYTES(green));
    gfx_api->sprite_destroy(sprites[destroyed]);
    render_work.written = textures[updated_in_render];
    render_work.texture = textures[updated];
    cog_gfx_sprite own = insert_pixel(core_api->new_resource_id(), blue);
    CHECK(platform_api->test_step());
    CHECK(!render_work.written.id);
    CHECK(render_work.tried);
    CHECK_EQ_UINT(0, render_work.readback.id);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(own));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprites[updated]));
    check_sprite(own, blue);

    core_api->set_background_budget(0.004f);
    CHECK(platform_api->test_step());
    check_pixel(textures[updated], 0, 0, 0, green);
    check_pixel(textures[updated_in_render], 0, 0, 0, green);
    check_sprite(sprites[updated], green);
    check_pixel(image, 0, 0, 0, green);
    // The destroyed sprite's place was never written.
    check_pixel(gfx_api->atlas_get_texture(atlas), hole.layer, (int32_t)(hole.uv.x * 16), (int32_t)(hole.uv.y * 16),
                clear);
    // The image and the textures not destroyed.
    CHECK_EQ_UINT(waiting_count, made_count);
}

BODY(touching_what_waits)

TEST_CHILD(touches_what_waits) {
    run_offscreen(body_touching_what_waits);
}

TEST(a_write_into_what_waits_lands_after_it_and_a_destroyed_one_never_does) {
    struct test_child child;
    SPAWN(touches_what_waits, &child);
    check_child(&child);
}

// ---- a device loss, and the reload after it

static uint32_t load_count;

static void load_red(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    load_count++;
    if (!strcmp(id, "waiting/sprite"))
        insert_pixel(res, red);
    else
        create_pixel(res, red);
}

// Steps until the loader has run count times in all, what it made last still to upload, and stops uploads.
static void step_until_loaded(uint32_t count) {
    while (load_count < count) CHECK(platform_api->test_step());
    core_api->set_background_budget(0);
}

static void let_uploads_go(void) {
    core_api->set_background_budget(0.004f);
}

static void losing_what_waits(void) {
    create_atlas();
    CHECK(platform_api->test_step());
    core_api->loader_register("waiting/*", 0, load_red, nullptr);
    cog_gfx_texture uploaded = gfx_api->texture_get("waiting/uploaded");
    while (!is_ready(uploaded)) CHECK(platform_api->test_step());
    cog_gfx_texture texture = gfx_api->texture_get("waiting/texture");
    cog_gfx_sprite sprite = gfx_api->sprite_get("waiting/sprite");
    step_until_loaded(3);
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    while (!gfx_api->has_device()) CHECK(platform_api->test_step());
    CHECK(!is_ready(texture) && !is_ready(uploaded));
    // Both are asked for again but the texture, which was not on the device; the texture made again waits in its turn.
    let_uploads_go();
    step_until_loaded(5);
    CHECK(platform_api->test_step());
    CHECK(is_ready(texture) && !is_ready(uploaded));
    gfx_api->texture_update(uploaded, nullptr, COG_BYTES(green));
    let_uploads_go();
    while (!is_ready(uploaded) || gfx_api->sprite_get_state(sprite) == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    check_pixel(uploaded, 0, 0, 0, green);
    check_pixel(texture, 0, 0, 0, red);
    check_sprite(sprite, red);
    CHECK_EQ_UINT(5, load_count);
    // Later updates reach it, as before the loss.
    gfx_api->sprite_update(sprite, COG_BYTES(green));
    CHECK(platform_api->test_step());
    check_sprite(sprite, green);
}

BODY(losing_what_waits)

TEST_CHILD(loses_what_waits) {
    run_offscreen(body_losing_what_waits);
}

TEST(what_waits_at_a_device_loss_lands_on_the_new_device_and_a_reload_waiting_takes_the_games_update) {
    struct test_child child;
    SPAWN(loses_what_waits, &child);
    check_child(&child);
}
