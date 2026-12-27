// Images from KTX2 files (api.md, Textures and Atlases; architecture.md, Graphics, Resources and Atlases): in each
// format the device has, a texture and a prebaked atlas draw the file's blocks in each of the file's mips, sRGB or linear
// as the call says, a real encoder's files among them; ids load them, whatever their extension; updates held while one
// decodes; what an atlas cog packs, a transform and a device without the format answer; and a device loss, after which
// each is loaded again, or fails where its reload is another image. Each in a child stepping an offscreen cog_test_run,
// skipped where the device lacks what it needs. What the decoder refuses is decoder's ktx2_tests.c's.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/builtin/image_loads.h"
#include "gfx/builtin/lacks.h"
#include "gfx/builtin/shown.h"
#include "gfx/builtin/shown_blocks.h"
#include "gfx/ktx2.h"
#include "gfx/png.h"
#include "gfx/resources.h"
#include "gfx/served.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// ---- what the tests share

#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// A child running body on the builtins, and the test spawning it.
#define RUNS(child_name, body, test_name)                                                                              \
    BODY(body)                                                                                                         \
    TEST_CHILD(child_name) {                                                                                           \
        test_register_builtins();                                                                                      \
        test_get_apis();                                                                                               \
        run_shown(body_##body);                                                                                        \
    }                                                                                                                  \
    TEST(test_name) {                                                                                                  \
        struct test_child child;                                                                                       \
        SPAWN(child_name, &child);                                                                                     \
        CHECK_CHILD_OR_SKIP(&child);                                                                                   \
    }

// An sRGB format the device has: every device with WebGPU has one of these.
static const compressed_format *find_supported(void) {
    return find_compressed_format(gfx_api->is_format_supported(COG_GFX_FORMAT_BC7) ? COG_GFX_FORMAT_BC7_SRGB
                                                                        : COG_GFX_FORMAT_ASTC_6X6_SRGB);
}

static bool is_srgb(const compressed_format *format) {
    return format->plain == COG_GFX_FORMAT_RGBA8_SRGB;
}

static const cog_gfx_texture_shape *shape_of(cog_gfx_texture texture) {
    const cog_gfx_object *object =
        core_api->resource_object(texture.id, &cog_gfx_texture_resource, "test", nullptr, nullptr);
    return &object->texture;
}

static cog_resource_state settle_sprite(cog_gfx_sprite sprite) {
    while (gfx_api->sprite_get_state(sprite) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) break;
    return gfx_api->sprite_get_state(sprite);
}

static cog_resource_state settle_id(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) break;
    return core_api->get_resource_state(id);
}

// ---- drawn in every format

// Whether texture is of format, two blocks a side, with mips, and draws each of them.
static bool draws_file(const compressed_format *format, cog_gfx_texture texture, uint32_t mips, bool array) {
    const cog_gfx_texture_shape *shape = shape_of(texture);
    const cog_size size = gfx_api->texture_get_size(texture);
    const int32_t side = 2 * format->block;
    if (gfx_api->texture_get_state(texture) != COG_RESOURCE_READY || shape->format != format->format ||
        shape->mips != mips || size.w != side || size.h != side) {
        printf("%s: state %d, of %s, %u mips, {%d, %d}\n", format->name, gfx_api->texture_get_state(texture),
               cog_gfx_format_name(shape->format), shape->mips, size.w, size.h);
        return false;
    }
    for (uint32_t mip = 0; mip < mips; mip++)
        if (!draws_mip(format, texture, mip, side >> mip, array)) return false;
    return true;
}

// Checks a texture and a prebaked atlas of a file of format with mips, which the file says is of the other colour space.
static void check_format(const compressed_format *format, uint32_t mips) {
    ktx2_file file = make_ktx2(format, mips);
    const uint32_t vk_format = vk_format_of(format->format);
    const bool linear = !is_srgb(format), single = format->plain == COG_GFX_FORMAT_R8 || format->plain == COG_GFX_FORMAT_RG8;
    if (!single) put_ktx2(&file, KTX2_VK_FORMAT, 4, linear ? vk_format + 1 : vk_format - 1);
    cog_gfx_texture texture = gfx_api->texture_create_image(core_api->new_resource_id(), ktx2_bytes(&file),
                                                            &(cog_gfx_image_desc){.linear = linear});
    CHECK(step_until_settled(texture));
    CHECK(draws_file(format, texture, mips, false));
    // BC4 and BC5 are linear whatever is asked for.
    if (single) {
        texture = gfx_api->texture_create_image(core_api->new_resource_id(), ktx2_bytes(&file), nullptr);
        CHECK(step_until_settled(texture));
        CHECK(draws_file(format, texture, mips, false));
    }
    // The atlas has the file's mips, whatever its desc asks for.
    static const uint32_t asked[] = {0, 2, COG_GFX_ALL_MIPS, 100};
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(
        core_api->new_resource_id(), ktx2_bytes(&file),
        &(cog_gfx_atlas_image_desc){.linear = linear, .mips = asked[(format->format + mips) % 4]});
    cog_gfx_sprite sprite = gfx_api->atlas_add_region(
        core_api->new_resource_id(), atlas, (cog_rect){(float)format->block, 1, (float)format->block, 2}, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_sprite(sprite));
    const cog_rect uv = gfx_api->sprite_get_info(sprite).uv;
    CHECK_EQ_FLOAT(0.5f, uv.x, 0);
    CHECK_EQ_FLOAT(0.5f, uv.w, 0);
    CHECK_EQ_INT(format->block, gfx_api->sprite_get_info(sprite).size.w);
    CHECK(draws_file(format, gfx_api->atlas_get_texture(atlas), mips, true));
}

static void check_mips(const compressed_format *format) {
    check_format(format, 1);
    check_format(format, 3);
    CHECK_EQ_STR("", core_api->get_last_error());
}

static void drawing_bc(void) {
    check_each_format("texture-compression-bc", check_mips);
}

static void drawing_astc(void) {
    check_each_format("texture-compression-astc", check_mips);
}

RUNS(draws_bc_files, drawing_bc,
     a_bc_ktx2_draws_as_a_texture_and_a_prebaked_atlas_with_its_own_mips_one_where_it_has_one_srgb_as_the_call_says)
RUNS(draws_astc_files, drawing_astc,
     an_astc_ktx2_draws_as_a_texture_and_a_prebaked_atlas_with_its_own_mips_one_where_it_has_one_srgb_as_the_call_says)

// ---- a real encoder's

// The corners of a mip's first 16 pixels, or of all of it, and what KTX-Software itself decodes there.
typedef struct real_mip {
    int32_t last;
    uint8_t colours[4][3];
} real_mip;

static void check_real(cog_gfx_format format, cog_bytes file, const real_mip mips[2]) {
    if (!gfx_api->is_format_supported(format)) {
        printf("%s%s\n", lacks, find_compressed_format(format)->feature);
        return;
    }
    cog_gfx_texture texture = gfx_api->texture_create_image(core_api->new_resource_id(), file, nullptr);
    CHECK(step_until_settled(texture));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(texture));
    CHECK_EQ_UINT(3, shape_of(texture)->mips);
    for (uint32_t mip = 0; mip < 2; mip++) {
        probe_point points[4];
        for (int i = 0; i < 4; i++) {
            const uint8_t *colour = mips[mip].colours[i];
            points[i] = (probe_point){i % 2 * mips[mip].last, i / 2 * mips[mip].last,
                                      {colour[2], colour[1], colour[0], 255}, 2};
        }
        CHECK(show(texture, mip, 0, false));
        CHECK(probe_check(points, 4, __FILE__, __LINE__));
    }
}

static void drawing_real_bc(void) {
    check_real(COG_GFX_FORMAT_BC7, COG_BYTES(quadrants_bc7_ktx2),
               (const real_mip[]){{15, {{230, 40, 30}, {40, 200, 60}, {30, 60, 220}, {240, 240, 240}}},
                                  {7, {{219, 65, 65}, {89, 199, 84}, {87, 84, 216}, {230, 233, 235}}}});
}

static void drawing_real_astc(void) {
    check_real(COG_GFX_FORMAT_ASTC_6X6, COG_BYTES(quadrants_astc_ktx2),
               (const real_mip[]){{15, {{230, 40, 30}, {40, 200, 60}, {30, 60, 220}, {240, 240, 240}}},
                                  {11, {{222, 66, 66}, {89, 200, 79}, {85, 81, 215}, {228, 232, 234}}}});
}

RUNS(draws_a_real_bc_file, drawing_real_bc, a_real_encoders_bc7_ktx2_draws_its_picture_in_its_own_mips)
RUNS(draws_a_real_astc_file, drawing_real_astc, a_real_encoders_astc_ktx2_draws_its_picture_in_its_own_mips)

// ---- through ids, and updates

static void loading(void) {
    const compressed_format *format = find_supported();
    const ktx2_file file = make_ktx2(format, 3);
    const char *text = (const char *)file.bytes;
    serve(FILES({"art/sheet.ktx2", text, file.size}, {"art/logo.png", text, file.size},
                BINARY("art/zstd.ktx2", quadrants_zstd_ktx2), {"art/cut.ktx2", text, file.size - 1}),
          false);
    // Under another image's id too.
    static const char *const ids[] = {"art/sheet.ktx2", "art/logo.png"};
    for (int i = 0; i < 2; i++) {
        cog_gfx_texture texture = gfx_api->texture_get(ids[i]);
        CHECK_EQ_INT(COG_RESOURCE_READY, settle_id(ids[i]));
        CHECK(draws_file(format, texture, 3, false));
    }
    core_api->on_log(hear, nullptr);
    CHECK(gfx_api->texture_get("art/zstd.ktx2").id && gfx_api->texture_get("art/cut.ktx2").id);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_id("art/zstd.ktx2"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_id("art/cut.ktx2"));
    CHECK_EQ_INT(1, heard_times("\"art/zstd.ktx2\": texture: its supercompressionScheme is 2, zstd, and cog takes it "));
    CHECK_EQ_INT(1, heard_times("\"art/cut.ktx2\": texture: its mip 0, 64 bytes at "));
    CHECK_EQ_INT(2, heard.count);
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_STR("", core_api->get_last_error());
}

RUNS(loads_files, loading, a_ktx2_loads_through_its_own_id_and_one_ending_in_png_and_a_broken_one_fails_its_id_with_why)

static void updating(void) {
    const compressed_format *format = find_supported();
    const ktx2_file file = make_ktx2(format, 3);
    uint8_t block[16];
    make_block(format, block_colours[5], block);
    hold_images(true);
    cog_gfx_texture texture = gfx_api->texture_create_image(core_api->new_resource_id(), ktx2_bytes(&file), nullptr);
    // Held until it has decoded, whatever format that gives it: a block into mip 1, and one of no block's size.
    gfx_api->texture_update(texture, &(cog_gfx_texture_region){.mip = 1}, (cog_bytes){block, format->block_bytes});
    gfx_api->texture_update(texture, &(cog_gfx_texture_region){.mip = 2}, (cog_bytes){block, 4});
    core_api->on_log(hear, nullptr);
    hold_images(false);
    CHECK(step_until_settled(texture));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(texture));
    CHECK_EQ_INT(1, heard_times("data is 4 bytes, not the 16 of the region's"));
    CHECK_EQ_INT(1, heard.count);
    core_api->on_log(nullptr, nullptr);
    const int32_t inside = format->block - 1;
    const probe_point updated[] = {expect_colour(format, 0, 0, block_colours[5]),
                                   expect_colour(format, inside, inside, block_colours[5])};
    CHECK(show(texture, 1, 0, false));
    CHECK(probe_check(updated, 2, __FILE__, __LINE__));
    CHECK(draws_mip(format, texture, 0, 2 * format->block, false));
}

RUNS(updates_files, updating, an_update_of_a_ktx2_still_decoding_is_applied_after_its_blocks_and_checked_against_its_format)

// ---- refused

static void *keep_pixels(void *, const uint8_t *, cog_size, cog_size *) {
    printf("the transform ran\n");
    return nullptr;
}

static void packing(void) {
    static const float spread = 2;
    const cog_bytes file = COG_BYTES(quadrants_bc7_ktx2);
    cog_gfx_atlas colours = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 64});
    cog_gfx_atlas fields = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 64});
    core_api->on_log(hear, nullptr);
    const cog_gfx_sprite sprites[] = {
        gfx_api->atlas_insert_image(core_api->new_resource_id(), colours, file, nullptr),
        gfx_api->atlas_insert_image_transformed(core_api->new_resource_id(), colours, file, keep_pixels, nullptr,
                                                nullptr),
        gfx_api->atlas_insert_image_transformed(core_api->new_resource_id(), fields, file, gfx_api->image_make_sdf,
                                                (void *)&spread, nullptr),
    };
    for (int i = 0; i < 3; i++) {
        CHECK(sprites[i].id != 0);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_sprite(sprites[i]));
    }
    CHECK_EQ_INT(1, heard_times("it is BC7, compressed, with no pixels for an atlas cog packs: "
                                "gfx_api->atlas_create_image makes an atlas of one"));
    CHECK_EQ_INT(2, heard_times("it is BC7, compressed, with no pixels for a transform: "
                                "gfx_api->atlas_create_image makes an atlas of one"));
    CHECK_EQ_INT(3, heard.count);
    core_api->on_log(nullptr, nullptr);
}

RUNS(packs_files, packing, an_atlas_cog_packs_and_a_transform_refuse_a_ktx2_with_why)

static void lacking(void) {
    core_api->on_log(hear, nullptr);
    cog_gfx_texture texture =
        gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(quadrants_bc7_ktx2), nullptr);
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(core_api->new_resource_id(), COG_BYTES(quadrants_astc_ktx2),
                                                      &(cog_gfx_atlas_image_desc){.linear = true});
    cog_gfx_sprite sprite =
        gfx_api->atlas_add_region(core_api->new_resource_id(), atlas, (cog_rect){0, 0, 4, 4}, nullptr);
    CHECK(step_until_settled(texture));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(texture));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_sprite(sprite));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, state_of(atlas.id, &cog_gfx_atlas_resource));
    CHECK_EQ_INT(1, heard_times("the device lacks texture-compression-bc, which BC7_SRGB needs"));
    // The atlas's texture, the atlas and its sprite.
    CHECK_EQ_INT(3, heard_times("the device lacks texture-compression-astc, which ASTC_6X6 needs"));
    CHECK_EQ_INT(4, heard.count);
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(lacking)

TEST_CHILD(lacks_the_formats) {
    test_register_builtins();
    test_get_apis();
    cog_gfx_without_compression = true;
    run_shown(body_lacking);
}

TEST(a_ktx2_in_a_format_the_device_lacks_fails_the_texture_or_the_atlas_and_its_sprites_naming_the_format) {
    struct test_child child;
    SPAWN(lacks_the_formats, &child);
    check_child(&child);
}

// ---- a device loss

// What the sheet's loader makes it of, and how many times it ran.
static ktx2_file sheet_file;
static uint32_t sheet_loads; // atomically
static bool sheet_is_png;

static void load_sheet(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    __atomic_add_fetch(&sheet_loads, 1, __ATOMIC_ACQ_REL);
    static const uint8_t pixels[16 * 16 * 4];
    const int32_t side = 2 * find_supported()->block;
    const cog_bytes png = png_of(pixels, (cog_size){side, side});
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(res, sheet_is_png ? png : ktx2_bytes(&sheet_file), nullptr);
    core_api->free((void *)png.ptr);
    gfx_api->atlas_add_region(core_api->resource_id("sheet#region"), atlas, (cog_rect){0, 0, 4, 4}, nullptr);
}

static void losing(void) {
    const compressed_format *format = find_supported();
    sheet_file = make_ktx2(format, 3);
    serve(FILES({"art/picture.ktx2", (const char *)sheet_file.bytes, sheet_file.size}), false);
    core_api->loader_register("sheet", 0, load_sheet, nullptr);
    cog_gfx_texture picture = gfx_api->texture_get("art/picture.ktx2");
    cog_gfx_atlas sheet = gfx_api->atlas_get("sheet");
    const cog_gfx_sprite region = {core_api->resource_id("sheet#region").id};
    for (uint32_t loss = 0; loss <= 2; loss++) {
        if (loss) lose();
        CHECK_EQ_INT(COG_RESOURCE_READY, settle_id("art/picture.ktx2"));
        CHECK_EQ_INT(COG_RESOURCE_READY, settle_id("sheet"));
        CHECK_EQ_INT(COG_RESOURCE_READY, settle_sprite(region));
        CHECK_EQ_UINT(loss + 1, __atomic_load_n(&sheet_loads, __ATOMIC_ACQUIRE));
        CHECK(draws_file(format, picture, 3, false));
        CHECK(draws_file(format, gfx_api->atlas_get_texture(sheet), 3, true));
    }
    CHECK_EQ_STR("", core_api->get_last_error());
}

RUNS(loses_files, losing, after_a_loss_a_ktx2s_texture_and_prebaked_atlas_are_loaded_again_and_draw_as_before)

// Loads the sheet anew, loses the device with what is then loaded changed, and checks that it fails with why.
static void check_changed(void (*change)(void), const char *why) {
    const char *id = "sheet";
    core_api->resources_unload(&id, 1);
    sheet_file = make_ktx2(find_supported(), 3);
    sheet_is_png = false;
    core_api->resources_load(&id, 1);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_id(id));
    heard.count = 0;
    change();
    lose();
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_id(id));
    CHECK_EQ_INT(1, heard_times("\"sheet\": atlas: its reload's image is "));
    CHECK_EQ_INT(1, heard_times(why));
}

static void give_one_mip(void) {
    sheet_file = make_ktx2(find_supported(), 1);
}

static void give_a_png(void) {
    sheet_is_png = true;
}

static void failing_changed(void) {
    const compressed_format *format = find_supported();
    core_api->on_log(hear, nullptr);
    core_api->loader_register("sheet", 0, load_sheet, nullptr);
    char why[96];
    snprintf(why, sizeof why, "is %s with 1 mips, not the %s with 3 it had", format->name, format->name);
    check_changed(give_one_mip, why);
    snprintf(why, sizeof why, "is RGBA8_SRGB with 1 mips, not the %s with 3 it had", format->name);
    check_changed(give_a_png, why);
    core_api->on_log(nullptr, nullptr);
}

RUNS(fails_changed_files, failing_changed, a_reload_that_gives_a_prebaked_atlas_other_mips_or_another_format_fails_it_with_why)
