// Images through the decoders a game registers (architecture.md, Decoders and Graphics, Resources; api.md, decoder): a
// decoder of the test's own, still working for some calls, whose images draw as textures, sprites, transformed sprites
// and a prebaked atlas's, on builtin and headless gfx, after a device loss too, and are let go of; one whose images gfx
// cannot take; none registered, as after cog_plugin_register_builtins alone, each image failing with the call to add;
// and on the web, an image going from the browser to the GPU, its pixels read back for a transform alone. Each in a
// child that registers its own.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/images.h"
#include "gfx/builtin/probe.h"
#include "gfx/builtin/shown.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#define COUNT(array) (sizeof(array) / sizeof *(array))

// ---- A decoder of the test's own

// Two by two pixels, red, green, blue and white, from the top left, after the letter the decoder knows its files by.
static const uint8_t raw_file[] = {'R', 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};

// The files whose images gfx cannot take, by their letters.
static const char float_file[] = "F", srgb_file[] = "G", sizeless_file[] = "Z", short_file[] = "S", empty_file[] = "E",
                  parted_file[] = "P", mipless_file[] = "M", overlong_file[] = "O", blockless_file[] = "B",
                  endless_file[] = "L";

// What the decoder makes of each file, by its letter.
static const struct {
    char letter;
    cog_gfx_format format;
    cog_size size;
    uint32_t mips;
    size_t bytes;
} raw_images[] = {
    {'R', COG_GFX_FORMAT_RGBA8, {2, 2}, 1, 16},    {'F', COG_GFX_FORMAT_R32F, {2, 2}, 1, 16},
    {'Z', COG_GFX_FORMAT_RGBA8, {0, 2}, 1, 16},    {'S', COG_GFX_FORMAT_RGBA8, {2, 2}, 1, 15},
    {'E', COG_GFX_FORMAT_RGBA8, {2, 2}, 1, 16},    {'G', COG_GFX_FORMAT_BC7_SRGB, {4, 4}, 1, 16},
    {'P', COG_GFX_FORMAT_BC7, {4, 2}, 1, 16},      {'M', COG_GFX_FORMAT_BC7, {4, 4}, 0, 16},
    {'O', COG_GFX_FORMAT_BC7, {8, 4}, 5, 96},      {'B', COG_GFX_FORMAT_BC7, {8, 4}, 2, 32},
    {'L', COG_GFX_FORMAT_ASTC_6X6, {2147483646, 6}, 1, 16},
};

// The reads begun and let go of, from any thread.
static int begun, released;

static cog_decoder_answer read_raw(void *, cog_bytes file, cog_decoded_image *image) {
    const uint8_t *bytes = file.ptr;
    size_t kind = 0;
    while (kind < COUNT(raw_images) && raw_images[kind].letter != bytes[0]) kind++;
    if (kind == COUNT(raw_images)) return COG_DECODER_NOT_MINE;
    if (!image->state) {
        __atomic_add_fetch(&begun, 1, __ATOMIC_ACQ_REL);
        image->state = core_api->alloc(sizeof(int));
        *(int *)image->state = 0;
    }
    // Still working when asked the first three times.
    if (++*(int *)image->state <= 3) return COG_DECODER_WORKING;
    image->size = raw_images[kind].size;
    image->format = raw_images[kind].format;
    image->mip_count = raw_images[kind].mips;
    image->data_size = raw_images[kind].bytes;
    // E's has no pixels.
    if (bytes[0] == 'E') return COG_DECODER_DONE;
    image->data = core_api->alloc(image->data_size);
    if (bytes[0] == 'R') memcpy(image->data, bytes + 1, 16);
    return COG_DECODER_DONE;
}

static void release_raw(void *, cog_decoded_image *image) {
    __atomic_add_fetch(&released, 1, __ATOMIC_ACQ_REL);
    core_api->free(image->state);
}

static void register_raw(void) {
    cog_decoder_register_image(&(cog_image_decoder){.name = "RAW", .read = read_raw, .release = release_raw});
}

static cog_resource_state settle_sprite(cog_gfx_sprite sprite) {
    while (gfx_api->sprite_get_state(sprite) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) break;
    return gfx_api->sprite_get_state(sprite);
}

// ---- Textures and sprites from it

// Gives the image it is given back, its red and blue changed about.
static void *swap_red_and_blue(void *, const uint8_t *rgba, cog_size size, cog_size *out_size) {
    size_t bytes = (size_t)size.w * (size_t)size.h * 4;
    uint8_t *made = memcpy(core_api->alloc(bytes), rgba, bytes);
    for (size_t i = 0; i < bytes; i += 4) made[i] = rgba[i + 2], made[i + 2] = rgba[i];
    *out_size = size;
    return made;
}

static struct {
    cog_gfx_texture texture;
    cog_gfx_atlas atlas, prebaked;
    cog_gfx_sprite sprite, transformed, region;
} made;

// Makes one of each, and checks that it is ready at the image's size, with what was read let go of.
static void make_from_raw(void) {
    const cog_bytes file = COG_BYTES(raw_file);
    made.texture = gfx_api->texture_create_image(core_api->new_resource_id(), file, nullptr);
    made.atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                       &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 16});
    made.sprite = gfx_api->atlas_insert_image(core_api->new_resource_id(), made.atlas, file, nullptr);
    made.transformed = gfx_api->atlas_insert_image_transformed(core_api->new_resource_id(), made.atlas, file,
                                                               swap_red_and_blue, nullptr, nullptr);
    made.prebaked = gfx_api->atlas_create_image(core_api->new_resource_id(), file, nullptr);
    made.region = gfx_api->atlas_add_region(core_api->new_resource_id(), made.prebaked, (cog_rect){1, 0, 1, 2}, nullptr);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(made.texture));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(made.sprite));
    CHECK(step_until_settled(made.texture));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(made.texture));
    const cog_size size = gfx_api->texture_get_size(made.texture);
    CHECK(size.w == 2 && size.h == 2);
    const cog_gfx_sprite sprites[] = {made.sprite, made.transformed, made.region};
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_INT(COG_RESOURCE_READY, settle_sprite(sprites[i]));
        const cog_size placed = gfx_api->sprite_get_info(sprites[i]).size;
        CHECK(placed.w == (i < 2 ? 2 : 1) && placed.h == 2);
    }
    CHECK_EQ_INT(4, __atomic_load_n(&begun, __ATOMIC_ACQUIRE));
    CHECK_EQ_INT(4, __atomic_load_n(&released, __ATOMIC_ACQUIRE));
    CHECK_EQ_STR("", core_api->get_last_error());
}

// Gives up a texture and a sprite whose decoder is still working, and checks that it lets go of them.
static void give_up_raw(void) {
    cog_gfx_texture texture = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(raw_file), nullptr);
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert_image(core_api->new_resource_id(), made.atlas, COG_BYTES(raw_file), nullptr);
    while (__atomic_load_n(&begun, __ATOMIC_ACQUIRE) < 6) CHECK(platform_api->test_step());
    gfx_api->texture_destroy(texture);
    gfx_api->sprite_destroy(sprite);
    while (__atomic_load_n(&released, __ATOMIC_ACQUIRE) < 6) CHECK(platform_api->test_step());
}

static int body_making(void *) {
    make_from_raw();
    give_up_raw();
    return 0;
}

// The sprite's top left pixel on its page.
static int place_of(cog_gfx_sprite sprite, bool down) {
    const cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    return (int)((down ? info.uv.y : info.uv.x) * 16);
}

static void drawing(void) {
    make_from_raw();
    CHECK(show(made.texture, 0, 0, false));
    PROBE({0, 0, BGRA(255, 0, 0, 255)}, {1, 0, BGRA(0, 255, 0, 255)}, {0, 1, BGRA(0, 0, 255, 255)},
          {1, 1, BGRA(255, 255, 255, 255)});
    CHECK(show(gfx_api->atlas_get_texture(made.atlas), 0, 0, true));
    int x = place_of(made.sprite, false), y = place_of(made.sprite, true);
    PROBE({x, y, BGRA(255, 0, 0, 255)}, {x + 1, y, BGRA(0, 255, 0, 255)}, {x, y + 1, BGRA(0, 0, 255, 255)});
    x = place_of(made.transformed, false), y = place_of(made.transformed, true);
    PROBE({x, y, BGRA(0, 0, 255, 255)}, {x + 1, y, BGRA(0, 255, 0, 255)}, {x, y + 1, BGRA(255, 0, 0, 255)});
    CHECK(show(gfx_api->atlas_get_texture(made.prebaked), 0, 0, true));
    PROBE({0, 0, BGRA(255, 0, 0, 255)}, {1, 0, BGRA(0, 255, 0, 255)}, {0, 1, BGRA(0, 0, 255, 255)});
}

static int body_drawing(void *) {
    drawing();
    return 0;
}

TEST_CHILD(draws_from_own_decoder) {
    cog_plugin_register_builtins();
    register_raw();
    test_get_apis();
    run_shown(body_drawing);
}

TEST(a_games_own_decoder_gives_textures_sprites_transformed_ones_and_prebaked_ones_that_draw_as_its_pixels) {
    struct test_child child;
    SPAWN(draws_from_own_decoder, &child);
    check_child(&child);
}

// The modules these tests need, with headless gfx and no decoder.
static void register_headless_alone(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
}

static void run_undrawn(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {16, 16}}, body, nullptr));
}

TEST_CHILD(makes_from_own_decoder) {
    cog_plugin_register_builtins();
    register_raw();
    test_get_apis();
    run_undrawn(body_making);
}

TEST_CHILD(makes_from_own_decoder_headless) {
    register_headless_alone();
    register_raw();
    test_get_apis();
    run_undrawn(body_making);
}

TEST(what_a_games_decoder_read_is_let_go_of_once_uploaded_or_given_up_on_builtin_and_headless_gfx) {
    struct test_child child;
    SPAWN(makes_from_own_decoder, &child);
    check_child(&child);
    SPAWN(makes_from_own_decoder_headless, &child);
    check_child(&child);
}

static void losing_atlas(void) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                                &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 16});
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(raw_file), nullptr);
    while (!__atomic_load_n(&begun, __ATOMIC_ACQUIRE)) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprite));
    gfx_api->atlas_destroy(atlas);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_sprite(sprite));
    CHECK_EQ_INT(1, __atomic_load_n(&begun, __ATOMIC_ACQUIRE));
    CHECK_EQ_INT(1, __atomic_load_n(&released, __ATOMIC_ACQUIRE));
}

static int body_losing_atlas(void *) {
    losing_atlas();
    return 0;
}

TEST_CHILD(loses_atlas_while_decoding) {
    cog_plugin_register_builtins();
    register_raw();
    test_get_apis();
    run_undrawn(body_losing_atlas);
}

TEST(a_sprite_that_fails_while_its_decoder_works_lets_go_of_what_it_read_though_its_handle_lives) {
    struct test_child child;
    SPAWN(loses_atlas_while_decoding, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "it failed, was destroyed, or its id was unloaded"));
}

static void load_raw_sprite(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->atlas_insert_image(res, made.atlas, COG_BYTES(raw_file), nullptr);
}

// Checks that sprite's pixels are the file's on its page.
static void check_raw_drawn(cog_gfx_sprite sprite) {
    CHECK(show(gfx_api->atlas_get_texture(made.atlas), 0, 0, true));
    const int x = place_of(sprite, false), y = place_of(sprite, true);
    PROBE({x, y, BGRA(255, 0, 0, 255)}, {x + 1, y, BGRA(0, 255, 0, 255)}, {x, y + 1, BGRA(0, 0, 255, 255)});
}

static void refilling_from_raw(void) {
    made.atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                       &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 16});
    cog_gfx_sprite sprite = gfx_api->sprite_get("raw");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_sprite(sprite));
    check_raw_drawn(sprite);
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    while (!cog_gfx_has_device()) CHECK(platform_api->test_step());
    // Asked again, the decoder is still working for some steps.
    while (__atomic_load_n(&begun, __ATOMIC_ACQUIRE) < 2) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprite));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_sprite(sprite));
    CHECK_EQ_INT(2, __atomic_load_n(&begun, __ATOMIC_ACQUIRE));
    CHECK_EQ_INT(2, __atomic_load_n(&released, __ATOMIC_ACQUIRE));
    check_raw_drawn(sprite);
}

static int body_refilling_from_raw(void *) {
    refilling_from_raw();
    return 0;
}

TEST_CHILD(refills_from_own_decoder) {
    cog_plugin_register_builtins();
    register_raw();
    core_api->loader_register("raw", 0, load_raw_sprite, nullptr);
    test_get_apis();
    run_shown(body_refilling_from_raw);
}

TEST(a_sprite_from_a_games_decoder_is_decoded_again_after_a_device_loss_and_draws_as_before) {
    struct test_child child;
    SPAWN(refills_from_own_decoder, &child);
    check_child(&child);
}

// ---- Images that fail, each loaded under an id as a texture, a sprite and a prebaked atlas

static const struct failing {
    const char *name;
    cog_bytes file;
    const char *why;
} unusable[] = {
    {"float", {float_file, 1}, "it decodes to R32F, and gfx takes images in RGBA8 or a compressed format, not an sRGB form"},
    {"srgb", {srgb_file, 1}, "it decodes to BC7_SRGB, and gfx takes images in RGBA8 or a compressed format, not an sRGB form"},
    {"parted", {parted_file, 1}, "it decodes to the size {4, 2}, not whole 4x4 blocks of BC7"},
    {"mipless", {mipless_file, 1}, "it decodes to 0 mips, not 1 to the 3 of a full chain of its {4, 4} image"},
    {"overlong", {overlong_file, 1}, "it decodes to 5 mips, not 1 to the 4 of a full chain of its {8, 4} image"},
    {"blockless", {blockless_file, 1}, "it decodes to 32 bytes, not the 48 of {8, 4} in BC7, mips: 2"},
    {"endless", {endless_file, 1}, "it decodes to 16 bytes, not the 5726623056 of {2147483646, 6} in ASTC_6X6, mips: 1"},
    {"sizeless", {sizeless_file, 1}, "it decodes to the size {0, 2}, a side 0 or less"},
    {"short", {short_file, 1}, "it decodes to 15 bytes, not the 16 of {2, 2} in RGBA8, mips: 1"},
    {"empty", {empty_file, 1}, "it decodes to 0 bytes, not the 16 of {2, 2} in RGBA8, mips: 1"},
}, unregistered[] = {
    {"png", COG_BYTES(rgba_png), "no registered decoder takes a PNG: call cog_decoder_register_png"},
    {"jpeg", COG_BYTES(quadrants_jpg), "no registered decoder takes a JPEG: call cog_decoder_register_jpeg"},
    {"text", {"text", 4}, "no registered decoder takes the file"},
};

static const struct failing *failing;
static size_t failing_count;

static const char *const kinds[] = {"texture", "sprite", "atlas"};

static void load_failing_image(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    const char *name = strchr(id, '/') + 1;
    for (size_t i = 0; i < failing_count; i++) {
        if (strcmp(name, failing[i].name)) continue;
        if (id[0] == 't') gfx_api->texture_create_image(res, failing[i].file, nullptr);
        if (id[0] == 's') gfx_api->atlas_insert_image(res, made.atlas, failing[i].file, nullptr);
        if (id[0] == 'a') gfx_api->atlas_create_image(res, failing[i].file, nullptr);
    }
}

static void failing_to_load(void) {
    made.atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                       &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 16});
    for (size_t i = 0; i < failing_count; i++)
        for (int kind = 0; kind < 3; kind++) {
            char id[32];
            snprintf(id, sizeof id, "%s/%s", kinds[kind], failing[i].name);
            const uint64_t handle = kind == 0   ? gfx_api->texture_get(id).id
                                    : kind == 1 ? gfx_api->sprite_get(id).id
                                                : gfx_api->atlas_get(id).id;
            CHECK(handle != 0);
            while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
            CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(id));
        }
    CHECK_EQ_INT(begun, released);
    // Found later: no call failed.
    CHECK_EQ_STR("", core_api->get_last_error());
}

static int body_failing_to_load(void *) {
    failing_to_load();
    return 0;
}

static void run_failing(const struct failing *files, size_t count) {
    failing = files;
    failing_count = count;
    for (int kind = 0; kind < 3; kind++) {
        char pattern[16];
        snprintf(pattern, sizeof pattern, "%s/*", kinds[kind]);
        core_api->loader_register(pattern, 0, load_failing_image, nullptr);
    }
    test_get_apis();
    run_undrawn(body_failing_to_load);
}

// Checks that child logged each of files once for each kind, with its id and why, and nothing else.
static void check_failed(const struct test_child *child, const struct failing *files, size_t count) {
    CHECK_EQ_INT(0, child->exit_code);
    size_t lines = 0;
    for (const char *at = child->output; (at = strstr(at, "ERROR: ")); at++) lines++;
    CHECK_EQ_UINT(count * 3, lines);
    for (size_t i = 0; i < count; i++)
        for (int kind = 0; kind < 3; kind++) {
            char start[64], end[128];
            snprintf(start, sizeof start, "ERROR: \"%s/%s\": %s: ", kinds[kind], files[i].name, kinds[kind]);
            snprintf(end, sizeof end, "%s\n", files[i].why);
            const char *line = strstr(child->output, start);
            CHECK(line);
            const char *why = strstr(line, end);
            CHECK(why && why < strchr(line, '\n'));
        }
}

TEST_CHILD(loads_unusable_images) {
    cog_plugin_register_builtins();
    register_raw();
    run_failing(unusable, COUNT(unusable));
}

TEST_CHILD(loads_unusable_images_headless) {
    register_headless_alone();
    register_raw();
    run_failing(unusable, COUNT(unusable));
}

TEST(an_image_a_games_decoder_gives_in_another_format_or_of_other_mips_size_or_bytes_than_it_says_fails_with_why) {
    struct test_child child;
    SPAWN(loads_unusable_images, &child);
    check_failed(&child, unusable, COUNT(unusable));
    SPAWN(loads_unusable_images_headless, &child);
    check_failed(&child, unusable, COUNT(unusable));
}

// cog_plugin_register_builtins alone, which adds no decoder.
TEST_CHILD(loads_with_no_decoder) {
    cog_plugin_register_builtins();
    run_failing(unregistered, COUNT(unregistered));
}

TEST_CHILD(loads_with_no_decoder_headless) {
    register_headless_alone();
    run_failing(unregistered, COUNT(unregistered));
}

TEST(with_no_decoder_registered_an_image_fails_logged_with_its_id_and_the_call_to_add) {
    struct test_child child;
    SPAWN(loads_with_no_decoder, &child);
    check_failed(&child, unregistered, COUNT(unregistered));
    SPAWN(loads_with_no_decoder_headless, &child);
    check_failed(&child, unregistered, COUNT(unregistered));
}

#if defined(__wasm__)
// ---- On the web, the browser's image to the GPU

static void keeping_pixels_from_memory(void) {
    test_web_run_script("window.readBacks = 0; window.closedBitmaps = 0;"
                        "const context = OffscreenCanvasRenderingContext2D.prototype, read = context.getImageData;"
                        "context.getImageData = function (...given) { readBacks++; return read.apply(this, given); };"
                        "const close = ImageBitmap.prototype.close;"
                        "ImageBitmap.prototype.close = function () { closedBitmaps++; close.call(this); };");
    const cog_bytes file = COG_BYTES(rgba_png);
    cog_gfx_texture texture = gfx_api->texture_create_image(core_api->new_resource_id(), file, nullptr);
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 64});
    cog_gfx_sprite sprite = gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, file, nullptr);
    cog_gfx_atlas prebaked = gfx_api->atlas_create_image(core_api->new_resource_id(), file, nullptr);
    cog_gfx_sprite region =
        gfx_api->atlas_add_region(core_api->new_resource_id(), prebaked, (cog_rect){0, 0, 4, 4}, nullptr);
    CHECK(step_until_settled(texture));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(texture));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_sprite(sprite));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_sprite(region));
    CHECK_EQ_INT(0, test_web_run_script("return readBacks;"));
    // Each let go of once it is on the GPU.
    CHECK_EQ_INT(3, test_web_run_script("return closedBitmaps;"));
    cog_gfx_sprite transformed = gfx_api->atlas_insert_image_transformed(core_api->new_resource_id(), atlas, file,
                                                                         swap_red_and_blue, nullptr, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_sprite(transformed));
    CHECK_EQ_INT(1, test_web_run_script("return readBacks;"));
    CHECK_EQ_INT(4, test_web_run_script("return closedBitmaps;"));
}

static int body_keeping_pixels_from_memory(void *) {
    keeping_pixels_from_memory();
    return 0;
}

TEST_CHILD(keeps_pixels_from_memory) {
    test_register_builtins();
    test_get_apis();
    run_undrawn(body_keeping_pixels_from_memory);
}

TEST(on_the_web_an_image_goes_from_the_browser_to_the_gpu_its_pixels_read_back_for_a_transform_alone) {
    struct test_child child;
    SPAWN(keeps_pixels_from_memory, &child);
    check_child(&child);
}
#endif
