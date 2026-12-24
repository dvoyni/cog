// Design sizes (api.md, Atlases; architecture.md, Graphics, Atlases), with no adapter: a sprite's, given at its insert
// or its image's own, beside its image's own pixels, which its updates take; the ones an insert refuses, whichever of
// the three it is; and those gfx_api->image_get_design_size reads from a PNG's pHYs and a JPEG's JFIF density, from
// headers written here with no pixels behind them, so read with no decoding.

#include "cog.h"
#include "gfx/images.h"
#include "gfx/ktx2.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// ---- a sprite's

static cog_gfx_atlas make_atlas(void) {
    return gfx_api->atlas_create(core_api->new_resource_id(),
                                 &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
}

#define CHECK_SIZE(ew, eh, size)                                                                                       \
    do {                                                                                                               \
        cog_size size_ = (size);                                                                                       \
        CHECK_EQ_INT(ew, size_.w);                                                                                     \
        CHECK_EQ_INT(eh, size_.h);                                                                                     \
    } while (0)

TEST(a_sprites_info_gives_its_images_pixels_and_its_design_size_the_images_own_where_none_is_given) {
    cog_gfx_atlas atlas = make_atlas();
    static const uint8_t pixels[5 * 3 * 4];
    cog_gfx_sprite plain =
        gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){5, 3}, nullptr);
    cog_gfx_sprite halved = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){5, 3},
                                                  &(cog_gfx_sprite_desc){.size = {9, 65535}});
    CHECK_SIZE(5, 3, gfx_api->sprite_get_info(plain).size);
    CHECK_SIZE(5, 3, gfx_api->sprite_get_info(plain).desc.size);
    CHECK_SIZE(5, 3, gfx_api->sprite_get_info(halved).size);
    CHECK_SIZE(9, 65535, gfx_api->sprite_get_info(halved).desc.size);
    // Its place is its image's, and its updates take its image's pixels.
    CHECK_EQ_FLOAT(5.0f / 64, gfx_api->sprite_get_info(halved).uv.w, 0);
    gfx_api->sprite_update(halved, COG_BYTES(pixels));
    gfx_api->atlas_destroy(atlas);
}

static void *no_pixels(void *, const uint8_t *, cog_size, cog_size *) {
    return nullptr;
}

TEST(a_design_size_with_a_side_negative_or_too_large_or_only_one_0_fails_every_insert) {
    static const struct {
        cog_size size;
        const char *why;
    } refused[] = {
        {{-1, 4}, "desc->size {-1, 4}: a side is negative"},      {{4, -1}, "desc->size {4, -1}: a side is negative"},
        {{0, 4}, "desc->size {0, 4}: only one side is 0"},        {{4, 0}, "desc->size {4, 0}: only one side is 0"},
        {{65536, 4}, "desc->size {65536, 4}: a side is above 65535"},
        {{4, 65536}, "desc->size {4, 65536}: a side is above 65535"},
    };
    EXPECT_ERROR("gfx_api->atlas_insert: desc->size {");
    EXPECT_ERROR("gfx_api->atlas_insert_image: desc->size {");
    EXPECT_ERROR("gfx_api->atlas_insert_image_transformed: desc->size {");
    cog_gfx_atlas atlas = make_atlas();
    static const uint8_t pixels[4];
    for (size_t i = 0; i < sizeof refused / sizeof *refused; i++) {
        const cog_gfx_sprite_desc desc = {.size = refused[i].size};
        cog_resource res = core_api->new_resource_id();
        CHECK_EQ_UINT(0, gfx_api->atlas_insert(res, atlas, COG_BYTES(pixels), (cog_size){1, 1}, &desc).id);
        CHECK(strstr(core_api->get_last_error(), refused[i].why));
        CHECK_EQ_UINT(0, gfx_api->atlas_insert_image(res, atlas, COG_BYTES(rgba_png), &desc).id);
        CHECK(strstr(core_api->get_last_error(), refused[i].why));
        CHECK_EQ_UINT(0, gfx_api->atlas_insert_image_transformed(res, atlas, COG_BYTES(rgba_png), no_pixels, nullptr,
                                                                 &desc).id);
        CHECK(strstr(core_api->get_last_error(), refused[i].why));
    }
    gfx_api->atlas_destroy(atlas);
}

// ---- a file's

// A file's header, written byte by byte.
typedef struct file {
    uint8_t bytes[256];
    size_t size;
} file;

static void put_bytes(file *f, const void *bytes, size_t size) {
    memcpy(f->bytes + f->size, bytes, size);
    f->size += size;
}

// value, big-endian, in count bytes.
static void put_number(file *f, uint32_t value, int count) {
    while (count--) f->bytes[f->size++] = (uint8_t)(value >> (8 * count));
}

static cog_size design_size_of(const file *f) {
    return gfx_api->image_get_design_size((cog_bytes){f->bytes, f->size});
}

// A PNG of size up to where its pixels start, with a pHYs of x and y pixels a unit, 1 for a metre, but for x 0.
static file png(cog_size size, uint32_t x, uint32_t y, uint8_t unit) {
    file f = {};
    put_bytes(&f, "\x89PNG\r\n\x1a\n", 8);
    put_number(&f, 13, 4);
    put_bytes(&f, "IHDR", 4);
    put_number(&f, (uint32_t)size.w, 4);
    put_number(&f, (uint32_t)size.h, 4);
    put_bytes(&f, "\x08\x06\0\0\0crc.", 9);
    if (x) {
        // A chunk of another kind before it, as a gamma's is.
        put_number(&f, 4, 4);
        put_bytes(&f, "gAMA\0\0\xb1\x8f" "crc.", 12);
        put_number(&f, 9, 4);
        put_bytes(&f, "pHYs", 4);
        put_number(&f, x, 4);
        put_number(&f, y, 4);
        put_number(&f, unit, 1);
        put_bytes(&f, "crc.", 4);
    }
    put_number(&f, 0, 4);
    put_bytes(&f, "IDATcrc.", 8);
    return f;
}

// The pixels a metre a tool stores for dpi.
static uint32_t a_metre(double dpi) {
    return (uint32_t)lround(dpi / 0.0254);
}

// A JPEG of size up to its scan, with JFIF's density of x and y dots a unit, 1 for an inch and 2 for a centimetre, but
// for x 0, when it has Exif's segment instead.
static file jpeg(cog_size size, uint32_t x, uint32_t y, uint8_t unit) {
    file f = {};
    put_bytes(&f, "\xff\xd8", 2);
    if (x) {
        put_bytes(&f, "\xff\xe0\0\x10JFIF\0\x01\x01", 11);
        put_number(&f, unit, 1);
        put_number(&f, x, 2);
        put_number(&f, y, 2);
        put_bytes(&f, "\0\0", 2);
    } else {
        put_bytes(&f, "\xff\xe1\0\x08" "Exif\0\0", 10);
    }
    // A table, whose marker lies among the frames', then a byte of fill and the frame, progressive.
    put_bytes(&f, "\xff\xc4\0\x05\x01\x02\x03", 7);
    put_bytes(&f, "\xff\xff\xc2\0\x0b\x08", 6);
    put_number(&f, (uint32_t)size.h, 2);
    put_number(&f, (uint32_t)size.w, 2);
    put_bytes(&f, "\x01\x01\x11\0\xff\xda", 6);
    return f;
}

TEST(a_files_design_size_is_exact_at_72_36_and_18_dpi_for_every_side_up_to_8192_pixels) {
    static const struct {
        int dpi, times;
    } made[] = {{72, 1}, {36, 2}, {18, 4}};
    for (size_t i = 0; i < sizeof made / sizeof *made; i++) {
        uint32_t metre = a_metre(made[i].dpi), inch = (uint32_t)made[i].dpi;
        for (int32_t side = 1; side <= 8192; side++) {
            cog_size size = {side, 8193 - side};
            file files[] = {png(size, metre, metre, 1), jpeg(size, inch, inch, 1)};
            for (int j = 0; j < 2; j++)
                CHECK_SIZE(size.w * made[i].times, size.h * made[i].times, design_size_of(&files[j]));
        }
    }
}

TEST(each_side_of_a_file_is_by_its_own_dpi_so_an_odd_side_halved_is_exact) {
    // 51 pixels of 101, and 30 of 60.
    file f = png((cog_size){51, 30}, a_metre(51 * 72 / 101.0), a_metre(36), 1);
    CHECK_SIZE(101, 60, design_size_of(&f));
    f = png((cog_size){30, 51}, a_metre(36), a_metre(51 * 72 / 101.0), 1);
    CHECK_SIZE(60, 101, design_size_of(&f));
    f = jpeg((cog_size){50, 50}, 36, 144, 1);
    CHECK_SIZE(100, 25, design_size_of(&f));
    // 100 dots a centimetre, 254 an inch.
    f = jpeg((cog_size){254, 508}, 100, 50, 2);
    CHECK_SIZE(72, 288, design_size_of(&f));
    // Never less than a pixel.
    f = png((cog_size){1, 100}, a_metre(300), a_metre(300), 1);
    CHECK_SIZE(1, 24, design_size_of(&f));
}

TEST(a_file_that_gives_no_dpi_or_only_its_pixels_aspect_counts_as_72) {
    const file files[] = {png((cog_size){51, 30}, 0, 0, 0), png((cog_size){51, 30}, 2, 1, 0),
                          jpeg((cog_size){51, 30}, 0, 0, 0), jpeg((cog_size){51, 30}, 2, 1, 0)};
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) CHECK_SIZE(51, 30, design_size_of(&files[i]));
    // Whole files, a tool's own JPEG among them.
    CHECK_SIZE(4, 2, gfx_api->image_get_design_size(COG_BYTES(grey_4x2_png)));
    CHECK_SIZE(16, 16, gfx_api->image_get_design_size(COG_BYTES(quadrants_jpg)));
}

TEST(bytes_of_neither_format_or_cut_short_have_no_design_size_silently) {
    CHECK_SIZE(0, 0, gfx_api->image_get_design_size(COG_BYTES(dot_webp)));
    CHECK_SIZE(0, 0, gfx_api->image_get_design_size(COG_BYTES(quadrants_bc7_ktx2)));
    CHECK_SIZE(0, 0, gfx_api->image_get_design_size((cog_bytes){}));
    CHECK_SIZE(0, 0, gfx_api->image_get_design_size((cog_bytes){nullptr, 100}));
    // Cut anywhere, each is read no further than its end, copied so that a read past it is caught, and gives its size
    // only once that is whole.
    const file files[] = {png((cog_size){51, 30}, a_metre(36), a_metre(36), 1), jpeg((cog_size){51, 30}, 36, 36, 1)};
    for (size_t i = 0; i < 2; i++) {
        bool found = false;
        for (size_t size = 1; size <= files[i].size; size++) {
            uint8_t *cut = memcpy(core_api->alloc(size), files[i].bytes, size);
            cog_size design = gfx_api->image_get_design_size((cog_bytes){cut, size});
            core_api->free(cut);
            CHECK(!design.w == !design.h);
            CHECK(!found || design.w);
            found = design.w;
        }
        CHECK(found);
    }
}
