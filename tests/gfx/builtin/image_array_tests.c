// Texture arrays made of image files (api.md, Textures; architecture.md, Graphics, Resources): what is refused at the
// call, in this process; then, each in a child stepping an offscreen cog_test_run, the files' layers drawn in their
// order, each with mips of its own, with the updates held while they decoded; images that do not match, found from their
// headers before any decodes or, of a game's own format, as they decode; and one that does not decode. How they share
// the memory images decode within, and a device loss, are image_memory_tests.c's.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/builtin/image_loads.h"
#include "gfx/builtin/shown.h"
#include "gfx/images.h"
#include "gfx/ktx2.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// The length of an array.
#define COUNT(array) (sizeof array / sizeof *array)

// ---- At the call

TEST(an_image_array_of_no_files_too_many_or_an_empty_one_returns_0_and_sets_the_last_error) {
    static const char *const errors[] = {
        "gfx_api->texture_create_image_array: files is NULL, or file_count, 2, is not 1 to 256",
        "gfx_api->texture_create_image_array: files is NULL, or file_count, 0, is not 1 to 256",
        "gfx_api->texture_create_image_array: files is NULL, or file_count, 257, is not 1 to 256",
        "gfx_api->texture_create_image_array: file is empty",
    };
    const cog_bytes files[] = {COG_BYTES(rgba_png), {rgba_png, 0}};
    const cog_resource res = core_api->new_resource_id();
    static const uint32_t counts[] = {2, 0, 257, 2};
    for (size_t i = 0; i < COUNT(errors); i++) {
        EXPECT_ERROR(errors[i]);
        CHECK_EQ_UINT(0, gfx_api->texture_create_image_array(res, i ? files : nullptr, counts[i], nullptr).id);
        CHECK_EQ_STR(errors[i], core_api->get_last_error());
    }
}

TEST(a_texture_tells_its_layers_a_cubes_faces_and_a_3d_ones_depth_and_an_image_array_none_while_it_decodes) {
    CHECK_EQ_UINT(0, gfx_api->texture_get_layers((cog_gfx_texture){}));
    static const cog_gfx_texture_desc descs[] = {
        {.format = COG_GFX_FORMAT_R8, .size = {4, 4}},
        {.type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_R8, .size = {4, 4}, .layers = 3},
        {.type = COG_GFX_TEXTURE_CUBE, .format = COG_GFX_FORMAT_R8, .size = {4, 4}},
        {.type = COG_GFX_TEXTURE_3D, .format = COG_GFX_FORMAT_R8, .size = {4, 4}, .layers = 8},
    };
    static const uint32_t layers[] = {1, 3, 6, 8};
    for (size_t i = 0; i < COUNT(descs); i++) {
        const cog_gfx_texture texture = gfx_api->texture_create(core_api->new_resource_id(), &descs[i]);
        CHECK_EQ_UINT(layers[i], gfx_api->texture_get_layers(texture));
        gfx_api->texture_destroy(texture);
    }
    const cog_bytes files[] = {COG_BYTES(rgba_png), COG_BYTES(grey_png)};
    const cog_gfx_texture array =
        gfx_api->texture_create_image_array(core_api->new_resource_id(), files, COUNT(files), nullptr);
    CHECK(array.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(array));
    CHECK_EQ_UINT(0, gfx_api->texture_get_layers(array));
    CHECK_EQ_INT(0, gfx_api->texture_get_size(array).w);
    gfx_api->texture_destroy(array);
}

// ---- Drawn

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// An array of count files, once every layer is in: 0 where it never is.
static cog_gfx_texture make_ready_array(const cog_bytes *files, uint32_t count, const cog_gfx_image_desc *desc) {
    const cog_gfx_texture array = gfx_api->texture_create_image_array(core_api->new_resource_id(), files, count, desc);
    const bool is_ready = step_until_settled(array) && gfx_api->texture_get_state(array) == COG_RESOURCE_READY;
    return is_ready && gfx_api->texture_get_layers(array) == count ? array : (cog_gfx_texture){};
}

static void drawing_layers(void) {
    hold_images(true);
    // Each copied at the call, so the caller's own may go.
    uint8_t checker[sizeof checker_png];
    memcpy(checker, checker_png, sizeof checker);
    const cog_bytes files[] = {COG_BYTES(rgba_png), COG_BYTES(checker), COG_BYTES(grey_128_png)};
    const cog_gfx_texture array =
        gfx_api->texture_create_image_array(core_api->new_resource_id(), files, COUNT(files), nullptr);
    memset(checker, 0, sizeof checker);
    static const uint8_t red[] = {255, 0, 0, 255};
    gfx_api->texture_update(array, &(cog_gfx_texture_region){.mip = 2, .layer = 2}, COG_BYTES(red));
    CHECK(platform_api->test_step());
    hold_images(false);
    CHECK(step_until_settled(array));
    CHECK_EQ_UINT(3, gfx_api->texture_get_layers(array));
    CHECK_EQ_INT(4, gfx_api->texture_get_size(array).w);
    CHECK(show(array, 0, 0, true));
    PROBE(RGBA_PNG_AT(0, 0), RGBA_PNG_AT(3, 3));
    CHECK(show(array, 1, 1, true));
    PROBE({0, 0, BGRA(188, 188, 188, 255), 1}, {1, 1, BGRA(188, 188, 188, 255), 1});
    CHECK(show(array, 1, 2, true));
    PROBE({0, 0, BGRA(128, 128, 128, 255)});
    CHECK(show(array, 2, 2, true));
    PROBE({0, 0, BGRA(255, 0, 0, 255)});
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(drawing_layers)

TEST_CHILD(draws_layers) {
    test_register_builtins();
    test_get_apis();
    run_shown(body_drawing_layers);
}

TEST(each_file_of_an_image_array_is_a_layer_in_its_order_with_mips_of_its_own_under_the_updates_held_meanwhile) {
    struct test_child child;
    SPAWN(draws_layers, &child);
    check_child(&child);
}

static void mixing_formats(void) {
    const cog_bytes files[] = {COG_BYTES(quadrants_jpg), COG_BYTES(every_alpha_png), COG_BYTES(every_alpha_webp)};
    const cog_gfx_image_desc no_mips = {.no_mips = true};
    const cog_gfx_texture mixed = make_ready_array(files, COUNT(files), &no_mips);
    cog_size mip;
    CHECK(gfx_api->texture_ready(mixed, 1, "test", &mip, nullptr));
    CHECK(show(mixed, 0, 0, true));
    PROBE(QUADRANTS);
    for (uint32_t layer = 1; layer < COUNT(files); layer++) {
        CHECK(show(mixed, 0, layer, true));
        PROBE({0, 15, BGRA(200, 100, 50, 240)}, {15, 15, BGRA(200, 100, 50, 255)});
    }
    // One file is an array too, which a texture_2d_array binds.
    const cog_bytes grey = COG_BYTES(grey_128_png);
    const cog_gfx_texture one = make_ready_array(&grey, 1, &(cog_gfx_image_desc){.linear = true});
    CHECK(show(one, 0, 0, true));
    PROBE({0, 0, BGRA(188, 188, 188, 255), 1});
    if (gfx_api->is_format_supported(COG_GFX_FORMAT_BC7)) {
        const cog_bytes blocks[] = {COG_BYTES(quadrants_bc7_ktx2), COG_BYTES(quadrants_bc7_ktx2)};
        const cog_gfx_texture compressed = make_ready_array(blocks, COUNT(blocks), nullptr);
        CHECK_EQ_INT(COG_GFX_FORMAT_BC7_SRGB, gfx_api->texture_get_format(compressed));
        CHECK(show(compressed, 0, 1, true));
        PROBE({1, 1, BGRA(230, 40, 30, 255), 8}, {14, 1, BGRA(40, 200, 60, 255), 8}, {1, 14, BGRA(30, 60, 220, 255), 8});
    }
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(mixing_formats)

TEST_CHILD(mixes_formats) {
    test_register_builtins();
    test_get_apis();
    run_shown(body_mixing_formats);
}

TEST(a_png_a_jpeg_and_a_webp_share_an_image_array_one_file_makes_one_and_ktx2s_give_theirs_their_blocks) {
    struct test_child child;
    SPAWN(mixes_formats, &child);
    check_child(&child);
}

// ---- Failing whole

static const char not_an_image[] = "this is no image";
static ktx2_file bc7_of_1_mip, bc7_of_2_mips, bc1_of_1_mip;

// A format of the test's own, OWN and a digit, the side of its image.
static cog_decoder_answer read_own(void *, cog_bytes file, cog_decoded_image *image) {
    if (file.size != 4 || memcmp(file.ptr, "OWN", 3)) return COG_DECODER_NOT_MINE;
    const int32_t side = ((const char *)file.ptr)[3] - '0';
    image->size = (cog_size){side, side};
    image->format = COG_GFX_FORMAT_RGBA8;
    image->mip_count = 1;
    image->data_size = (size_t)(side * side) * 4;
    image->data = core_api->alloc_zero(image->data_size);
    return COG_DECODER_DONE;
}

// "array/<name>": files that fail as the name says.
static void load_failing(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    const cog_bytes png = COG_BYTES(rgba_png);
    cog_bytes files[] = {png, png, png};
    if (strstr(id, "size")) files[2] = (cog_bytes)COG_BYTES(grey_4x2_png);
    if (strstr(id, "ktx2")) files[1] = ktx2_bytes(&bc7_of_1_mip);
    if (strstr(id, "text")) files[1] = (cog_bytes)COG_BYTES(not_an_image);
    if (strstr(id, "own")) files[0] = (cog_bytes){"OWN4", 4}, files[1] = files[0], files[2] = (cog_bytes){"OWN2", 4};
    if (strstr(id, "format") || strstr(id, "mips")) {
        files[0] = files[1] = ktx2_bytes(&bc7_of_1_mip);
        files[2] = ktx2_bytes(strstr(id, "format") ? &bc1_of_1_mip : &bc7_of_2_mips);
    }
    gfx_api->texture_create_image_array(res, files, COUNT(files), nullptr);
}

static void failing_whole(void) {
    // Nothing decodes, and those cog reads the headers of are told apart all the same.
    hold_images(true);
    static const char *const told[] = {"array/size", "array/ktx2", "array/format", "array/mips"};
    for (size_t i = 0; i < COUNT(told); i++) CHECK(step_until_settled(gfx_api->texture_get(told[i])));
    const cog_gfx_texture decoded[] = {gfx_api->texture_get("array/text"), gfx_api->texture_get("array/own")};
    CHECK(platform_api->test_step());
    hold_images(false);
    for (size_t i = 0; i < COUNT(decoded); i++) {
        CHECK(step_until_settled(decoded[i]));
        CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(decoded[i]));
        CHECK_EQ_UINT(0, gfx_api->texture_get_layers(decoded[i]));
    }
    // Each fails once, however many of its images do.
    CHECK_EQ_INT(6, heard.count);
    CHECK_EQ_INT(1, heard_times("\"array/size\": texture: its image 2 is 4x2, not 4x4 as image 0"));
    CHECK_EQ_INT(1, heard_times("\"array/ktx2\": texture: its image 1 is 8x8, not 4x4 as image 0"));
    CHECK_EQ_INT(1, heard_times("\"array/format\": texture: its image 2 is BC1, not BC7 as image 0"));
    CHECK_EQ_INT(1, heard_times("\"array/mips\": texture: its image 2 is of 2 mips, not of 1 mips as image 0"));
    CHECK_EQ_INT(1, heard_times("\"array/text\": texture: its image 1: no registered decoder takes the file"));
    // Whichever decodes first is what the others are held to.
    CHECK_EQ_INT(1, heard_times("\"array/own\": texture: its image "));
    CHECK_EQ_INT(1, heard_times("2x2") + heard_times("4x4 as image 2"));
}

BODY(failing_whole)

TEST_CHILD(fails_whole) {
    bc7_of_1_mip = make_ktx2(&compressed_formats[4], 1);
    bc7_of_2_mips = make_ktx2(&compressed_formats[4], 2);
    bc1_of_1_mip = make_ktx2(&compressed_formats[0], 1);
    test_register_builtins();
    cog_decoder_register_image(&(cog_image_decoder){.name = "own", .read = read_own});
    test_get_apis();
    core_api->on_log(hear, nullptr);
    core_api->loader_register("array/*", 0, load_failing, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {8, 8}}, body_failing_whole, nullptr));
}

TEST(images_that_do_not_match_fail_their_array_before_any_decodes_and_one_that_does_not_decode_too_named_by_number) {
    struct test_child child;
    SPAWN(fails_whole, &child);
    check_child(&child);
}
