// An image's SDF, gfx_api->image_make_sdf (api.md, Atlases; architecture.md, Graphics, Atlases), with no adapter: its
// size and its bytes against the true distance to a rectangle's edge, inside its image, touching its image's edges and
// at an odd size; a faint haze that makes no edge; an image wholly clear and one wholly opaque; and what it refuses.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// The pixels of a side of the largest image here.
constexpr int32_t longest_side = 32;

// An image of size, its alpha inside's in rect, in its pixels, and outside's elsewhere.
typedef struct picture {
    cog_size size;
    struct {
        int32_t left, top, right, bottom;
    } rect;
    uint8_t inside, outside;
} picture;

// The picture's SDF, the caller's to free, and its size.
static uint8_t *make_sdf(picture p, float spread, cog_size *field) {
    // Bright where clear, so a field of anything but alpha shows.
    static uint8_t rgba[longest_side * longest_side * 4];
    memset(rgba, 200, sizeof rgba);
    for (int32_t y = 0; y < p.size.h; y++)
        for (int32_t x = 0; x < p.size.w; x++) {
            bool inside = x >= p.rect.left && x < p.rect.right && y >= p.rect.top && y < p.rect.bottom;
            rgba[(y * p.size.w + x) * 4 + 3] = inside ? p.inside : p.outside;
        }
    return gfx_api->image_make_sdf(&spread, rgba, p.size, field);
}

// How far (x, y) is outside the picture's rectangle, negative inside it.
static float get_distance(picture p, float x, float y) {
    float beside = fmaxf((float)p.rect.left - x, x - (float)p.rect.right);
    float above = fmaxf((float)p.rect.top - y, y - (float)p.rect.bottom);
    return hypotf(fmaxf(beside, 0), fmaxf(above, 0)) + fminf(fmaxf(beside, above), 0);
}

// Checks the picture's SDF of spread, whose reach past the image is reach pixels, against the true distances.
static void check_distances(picture p, float spread, int32_t reach) {
    cog_size field = {};
    uint8_t *sdf = make_sdf(p, spread, &field);
    CHECK(sdf);
    CHECK_EQ_INT((p.size.w + 1) / 2 + reach, field.w);
    CHECK_EQ_INT((p.size.h + 1) / 2 + reach, field.h);
    for (int32_t y = 0; y < field.h; y++) {
        for (int32_t x = 0; x < field.w; x++) {
            // The field's pixel covers 2 by 2 of the image's, the image's first pixel lying reach pixels in.
            float at_x = (float)(2 * x + 1 - reach), at_y = (float)(2 * y + 1 - reach);
            float distance = get_distance(p, at_x, at_y);
            float expected = fminf(fmaxf(128 - distance * 128 / spread, 0), 255);
            // Exact but for rounding beside a straight edge; about a corner, and inside, where one side's edge gives way
            // to the next's, the raster's steps are up to 0.4 pixels off.
            bool beside_corner = (at_x < (float)p.rect.left + 1 || at_x > (float)p.rect.right - 1) &&
                                 (at_y < (float)p.rect.top + 1 || at_y > (float)p.rect.bottom - 1);
            float tolerance = beside_corner || distance < 0 ? 0.4f * 128 / spread + 0.5f : 0.51f;
            float is = sdf[y * field.w + x];
            if (fabsf(is - expected) <= tolerance) continue;
            char message[128];
            snprintf(message, sizeof message, "(%d, %d) is %g, not %g", x, y, (double)is, (double)expected);
            CHECK(test_check(false, __FILE__, __LINE__, message));
        }
    }
    core_api->free(sdf);
}

TEST(an_images_sdf_is_half_its_size_and_the_spread_larger_and_gives_the_distance_to_its_alphas_edge) {
    check_distances((picture){{24, 16}, {6, 4, 18, 12}, 255, 0}, 8, 8);
}

TEST(an_images_sdf_reaches_the_spread_past_art_that_touches_every_side_of_its_image) {
    check_distances((picture){{16, 12}, {0, 0, 16, 12}, 255, 0}, 6, 6);
}

TEST(an_odd_images_sdf_and_one_of_a_spread_between_whole_pixels_round_up_and_give_the_same_distances) {
    check_distances((picture){{15, 9}, {0, 0, 15, 9}, 255, 0}, 4, 4);
    check_distances((picture){{7, 5}, {2, 1, 7, 5}, 255, 0}, 2.5f, 3);
    check_distances((picture){{1, 1}, {0, 0, 1, 1}, 255, 0}, 3, 3);
}

TEST(an_alpha_below_half_makes_no_edge_in_an_images_sdf_and_one_from_half_up_is_inside) {
    cog_size sharp_size, hazy_size;
    picture p = {{24, 16}, {6, 4, 18, 12}, 255, 0};
    uint8_t *sharp = make_sdf(p, 8, &sharp_size);
    p.inside = 128, p.outside = 127;
    uint8_t *hazy = make_sdf(p, 8, &hazy_size);
    CHECK(sharp && hazy);
    CHECK_EQ_INT(sharp_size.w, hazy_size.w);
    CHECK_EQ_INT(sharp_size.h, hazy_size.h);
    CHECK(!memcmp(sharp, hazy, (size_t)sharp_size.w * (size_t)sharp_size.h));
    core_api->free(sharp);
    core_api->free(hazy);
}

TEST(a_clear_images_sdf_is_all_the_spread_outside) {
    cog_size field;
    uint8_t *sdf = make_sdf((picture){{8, 6}, {0, 0, 0, 0}, 255, 0}, 4, &field);
    CHECK(sdf);
    CHECK_EQ_INT(8, field.w);
    CHECK_EQ_INT(7, field.h);
    for (int32_t i = 0; i < field.w * field.h; i++) CHECK_EQ_INT(0, sdf[i]);
    core_api->free(sdf);
}

TEST(an_images_sdf_of_a_spread_not_above_0_or_past_any_page_or_of_nothing_is_null_with_why) {
    static const struct {
        float spread;
        const char *why;
    } refused[] = {
        {0, "gfx_api->image_make_sdf: the spread is 0, not above 0"},
        {-2, "gfx_api->image_make_sdf: the spread is -2, not above 0"},
        {INFINITY, "gfx_api->image_make_sdf: a spread of inf makes {4, 4} a field larger than an atlas's largest page, "
                   "8192"},
        {8191, "gfx_api->image_make_sdf: a spread of 8191 makes {4, 4} a field larger than an atlas's largest page, "
               "8192"},
    };
    cog_size field;
    picture p = {{4, 4}, {0, 0, 4, 4}, 255, 0};
    for (size_t i = 0; i < sizeof refused / sizeof *refused; i++) {
        EXPECT_ERROR(refused[i].why);
        CHECK(!make_sdf(p, refused[i].spread, &field));
        CHECK_EQ_STR(refused[i].why, core_api->get_last_error());
    }
    // A NaN prints its sign as the system's C library has it.
    EXPECT_ERROR("gfx_api->image_make_sdf: the spread is ");
    CHECK(!make_sdf(p, NAN, &field));
    static const uint8_t pixel[4] = {};
    float spread = 4;
    EXPECT_ERROR("gfx_api->image_make_sdf: payload is NULL");
    CHECK(!gfx_api->image_make_sdf(nullptr, pixel, (cog_size){1, 1}, &field));
    EXPECT_ERROR("gfx_api->image_make_sdf: rgba is NULL");
    CHECK(!gfx_api->image_make_sdf(&spread, nullptr, (cog_size){1, 1}, &field));
    EXPECT_ERROR("gfx_api->image_make_sdf: {0, 1}: a side is 0 or less");
    CHECK(!gfx_api->image_make_sdf(&spread, pixel, (cog_size){0, 1}, &field));
}
