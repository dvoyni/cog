// Design sizes (api.md, Atlases; architecture.md, Graphics, Atlases), with no adapter: a sprite's, its image's own
// pixels times its scale, beside those pixels, which its updates take; the scales every insert refuses, and the design
// sizes too large for a sprite.

#include "cog.h"
#include "gfx/images.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

static cog_gfx_atlas make_atlas(void) {
    return gfx_api->atlas_create(core_api->new_resource_id(),
                                 &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
}

static const uint8_t pixels[5 * 3 * 4];

static cog_gfx_sprite insert_scaled(cog_gfx_atlas atlas, float scale) {
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){5, 3},
                                 &(cog_gfx_sprite_desc){.scale = scale});
}

TEST(a_sprites_design_size_is_its_images_pixels_times_its_scale_in_whole_pixels_at_least_1) {
    static const struct {
        float scale;
        cog_size design;
    } scaled[] = {{0, {5, 3}}, {1, {5, 3}}, {2, {10, 6}}, {0.5f, {3, 2}}, {0.01f, {1, 1}}, {13107, {65535, 39321}}};
    cog_gfx_atlas atlas = make_atlas();
    for (size_t i = 0; i < sizeof scaled / sizeof *scaled; i++) {
        cog_gfx_sprite sprite = insert_scaled(atlas, scaled[i].scale);
        const cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
        CHECK_EQ_INT(scaled[i].design.w, info.design_size.w);
        CHECK_EQ_INT(scaled[i].design.h, info.design_size.h);
        // Its place is its image's, and its updates take its image's pixels.
        CHECK(info.size.w == 5 && info.size.h == 3);
        CHECK_EQ_FLOAT(5.0f / 64, info.uv.w, 0);
        gfx_api->sprite_update(sprite, COG_BYTES(pixels));
    }
    gfx_api->atlas_destroy(atlas);
}

static void *no_pixels(void *, const uint8_t *, cog_size, cog_size *) {
    return nullptr;
}

TEST(a_scale_below_0_or_not_finite_fails_every_insert_and_so_does_a_design_size_above_65535_a_side) {
    static const struct {
        float scale;
        const char *why;
    } refused[] = {{-1, "desc->scale -1 is below 0 or not finite"}, {INFINITY, "desc->scale inf is below 0 or not finite"},
                   {NAN, "nan is below 0 or not finite"}};
    EXPECT_ERROR("gfx_api->atlas_insert: desc->scale ");
    EXPECT_ERROR("gfx_api->atlas_insert_image: desc->scale ");
    EXPECT_ERROR("gfx_api->atlas_insert_image_transformed: desc->scale ");
    EXPECT_ERROR("gfx_api->atlas_insert: its scale of 13108 gives {5, 3} the design size {65540, 39324}, a side above 65535");
    cog_gfx_atlas atlas = make_atlas();
    for (size_t i = 0; i < sizeof refused / sizeof *refused; i++) {
        const cog_gfx_sprite_desc desc = {.scale = refused[i].scale};
        cog_resource res = core_api->new_resource_id();
        CHECK_EQ_UINT(0, insert_scaled(atlas, refused[i].scale).id);
        CHECK(strstr(core_api->get_last_error(), refused[i].why));
        CHECK_EQ_UINT(0, gfx_api->atlas_insert_image(res, atlas, COG_BYTES(rgba_png), &desc).id);
        CHECK(strstr(core_api->get_last_error(), refused[i].why));
        CHECK_EQ_UINT(0, gfx_api->atlas_insert_image_transformed(res, atlas, COG_BYTES(rgba_png), no_pixels, nullptr,
                                                                 &desc).id);
        CHECK(strstr(core_api->get_last_error(), refused[i].why));
    }
    CHECK_EQ_UINT(0, insert_scaled(atlas, 13108).id);
    gfx_api->atlas_destroy(atlas);
}
