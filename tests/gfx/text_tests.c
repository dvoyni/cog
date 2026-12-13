// Measuring one line of text (api.md, Fonts; architecture.md, Graphics, Fonts): the sum of its glyphs' advances and
// the font's line height, times the style's size, exact at once from a background job's item, through the font's
// metrics alone; and font 0's size, {0, 0}.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"
#include "test.h"

static const char hello[] = "Hello";
static const cog_gfx_text_style size_32 = {.size = 32};

// What a background job's item measured, and whether it ran as one.
static struct {
    cog_vec2 size;
    bool in_background;
} measured;

static bool measure_in_background(void *, uint32_t) {
    measured.in_background = cog_job_in_background_item();
    measured.size = cog_gfx_font_measure_text(cog_gfx_font_get("cog:fonts/default"), hello, &size_32);
    return true;
}

TEST(hello_measured_from_a_background_job_is_its_five_advances_by_the_line_height_times_its_size) {
    cog_job job = cog_job_run(measure_in_background, nullptr, 1, COG_JOB_BACKGROUND);
    cog_job_wait(job);
    cog_job_release(job);
    CHECK(measured.in_background);
    cog_gfx_font font = cog_gfx_font_get("cog:fonts/default");
    const cog_gfx_face *face = cog_gfx_font_get_face(font).face;
    float advances = 0;
    for (const char *c = hello; *c; c++) {
        float advance = cog_gfx_face_advance(face, cog_gfx_face_glyph_index(face, (uint32_t)*c));
        CHECK(advance > 0);
        advances += advance;
    }
    CHECK_EQ_FLOAT(advances * 32, measured.size.x, 1e-4);
    CHECK_EQ_FLOAT(cog_gfx_font_get_metrics(font).line_height * 32, measured.size.y, 1e-4);
}

TEST(measuring_with_font_0_gives_0_by_0_silently) {
    cog_vec2 size = cog_gfx_font_measure_text((cog_gfx_font){}, hello, &size_32);
    CHECK_EQ_FLOAT(0, size.x, 0);
    CHECK_EQ_FLOAT(0, size.y, 0);
}
