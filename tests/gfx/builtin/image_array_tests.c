// Texture arrays and cubes made of image files (api.md, Textures; architecture.md, Graphics, Resources): what is
// refused at the call, in this process; then, each in a child stepping an offscreen cog_test_run, the files' layers
// drawn in their order, each with mips of its own, with the updates held while they decoded; a cube's faces, sampled by
// their directions; images that do not match, or a cube's that are not square, found from their headers before any
// decodes or, of a game's own format, as they decode; and one that does not decode. How they share the memory images
// decode within, and a device loss, are image_memory_tests.c's.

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

TEST(a_cubemap_of_no_files_or_with_an_empty_face_returns_0_and_sets_the_last_error) {
    const cog_resource res = core_api->new_resource_id();
    static const char none[] = "gfx_api->texture_create_cubemap: faces is NULL";
    EXPECT_ERROR(none);
    CHECK_EQ_UINT(0, gfx_api->texture_create_cubemap(res, nullptr, nullptr).id);
    CHECK_EQ_STR(none, core_api->get_last_error());
    static const char empty[] = "gfx_api->texture_create_cubemap: file is empty";
    EXPECT_ERROR(empty);
    CHECK_EQ_UINT(0, gfx_api->texture_create_cubemap(res, (cog_bytes[6]){COG_BYTES(rgba_png)}, nullptr).id);
    CHECK_EQ_STR(empty, core_api->get_last_error());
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

// A cube's faces of 4 x 4 texels, tile by tile from the target's top left, four to a row, each texel by the direction
// WebGPU gives it on its face.
static const char faces_wgsl[] =
    "@group(0) @binding(0) var sky: texture_cube<f32>;\n"
    "@group(0) @binding(1) var texels: sampler;\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
    "    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0);\n"
    "}\n"
    "@fragment fn fs(@builtin(position) at: vec4f) -> @location(0) vec4f {\n"
    "    let tile = vec2u(at.xy) / 4u;\n"
    "    let u = (at.x % 4.0) / 2.0 - 1.0;\n"
    "    let v = (at.y % 4.0) / 2.0 - 1.0;\n"
    "    var ways = array(vec3f(1.0, -v, -u), vec3f(-1.0, -v, u), vec3f(u, 1.0, v), vec3f(u, -1.0, -v),\n"
    "                     vec3f(u, -v, 1.0), vec3f(-u, -v, -1.0));\n"
    "    return textureSampleLevel(sky, texels, ways[min(tile.y * 4u + tile.x, 5u)], 0.0);\n"
    "}\n";

static void drawing_faces(void) {
    const cog_bytes files[6] = {COG_BYTES(rgba_png), COG_BYTES(grey_png), COG_BYTES(rgb_png),
                                COG_BYTES(palette_png), COG_BYTES(checker_png), COG_BYTES(grey_128_png)};
    const cog_gfx_texture cube = gfx_api->texture_create_cubemap(core_api->new_resource_id(), files, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(cube));
    CHECK(step_until_settled(cube));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(cube));
    CHECK_EQ_UINT(6, gfx_api->texture_get_layers(cube));
    shown.sampler = gfx_api->sampler_get("cog:samplers/nearest_clamp");
    CHECK(show_through(gfx_api->shader_create(core_api->new_resource_id(), faces_wgsl, nullptr, 0), cube));
    // Of each face texels that tell its image, and which way up and round it is.
    PROBE(RGBA_PNG_AT(0, 0), RGBA_PNG_AT(3, 1),
          {4, 0, BGRA(0, 0, 0, 255)}, {7, 1, BGRA(64, 64, 64, 255)}, {5, 3, BGRA(255, 255, 255, 255)},
          {8, 0, BGRA(10, 20, 250, 255)}, {11, 0, BGRA(130, 20, 250, 255)}, {8, 3, BGRA(10, 140, 250, 255)},
          {12, 0, BGRA(255, 0, 0, 255)}, {13, 3, BGRA(0, 255, 0, 255)}, {15, 1, BGRA(64, 64, 64, 255)},
          {0, 4, BGRA(0, 0, 0, 255)}, {1, 4, BGRA(255, 255, 255, 255)},
          {4, 4, BGRA(128, 128, 128, 255)}, {7, 7, BGRA(128, 128, 128, 255)});
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(drawing_faces)

TEST_CHILD(draws_faces) {
    test_register_builtins();
    test_get_apis();
    run_shown(body_drawing_faces);
}

TEST(each_file_of_a_cubemap_is_a_face_in_the_order_of_gfxs_cubes) {
    struct test_child child;
    SPAWN(draws_faces, &child);
    check_child(&child);
}

// ---- Failing whole

static const char not_an_image[] = "this is no image";
static ktx2_file bc7_of_1_mip, bc7_of_2_mips, bc1_of_1_mip;

// A format of the test's own, OWN and two digits, the sides of its image.
static cog_decoder_answer read_own(void *, cog_bytes file, cog_decoded_image *image) {
    if (file.size != 5 || memcmp(file.ptr, "OWN", 3)) return COG_DECODER_NOT_MINE;
    const char *sides = (const char *)file.ptr + 3;
    image->size = (cog_size){sides[0] - '0', sides[1] - '0'};
    image->format = COG_GFX_FORMAT_RGBA8;
    image->mip_count = 1;
    image->data_size = (size_t)(image->size.w * image->size.h) * 4;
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
    if (strstr(id, "own")) files[0] = (cog_bytes){"OWN44", 5}, files[1] = files[0], files[2] = (cog_bytes){"OWN22", 5};
    if (strstr(id, "format") || strstr(id, "mips")) {
        files[0] = files[1] = ktx2_bytes(&bc7_of_1_mip);
        files[2] = ktx2_bytes(strstr(id, "format") ? &bc1_of_1_mip : &bc7_of_2_mips);
    }
    gfx_api->texture_create_image_array(res, files, COUNT(files), nullptr);
}

// "cube/<name>": faces that fail as the name says.
static void load_failing_cube(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    const cog_bytes png = COG_BYTES(rgba_png), oblong = COG_BYTES(grey_4x2_png);
    cog_bytes faces[6] = {png, png, png, png, png, png};
    if (strstr(id, "oblong"))
        for (int i = 0; i < 6; i++) faces[i] = oblong;
    if (strstr(id, "size")) faces[5] = ktx2_bytes(&bc7_of_1_mip);
    if (strstr(id, "own")) faces[3] = (cog_bytes){"OWN42", 5};
    gfx_api->texture_create_cubemap(res, faces, nullptr);
}

static void failing_whole(void) {
    // Nothing decodes, and those cog reads the headers of are told apart all the same.
    hold_images(true);
    static const char *const told[] = {"array/size", "array/ktx2", "array/format", "array/mips",
                                       "cube/oblong", "cube/size"};
    for (size_t i = 0; i < COUNT(told); i++) CHECK(step_until_settled(gfx_api->texture_get(told[i])));
    const cog_gfx_texture decoded[] = {gfx_api->texture_get("array/text"), gfx_api->texture_get("array/own"),
                                       gfx_api->texture_get("cube/own")};
    CHECK(platform_api->test_step());
    hold_images(false);
    for (size_t i = 0; i < COUNT(decoded); i++) {
        CHECK(step_until_settled(decoded[i]));
        CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(decoded[i]));
        CHECK_EQ_UINT(0, gfx_api->texture_get_layers(decoded[i]));
    }
    // Each fails once, however many of its images do.
    CHECK_EQ_INT(9, heard.count);
    CHECK_EQ_INT(1, heard_times("\"array/size\": texture: its image 2 is 4x2, not 4x4 as image 0"));
    CHECK_EQ_INT(1, heard_times("\"array/ktx2\": texture: its image 1 is 8x8, not 4x4 as image 0"));
    CHECK_EQ_INT(1, heard_times("\"array/format\": texture: its image 2 is BC1, not BC7 as image 0"));
    CHECK_EQ_INT(1, heard_times("\"array/mips\": texture: its image 2 is of 2 mips, not of 1 mips as image 0"));
    CHECK_EQ_INT(1, heard_times("\"array/text\": texture: its image 1: no registered decoder takes the file"));
    CHECK_EQ_INT(1, heard_times("\"cube/oblong\": texture: its image 0 is 4x2, not square as a cube's faces are"));
    CHECK_EQ_INT(1, heard_times("\"cube/size\": texture: its image 5 is 8x8, not 4x4 as image 0"));
    CHECK_EQ_INT(1, heard_times("\"cube/own\": texture: its image 3 is 4x2, not square as a cube's faces are"));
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
    core_api->loader_register("cube/*", 0, load_failing_cube, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {8, 8}}, body_failing_whole, nullptr));
}

TEST(images_that_do_not_match_fail_their_array_before_any_decodes_and_one_that_does_not_decode_too_named_by_number) {
    struct test_child child;
    SPAWN(fails_whole, &child);
    check_child(&child);
}
