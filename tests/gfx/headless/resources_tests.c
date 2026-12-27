// Headless gfx's resources, with no GPU (architecture.md, Headless gfx): each in a child composing headless gfx over
// the other builtins, buffers, textures and samplers READY at the next frame, their data freed; loads under cog_run
// with no window, a texture following the screen reading {0, 0} there; files loaded as
// their traits say; every format supported and the device unnamed; what only a GPU refuses ready; atlases' textures let go of where no frame renders; a prebaked atlas through a device
// loss; a mesh's bounds; and what is made of files, images, sprites, fonts, texts, shaders and pipelines, the broken ones
// too, described the same, errors included, as builtin gfx describes them in a child of its own.

#include "allocations.h"
#include "cog.h"
#include "gfx/builtin/base/base.h"
#include "gfx/compose.h"
#include "gfx/images.h"
#include "gfx/ktx2.h"
#include "gfx/resources.h"
#include "gfx/served.h"
#include "run.h"
#include "scene/entities.h"
#include "test.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const unsigned char lato[] = {
#embed "../../../vendor/test_fonts/Lato-Subset.ttf"
};

// The length of an array.
#define COUNT(array) (sizeof array / sizeof *array)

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

static void run_offscreen(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {320, 200}}, body, nullptr));
}

static cog_resource_state get_gfx_state(uint64_t handle, cog_gfx_resource resource) {
    return state_of(handle, gfx_api->resource_type(resource));
}

// Steps until handle leaves PENDING, and gives the state it then has.
static cog_resource_state settle(uint64_t handle, cog_gfx_resource resource) {
    while (get_gfx_state(handle, resource) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) break;
    return get_gfx_state(handle, resource);
}

static const uint8_t pixels[64 * 64 * 4] = {255};

static cog_gfx_texture create_texture(cog_gfx_texture_desc desc) {
    return gfx_api->texture_create(core_api->new_resource_id(), &desc);
}

// ---- Ready at the next frame

static void making(void) {
    CHECK(gfx_api->has_device());
    cog_gfx_buffer buffer =
        gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_ALL, (cog_bytes){pixels, 64});
    cog_gfx_texture texture = create_texture(
        (cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}, .data = {pixels, 64}});
    cog_gfx_texture cube = create_texture((cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_CUBE,
                                                                 .format = COG_GFX_FORMAT_ASTC_6X6,
                                                                 .size = {12, 12},
                                                                 .mips = COG_GFX_ALL_MIPS});
    cog_gfx_texture target = create_texture(
        (cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA16F, .screen_scale = 0.5f, .render_target = true});
    cog_gfx_sampler sampler = gfx_api->sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){});
    // Written into in the same frame, after they are made.
    gfx_api->buffer_update(buffer, 4, (cog_bytes){pixels, 8});
    gfx_api->texture_update(texture, nullptr, (cog_bytes){pixels, 64});
    CHECK_EQ_INT(COG_RESOURCE_PENDING, get_gfx_state(buffer.id, COG_GFX_RESOURCE_BUFFER));
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, get_gfx_state(buffer.id, COG_GFX_RESOURCE_BUFFER));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(texture));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(cube));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(target));
    CHECK_EQ_INT(COG_RESOURCE_READY, get_gfx_state(sampler.id, COG_GFX_RESOURCE_SAMPLER));
    CHECK_EQ_INT(4, gfx_api->texture_get_size(texture).w);
    CHECK_EQ_INT(12, gfx_api->texture_get_size(cube).h);
    CHECK_EQ_INT(160, gfx_api->texture_get_size(target).w);
    CHECK_EQ_INT(100, gfx_api->texture_get_size(target).h);
    // No copy of the data is kept, and a buffer of every usage has INDIRECT.
    const cog_gfx_object *made =
        core_api->resource_object(buffer.id, &cog_gfx_buffer_resource, "test", nullptr, nullptr);
    CHECK(!made->data);
    CHECK(made->usage & COG_GFX_BUFFER_INDIRECT);
    made = core_api->resource_object(texture.id, &cog_gfx_texture_resource, "test", nullptr, nullptr);
    CHECK(!made->data);
}

BODY(making)

TEST_CHILD(makes_with_no_gpu) {
    compose_headless_gfx();
    run_offscreen(body_making);
}

TEST(on_headless_gfx_buffers_textures_and_samplers_are_ready_at_the_next_frame_with_their_data_freed) {
    struct test_child child;
    SPAWN(makes_with_no_gpu, &child);
    check_child(&child);
}

// ---- With no window

static const char picture_id[] = "art/picture.png", lato_id[] = "fonts/lato.ttf", bin_id[] = "mesh/data.bin",
                  shader_id[] = "shaders/fill.wgsl";

static const char fill_wgsl[] = "#include ./common.wgsl\n"
                                "@group(0) @binding(1) var picture: texture_2d<f32>;\n"
                                "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
                                "    return vec4f(f32(i), 0.0, 0.0, 1.0);\n"
                                "}\n"
                                "@fragment fn fs() -> @location(0) vec4f {\n"
                                "    return fill() * textureLoad(picture, vec2i(0), 0);\n"
                                "}\n";
static const char common_wgsl[] = "fn fill() -> vec4f {\n    return vec4f(0, 1, 0, 1);\n}\n";

static const struct file *const files = FILES(
    BINARY(picture_id, rgba_png), BINARY(lato_id, lato), {bin_id, "0123456789ab"}, {shader_id, fill_wgsl},
    {"shaders/common.wgsl", common_wgsl}, {"bad/corrupt.png", "this is no image"},
    {"bad/cut.png", (const char *)rgba_png, 60},
    {"bad/no_font.ttf", "this is no font"}, {"bad/missing.wgsl", "\n#include ./nowhere.wgsl\n"},
    {"bad/binding.wgsl", "@group(0) @binding(0) var line: texture_1d<f32>;\n"});

static const char *const loaded_ids[] = {picture_id, lato_id, bin_id, shader_id};

static struct {
    cog_gfx_texture target;
    cog_resource_state states[COUNT(loaded_ids)];
    cog_size picture, screen_sized;
    bool window;
} windowless;

static void load_then_quit(void *) {
    if (!windowless.target.id) {
        gfx_api->texture_get(picture_id);
        gfx_api->font_get(lato_id);
        gfx_api->buffer_get(bin_id);
        gfx_api->shader_get(shader_id);
        windowless.target =
            create_texture((cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .render_target = true});
        return;
    }
    bool pending = gfx_api->texture_get_state(windowless.target) == COG_RESOURCE_PENDING;
    for (size_t i = 0; i < COUNT(loaded_ids); i++) {
        windowless.states[i] = core_api->get_resource_state(loaded_ids[i]);
        pending |= windowless.states[i] == COG_RESOURCE_PENDING;
    }
    if (pending) return;
    windowless.picture = gfx_api->texture_get_size(gfx_api->texture_get(picture_id));
    windowless.screen_sized = gfx_api->texture_get_size(windowless.target);
    windowless.window = platform_api->is_window_created();
    platform_api->quit();
}

TEST_CHILD(loads_with_no_window) {
    compose_headless_gfx();
    serve(files, false);
    platform_api->on_update(load_then_quit, nullptr);
    cog_run();
    for (size_t i = 0; i < COUNT(loaded_ids); i++) CHECK_EQ_INT(COG_RESOURCE_READY, windowless.states[i]);
    CHECK_EQ_INT(4, windowless.picture.w);
    CHECK_EQ_INT(4, windowless.picture.h);
    // A phone's app has its window from the start.
    if (windowless.window) return;
    CHECK_EQ_INT(0, windowless.screen_sized.w);
    CHECK_EQ_INT(0, windowless.screen_sized.h);
}

TEST(on_headless_gfx_files_load_under_cog_run_with_no_window_and_a_screen_sized_texture_reads_0_0) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(loads_with_no_window, &child);
    check_child(&child);
}

// ---- A file's traits

// What a texture's traits say, cog's own and its sprite's and game's beside them, and what is wrong in others.
static const char normal_traits[] = "{\"linear\": true, \"mips\": false, \"scale\": 2, \"pivot\": [0, 1],\n"
                                    " \"nine_slice\": [1, 2, 3, 4], \"wrap\": true, \"game\": {\"linear\": 7}}";

static const cog_gfx_texture_shape *get_shape(cog_gfx_texture texture) {
    const cog_gfx_object *object =
        core_api->resource_object(texture.id, &cog_gfx_texture_resource, "test", nullptr, nullptr);
    return &object->texture;
}

static void loading_with_traits(void) {
    static ktx2_file blocks;
    blocks = make_ktx2(find_compressed_format(COG_GFX_FORMAT_ASTC_8X8), 3);
    serve(FILES(BINARY("plain.png", checker_png), BINARY("normal.png", checker_png),
                {"normal.png.traits", normal_traits},
                BINARY("typo.png", checker_png), {"typo.png.traits", "{\n\"liner\": true,\n\"mips\": false}"},
                BINARY("cut.png", checker_png), {"cut.png.traits", "{\"linear\": true"},
                BINARY("wrong.png", checker_png), {"wrong.png.traits", "{\n\"mips\": 4}"},
                BINARY("lato.ttf", lato),
                {"lato.ttf.traits", "{\"rendering\": \"bitmap\", \"raster_size\": 20, \"max_outline\": 0.25}"},
                BINARY("shape.ttf", lato), {"shape.ttf.traits", "{\"rendering\": \"round\"}"},
                BINARY("big.ttf", lato), {"big.ttf.traits", "{\"raster_size\": -1}"},
                {"blocks.ktx2", ktx2_bytes(&blocks).ptr, ktx2_bytes(&blocks).size},
                {"blocks.ktx2.traits", normal_traits}, {"odd.wgsl", "// nothing"}, {"odd.wgsl.traits", "no JSON"}),
          false);
    cog_gfx_texture plain = gfx_api->texture_get("plain.png"), normal = gfx_api->texture_get("normal.png");
    cog_gfx_texture typo = gfx_api->texture_get("typo.png"), compressed = gfx_api->texture_get("blocks.ktx2");
    cog_gfx_font font = gfx_api->font_get("lato.ttf");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(plain.id, COG_GFX_RESOURCE_TEXTURE));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(normal.id, COG_GFX_RESOURCE_TEXTURE));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(typo.id, COG_GFX_RESOURCE_TEXTURE));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(compressed.id, COG_GFX_RESOURCE_TEXTURE));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(font.id, COG_GFX_RESOURCE_FONT));
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8_SRGB, get_shape(plain)->format);
    CHECK_EQ_UINT(3, get_shape(plain)->mips);
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8, get_shape(normal)->format);
    CHECK_EQ_UINT(1, get_shape(normal)->mips);
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8_SRGB, get_shape(typo)->format);
    // A KTX2 in its linear form, with the mips it holds.
    CHECK_EQ_INT(COG_GFX_FORMAT_ASTC_8X8, get_shape(compressed)->format);
    CHECK_EQ_UINT(3, get_shape(compressed)->mips);
    CHECK_EQ_UINT(1, get_shape(typo)->mips);
    CHECK_EQ_INT(COG_GFX_FONT_BITMAP, cog_gfx_font_get_face(font).rendering);
    CHECK_EQ_FLOAT(20, cog_gfx_font_get_face(font).raster_size, 0);
    static const char *const failing[] = {"cut.png", "wrong.png"};
    for (size_t i = 0; i < COUNT(failing); i++)
        CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(gfx_api->texture_get(failing[i]).id, COG_GFX_RESOURCE_TEXTURE));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(gfx_api->font_get("shape.ttf").id, COG_GFX_RESOURCE_FONT));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(gfx_api->font_get("big.ttf").id, COG_GFX_RESOURCE_FONT));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(gfx_api->shader_get("odd.wgsl").id, COG_GFX_RESOURCE_SHADER));
}

BODY(loading_with_traits)

TEST_CHILD(loads_with_traits) {
    compose_headless_gfx();
    run_offscreen(body_loading_with_traits);
}

TEST(a_files_traits_make_its_texture_or_font_and_wrong_ones_fail_the_id_with_their_path_and_line) {
    struct test_child child;
    SPAWN(loads_with_traits, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("WARN: \"typo.png.traits\": line 2: cog knows no trait \"liner\"\n"
                 "ERROR: \"cut.png\": \"cut.png.traits\": line 1: expected , or }\n"
                 "ERROR: \"wrong.png\": \"wrong.png.traits\": line 2: expected true or false\n"
                 "ERROR: \"shape.ttf\": \"shape.ttf.traits\": line 1: rendering is none of \"sdf\", \"bitmap\" and "
                 "\"pixel\"\n"
                 "ERROR: \"big.ttf\": \"big.ttf.traits\": line 1: raster_size is not from 0 to 8192\n",
                 after_version(&child));
}

// A game's loader of sprites, one atlas for all.
static cog_gfx_atlas sprites_atlas;

static void load_sprite(void *, cog_resource res, const char *id, cog_bytes file, cog_bytes traits, bool) {
    cog_gfx_sprite_desc desc = {.flags = COG_GFX_SPRITE_WRAP};
    if (gfx_api->sprite_read_traits(res, id, traits, &desc)) gfx_api->atlas_insert_image(res, sprites_atlas, file, &desc);
}

static void loading_sprites_with_traits(void) {
    serve(FILES(BINARY("plain.png", checker_png), BINARY("hero.png", checker_png), {"hero.png.traits", normal_traits},
                BINARY("flat.png", checker_png), {"flat.png.traits", "{\n\"scales\": 3,\n\"wrap\": false}"},
                BINARY("less.png", checker_png), {"less.png.traits", "{\"scale\": -2}"},
                BINARY("short.png", checker_png), {"short.png.traits", "{\"nine_slice\": [6, 6]}"},
                BINARY("long.png", checker_png), {"long.png.traits", "{\n\"pivot\": [0, 1, 2]}"},
                BINARY("huge.png", checker_png), {"huge.png.traits", "{\"scale\": 65535}"}),
          false);
    sprites_atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                          &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 64});
    core_api->loader_register("*.png", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, load_sprite, nullptr);
    cog_gfx_sprite plain = gfx_api->sprite_get("plain.png"), hero = gfx_api->sprite_get("hero.png");
    cog_gfx_sprite flat = gfx_api->sprite_get("flat.png");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(plain.id, COG_GFX_RESOURCE_SPRITE));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(hero.id, COG_GFX_RESOURCE_SPRITE));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(flat.id, COG_GFX_RESOURCE_SPRITE));
    // What the traits leave out stays as the loader had it.
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(plain);
    CHECK_EQ_UINT(COG_GFX_SPRITE_WRAP, info.desc.flags);
    CHECK_EQ_INT(info.size.w, info.design_size.w);
    CHECK_EQ_UINT(COG_GFX_SPRITE_NONE, gfx_api->sprite_get_info(flat).desc.flags);
    info = gfx_api->sprite_get_info(hero);
    CHECK_EQ_INT(2 * info.size.w, info.design_size.w);
    CHECK_EQ_INT(2 * info.size.h, info.design_size.h);
    CHECK(info.desc.pivot.x == 0 && info.desc.pivot.y == 1 && info.desc.flags == COG_GFX_SPRITE_WRAP);
    CHECK(info.desc.nine_slice.left == 1 && info.desc.nine_slice.top == 2 && info.desc.nine_slice.right == 3 &&
          info.desc.nine_slice.bottom == 4);
    static const char *const failing[] = {"less.png", "short.png", "long.png", "huge.png"};
    for (size_t i = 0; i < COUNT(failing); i++)
        CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(gfx_api->sprite_get(failing[i]).id, COG_GFX_RESOURCE_SPRITE));
}

BODY(loading_sprites_with_traits)

TEST_CHILD(loads_sprites_with_traits) {
    compose_headless_gfx();
    run_offscreen(body_loading_sprites_with_traits);
}

TEST(a_files_traits_describe_the_sprite_a_games_loader_makes_and_wrong_ones_fail_the_id_with_their_path_and_line) {
    struct test_child child;
    SPAWN(loads_sprites_with_traits, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("WARN: \"flat.png.traits\": line 2: cog knows no trait \"scales\"\n"
                 "ERROR: \"less.png\": \"less.png.traits\": line 1: scale is below 0 or not finite\n"
                 "ERROR: \"short.png\": \"short.png.traits\": line 1: nine_slice has 2 numbers, not 4\n"
                 "ERROR: \"long.png\": \"long.png.traits\": line 2: pivot has 3 numbers, not 2\n"
                 "ERROR: \"huge.png\": sprite: into atlas 0x0000000100000001: its scale of 65535 gives {4, 4} the "
                 "design size {262140, 262140}, a side above 65535\n",
                 after_version(&child));
}

// ---- The device's facts, and what only a GPU refuses

static void asking_and_passing(void) {
    for (int format = COG_GFX_FORMAT_NONE + 1; format <= COG_GFX_FORMAT_ASTC_8X8_SRGB; format++)
        CHECK(gfx_api->is_format_supported((cog_gfx_format)format));
    CHECK(!gfx_api->is_format_supported(COG_GFX_FORMAT_NONE));
    CHECK(!gfx_api->is_format_supported((cog_gfx_format)(COG_GFX_FORMAT_ASTC_8X8_SRGB + 1)));
    cog_platform_info info = platform_api->get_platform_info();
    CHECK_EQ_STR("", info.gpu_vendor);
    CHECK_EQ_STR("", info.gpu_name);
    // An i32 returned from an f32, and more layers than any device has.
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(),
                                                   "fn wrong() -> i32 { return 1.5f; }\n"
                                                   "@compute @workgroup_size(1) fn main() { _ = wrong(); }\n",
                                                   nullptr, 0);
    cog_gfx_pipeline pipeline = gfx_api->pipeline_create(
        core_api->new_resource_id(), &(cog_gfx_pipeline_desc){.shader = shader, .compute = "main"});
    cog_gfx_texture texture = create_texture((cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY,
                                                                    .format = COG_GFX_FORMAT_RGBA8,
                                                                    .size = {4, 4},
                                                                    .layers = 1u << 20});
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(pipeline.id, COG_GFX_RESOURCE_PIPELINE));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(texture.id, COG_GFX_RESOURCE_TEXTURE));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(shader));
    CHECK(gfx_api->shader_reflection(shader)->entry_count == 1);
}

BODY(asking_and_passing)

TEST_CHILD(passes_what_a_gpu_refuses) {
    compose_headless_gfx();
    run_offscreen(body_asking_and_passing);
}

TEST(on_headless_gfx_every_format_is_supported_the_device_is_unnamed_and_what_only_a_gpu_refuses_is_ready) {
    struct test_child child;
    SPAWN(passes_what_a_gpu_refuses, &child);
    check_child(&child);
}

// ---- Atlases with mips, let go of with no frame to generate them

// An atlas of mips made, a sprite written into it, and destroyed: the live blocks then.
static int64_t use_an_atlas(void) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64, .mips = 3});
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert(core_api->new_resource_id(), atlas, (cog_bytes){pixels, 256}, (cog_size){8, 8}, nullptr);
    settle(sprite.id, COG_GFX_RESOURCE_SPRITE);
    gfx_api->sprite_destroy(sprite);
    gfx_api->atlas_destroy(atlas);
    // The release is queued at the first step, and what it frees in turn by the next ones.
    for (int i = 0; i < 4; i++) platform_api->test_step();
    return test_allocations_count_live();
}

static void using_atlases(void) {
    int64_t live = 0;
    // The first ones grow what is kept for good.
    for (int i = 0; i < 4; i++) live = use_an_atlas();
    for (int i = 0; i < 4; i++) CHECK_EQ_INT(live, use_an_atlas());
}

BODY(using_atlases)

TEST_CHILD(uses_atlases_with_no_frame) {
    compose_with_gfx(cog_gfx_headless_register);
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    test_get_apis();
    run_offscreen(body_using_atlases);
}

TEST(on_headless_gfx_atlases_with_mips_destroyed_leave_nothing_behind_where_no_frame_renders) {
    struct test_child child;
    SPAWN(uses_atlases_with_no_frame, &child);
    check_child(&child);
}

// ---- A prebaked atlas through a device loss

static void load_sheet(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(res, COG_BYTES(quadrants_jpg), nullptr);
    gfx_api->atlas_add_region(core_api->resource_id("sheet#part"), atlas, (cog_rect){8, 0, 8, 4}, nullptr);
}

static void losing_a_sheet(void) {
    core_api->loader_register("sheet", 0, load_sheet, nullptr);
    const char *id = "sheet";
    core_api->resources_load(&id, 1);
    cog_gfx_sprite part = {core_api->resource_id("sheet#part").id};
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(part.id, COG_GFX_RESOURCE_SPRITE));
    cog_gfx_sprite_info before = gfx_api->sprite_get_info(part);
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    platform_api->test_lose_device();
    for (int i = 0; i < 2; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(part));
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(part.id, COG_GFX_RESOURCE_SPRITE));
    cog_gfx_sprite_info after = gfx_api->sprite_get_info(part);
    CHECK(is_same_info(&before, &after));
    CHECK(after.size.w == 8 && after.uv.x == 0.5f && after.uv.h == 0.25f);
}

BODY(losing_a_sheet)

TEST_CHILD(loses_a_sheet) {
    compose_headless_gfx();
    run_offscreen(body_losing_a_sheet);
}

TEST(on_headless_gfx_a_prebaked_atlass_regions_are_pending_after_a_loss_until_its_id_is_loaded_again_and_stay) {
    struct test_child child;
    SPAWN(loses_a_sheet, &child);
    check_child(&child);
}

// ---- A mesh's bounds and picks

static void picking(void) {
    static const float corners[] = {-1, 0, 2, 3, 1, 5, 0, -4, 3};
    static const uint32_t triangle[] = {0, 1, 2};
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_mesh mesh = scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                           COG_BYTES(corners), COG_BYTES(triangle));
    cog_transform transform = {{10, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_component components[] = {scene_api->node_component(), scene_api->transform_component(),
                                        scene_api->mesh_component()};
    const void *values[] = {&(cog_node){}, &transform, &mesh};
    cog_entity entity = entity_in(world, components, values, 3);
    CHECK(platform_api->test_step());
    cog_box bounds = scene_api->mesh_get_bounds(mesh);
    CHECK_EQ_FLOAT(-1, bounds.min.x, 0);
    CHECK_EQ_FLOAT(-4, bounds.min.y, 0);
    CHECK_EQ_FLOAT(5, bounds.max.z, 0);
    scene_api->update(scene);
    cog_scene_hit hit;
    CHECK(scene_api->raycast(scene, (cog_ray){{0, 0, 3}, {1, 0, 0}}, UINT32_MAX, &hit));
    CHECK(same_entity(entity, hit.entity));
    CHECK_EQ_FLOAT(9, hit.distance, 1e-5f);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

BODY(picking)

TEST_CHILD(picks_a_mesh) {
    compose_headless_gfx();
    run_offscreen(body_picking);
}

TEST(on_headless_gfx_a_mesh_gives_its_bounds_and_is_picked_at_the_next_frame) {
    struct test_child child;
    SPAWN(picks_a_mesh, &child);
    check_child(&child);
}

// ---- The same as builtin's

static void print_sprite(const char *name, cog_gfx_sprite sprite) {
    cog_resource_state state = settle(sprite.id, COG_GFX_RESOURCE_SPRITE);
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    printf("%s: state %d, %d x %d for %d x %d, page %" PRIu32 " at %g %g %g %g\n", name, state, info.size.w,
           info.size.h, info.design_size.w, info.design_size.h, info.layer, info.uv.x, info.uv.y, info.uv.w, info.uv.h);
}

static void print_texture(const char *name, cog_gfx_texture texture) {
    cog_resource_state state = settle(texture.id, COG_GFX_RESOURCE_TEXTURE);
    cog_size size = gfx_api->texture_get_size(texture), last = {};
    // Its fourth mip, where it has one.
    gfx_api->texture_ready(texture, 3, "test", &last, nullptr);
    printf("%s: state %d, %d x %d, down to %d x %d\n", name, state, size.w, size.h, last.w, last.h);
}

// Pixels for the image's own size, or none where payload is NULL.
static void *make_clear(void *payload, const uint8_t *, cog_size size, cog_size *out_size) {
    *out_size = size;
    return payload ? core_api->alloc_zero((size_t)(size.w * size.h) * 4) : nullptr;
}

// A KTX2 of 16 by 16 pixels and 3 mips, in BC7, or else in ASTC 8x8.
static cog_bytes compressed_file(bool bc) {
    static ktx2_file file;
    file = make_ktx2(find_compressed_format(COG_GFX_FORMAT_ASTC_8X8), 3);
    return bc ? COG_BYTES(quadrants_bc7_ktx2) : ktx2_bytes(&file);
}

static void print_atlases(void) {
    // A page has room for one of these, so each adds a page but the first.
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(),
        &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 128, .mips = 3});
    cog_gfx_sprite sprites[3];
    for (size_t i = 0; i < COUNT(sprites); i++)
        sprites[i] = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){64, 64},
                                           &(cog_gfx_sprite_desc){.flags = i == 1 ? COG_GFX_SPRITE_WRAP : 0});
    for (size_t i = 0; i < COUNT(sprites); i++) print_sprite("sprite", sprites[i]);
    print_sprite("image sprite",
                 gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(rgba_png), nullptr));
    print_sprite("scaled image sprite",
                 gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(rgba_png),
                                             &(cog_gfx_sprite_desc){.scale = 1.5f}));
    print_sprite("transformed sprite",
                 gfx_api->atlas_insert_image_transformed(core_api->new_resource_id(), atlas, COG_BYTES(rgba_png),
                                                         make_clear, &atlas, nullptr));
    print_sprite("failed transform",
                 gfx_api->atlas_insert_image_transformed(core_api->new_resource_id(), atlas, COG_BYTES(rgba_png),
                                                         make_clear, nullptr, nullptr));
    print_texture("pages", gfx_api->atlas_get_texture(atlas));
    cog_gfx_atlas sheet = gfx_api->atlas_create_image(core_api->new_resource_id(), COG_BYTES(quadrants_jpg),
                                                      &(cog_gfx_atlas_image_desc){.mips = 4});
    print_sprite("region", gfx_api->atlas_add_region(core_api->new_resource_id(), sheet, (cog_rect){4, 8, 12, 6},
                                                     &(cog_gfx_sprite_desc){.scale = 2.1f}));
    print_sprite("region outside", gfx_api->atlas_add_region(core_api->new_resource_id(), sheet,
                                                             (cog_rect){4, 8, 13, 6}, nullptr));
    print_texture("sheet", gfx_api->atlas_get_texture(sheet));
    const cog_bytes compressed = compressed_file(gfx_api->is_format_supported(COG_GFX_FORMAT_BC7));
    print_texture("compressed", gfx_api->texture_create_image(core_api->new_resource_id(), compressed, nullptr));
    cog_gfx_atlas prebaked = gfx_api->atlas_create_image(core_api->new_resource_id(), compressed, nullptr);
    print_sprite("region of blocks", gfx_api->atlas_add_region(core_api->new_resource_id(), prebaked,
                                                               (cog_rect){4, 8, 12, 6}, nullptr));
    print_sprite("sprite of blocks",
                 gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(quadrants_bc7_ktx2), nullptr));
    cog_gfx_atlas fields =
        gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8});
    static const float spread = 3;
    print_sprite("field", gfx_api->atlas_insert_image_transformed(core_api->new_resource_id(), fields,
                                                                  COG_BYTES(rgba_png), gfx_api->image_make_sdf,
                                                                  (void *)&spread, nullptr));
}

static void describing_text(void) {
    serve(files, false);
    cog_gfx_font font = gfx_api->font_get(lato_id);
    printf("font: state %d\n", settle(font.id, COG_GFX_RESOURCE_FONT));
    cog_gfx_font_metrics metrics = gfx_api->font_get_metrics(font);
    printf("metrics: %.9g %.9g %.9g\n", metrics.ascent, metrics.descent, metrics.line_height);
    cog_gfx_atlas atlas =
        gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8});
    cog_gfx_sprite food = gfx_api->atlas_insert(core_api->new_resource_id(), atlas,
                                                (cog_bytes){pixels, 32 * 16 * 4}, (cog_size){32, 16}, nullptr);
    gfx_api->icon_register("food", food);
    gfx_api->font_register("other", gfx_api->font_get("cog:fonts/default"));
    static const char string[] = "AV \\l{other}To\\l{}\n\\i{food}Wave";
    cog_gfx_text_style style = {.size = 3, .max_width = 15, .align = COG_GFX_TEXT_ALIGN_CENTER, .markup = true};
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, string, &style);
    printf("text: state %d\n", settle(text.id, COG_GFX_RESOURCE_TEXT));
    cog_gfx_text_info info = gfx_api->text_get_info(text);
    cog_rect caret = gfx_api->text_get_caret(text, 4);
    printf("size %.9g %.9g, word %.9g, caret %.9g %.9g %.9g\n", info.size.x, info.size.y, info.word_width, caret.x,
           caret.y, caret.h);
    cog_gfx_text_glyph glyphs[16];
    uint32_t count = gfx_api->font_layout_text(font, string, &style, glyphs, COUNT(glyphs));
    for (uint32_t i = 0; i < count; i++) {
        cog_rect rect = glyphs[i].rect;
        printf("%.9g %.9g %.9g %.9g\n", rect.x, rect.y, rect.w, rect.h);
        if (glyphs[i].sprite.id) print_sprite("glyph", glyphs[i].sprite);
    }
}

static cog_gfx_pipeline make_pipeline(cog_gfx_shader shader, const char *fragment) {
    return gfx_api->pipeline_create(core_api->new_resource_id(),
                                    &(cog_gfx_pipeline_desc){.shader = shader,
                                                             .vertex = "vs",
                                                             .fragment = fragment,
                                                             .color[0] = COG_GFX_FORMAT_RGBA8});
}

static void describing_shaders(void) {
    serve(files, false);
    cog_gfx_shader shader = gfx_api->shader_get(shader_id);
    printf("pipeline: state %d\n", settle(make_pipeline(shader, "fs").id, COG_GFX_RESOURCE_PIPELINE));
    const cog_wgsl_reflection *reflection = gfx_api->shader_reflection(shader);
    const cog_wgsl_binding *binding = gfx_api->wgsl_find_binding(reflection, "picture");
    printf("shader: state %d, %" PRIu32 " entry points, picture at %" PRIu32 " %" PRIu32 "\n",
           gfx_api->shader_get_state(shader), reflection->entry_count, binding->group, binding->binding);
    // One at a time, so their errors come in this order: a missing entry point, a missing include, a binding cog has no
    // texture for, and a pipeline of a failed shader.
    printf("no entry point: state %d\n", settle(make_pipeline(shader, "none").id, COG_GFX_RESOURCE_PIPELINE));
    printf("no include: state %d\n", settle(gfx_api->shader_get("bad/missing.wgsl").id, COG_GFX_RESOURCE_SHADER));
    cog_gfx_shader wrong = gfx_api->shader_get("bad/binding.wgsl");
    printf("wrong binding: state %d\n", settle(wrong.id, COG_GFX_RESOURCE_SHADER));
    printf("failed shader: state %d\n", settle(make_pipeline(wrong, "fs").id, COG_GFX_RESOURCE_PIPELINE));
}

static void describing_resources(void) {
    serve(files, false);
    print_texture("picture", gfx_api->texture_get(picture_id));
    print_texture("array", create_texture((cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY,
                                                                 .format = COG_GFX_FORMAT_RG16F,
                                                                 .size = {40, 20},
                                                                 .layers = 3,
                                                                 .mips = COG_GFX_ALL_MIPS}));
    print_texture("screen-sized", create_texture((cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8,
                                                                        .screen_scale = 0.3f,
                                                                        .render_target = true}));
    print_texture("corrupt", gfx_api->texture_get("bad/corrupt.png"));
    print_texture("cut", gfx_api->texture_get("bad/cut.png"));
    printf("no font: state %d\n", settle(gfx_api->font_get("bad/no_font.ttf").id, COG_GFX_RESOURCE_FONT));
    printf("buffer: state %d\n", settle(gfx_api->buffer_get(bin_id).id, COG_GFX_RESOURCE_BUFFER));
    print_atlases();
}

BODY(describing_resources)
BODY(describing_text)
BODY(describing_shaders)

// Runs body on the gfx composed, its output in order, whether printed or logged.
static void describe(cog_test_fn body) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    run_offscreen(body);
}

static void describe_on_builtin(cog_test_fn body) {
    test_register_builtins();
    test_get_apis();
    describe(body);
}

static void describe_on_headless(cog_test_fn body) {
    compose_headless_gfx();
    describe(body);
}

// Blanks the digits of the handles output names, which differ by what else each gfx has made, as builtin its target.
static void blank_handles(char *output) {
    for (char *at = strstr(output, "0x"); at; at = strstr(at, "0x"))
        for (at += 2; isxdigit((unsigned char)*at); at++) *at = '-';
}

// Both children described the same, to the end, each text of holds, up to a NULL, among it.
static void check_same(struct test_child *builtin, struct test_child *headless, const char *const *holds) {
    CHECK_EQ_INT(0, builtin->exit_code);
    CHECK_EQ_INT(0, headless->exit_code);
    blank_handles(builtin->output);
    blank_handles(headless->output);
    CHECK_EQ_STR(after_version(builtin), after_version(headless));
    // Not cut to fit.
    CHECK(strlen(headless->output) < sizeof headless->output - 1);
    for (; *holds; holds++) CHECK(strstr(headless->output, *holds));
}

TEST_CHILD(describes_resources_on_builtin) {
    describe_on_builtin(body_describing_resources);
}

TEST_CHILD(describes_resources_on_headless) {
    describe_on_headless(body_describing_resources);
}

TEST(headless_gfx_gives_textures_and_sprites_builtins_sizes_states_and_placements_and_corrupt_files_its_errors) {
    struct test_child builtin, headless;
    SPAWN(describes_resources_on_builtin, &builtin);
    SPAWN(describes_resources_on_headless, &headless);
    check_same(&builtin, &headless,
               (const char *const[]){"picture: state 1, 4 x 4", "\"bad/corrupt.png\"", "\"bad/cut.png\"",
                                     "\"bad/no_font.ttf\"", "page 2 at", "transformed sprite: state 1, 4 x 4",
                                     "failed transform: state 2", "its transform returned NULL", "pages: state 1",
                                     "field: state 1, 5 x 5", "compressed: state 1, 16 x 16",
                                     "with no pixels for an atlas cog packs", nullptr});
}

TEST_CHILD(describes_text_on_builtin) {
    describe_on_builtin(body_describing_text);
}

TEST_CHILD(describes_text_on_headless) {
    describe_on_headless(body_describing_text);
}

TEST(headless_gfx_gives_a_font_builtins_metrics_and_glyphs_and_a_text_its_layout) {
    struct test_child builtin, headless;
    SPAWN(describes_text_on_builtin, &builtin);
    SPAWN(describes_text_on_headless, &headless);
    check_same(&builtin, &headless, (const char *const[]){"text: state 1", "glyph: state 1", nullptr});
}

TEST_CHILD(describes_shaders_on_builtin) {
    describe_on_builtin(body_describing_shaders);
}

TEST_CHILD(describes_shaders_on_headless) {
    describe_on_headless(body_describing_shaders);
}

TEST(headless_gfx_gives_shaders_and_pipelines_builtins_states_and_reflection_and_their_errors_in_c_the_same) {
    struct test_child builtin, headless;
    SPAWN(describes_shaders_on_builtin, &builtin);
    SPAWN(describes_shaders_on_headless, &headless);
    check_same(&builtin, &headless,
               (const char *const[]){"pipeline: state 1", "picture at 0 1", "bad/missing.wgsl:2", "bad/binding.wgsl:1",
                                     "failed shader: state 2", nullptr});
}
