// SDFs from a coverage raster at twice their size (architecture.md, Graphics, Atlases and Fonts; base.h, Fonts), a
// glyph's, or an image's alpha with room around it for its spread: the raster is thresholded at half, and the exact
// Euclidean distance transform of Felzenszwalb and Huttenlocher, "Distance Transforms of Sampled Functions" (Theory of
// Computing, 2012), run twice, gives each pixel its distance to the nearest pixel of the other side. The edge lies half
// a pixel from the centres of the pixels on each side of it, and each SDF pixel averages the 4 raster pixels it covers.
// The fonts research (#1429) measured this at 0.11 SDF pixels from the analytic field on average, right for CFF
// outlines and overlapping contours alike, as Mapbox's TinySDF builds its fields from a canvas's raster.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"
#include "platform/api.h"

#include <inttypes.h>
#include <math.h>

// The squared distance of a pixel no seed reaches: far beyond any raster, finite so the transform's differences of it
// stay numbers.
constexpr float unreached = 1e20f;

// Scratch for a line of n values: the function, its transform, the parabolas' vertices and their boundaries.
typedef struct line {
    double *f, *d, *z;
    int32_t *v;
} line;

// d[q] = min over p of (q - p)² + f[p], for q from 0 below n: the lower envelope of the parabolas rooted at each p.
static void transform_line(line *l, int32_t n) {
    const double *f = l->f;
    double *z = l->z;
    int32_t *v = l->v, k = 0;
    v[0] = 0;
    z[0] = -HUGE_VAL;
    z[1] = HUGE_VAL;
    for (int32_t q = 1; q < n; q++) {
        double s;
        // z[0] is minus infinity, so k never falls below 0.
        for (;;) {
            int32_t p = v[k];
            s = (f[q] + (double)q * q - f[p] - (double)p * p) / (2.0 * (q - p));
            if (s > z[k]) break;
            k--;
        }
        k++;
        v[k] = q;
        z[k] = s;
        z[k + 1] = HUGE_VAL;
    }
    k = 0;
    for (int32_t q = 0; q < n; q++) {
        while (z[k + 1] < q) k++;
        double offset = q - v[k];
        l->d[q] = offset * offset + f[v[k]];
    }
}

// Replaces each of grid's squared distances, width by height, 0 at a seed and unreached elsewhere, by the squared
// distance to the nearest seed: down each column, then along each row. The grid is of floats, half a double's memory,
// which hold a squared distance, a whole number, exactly up to 4096 pixels.
static void transform(float *grid, int32_t width, int32_t height, line *l) {
    for (int32_t x = 0; x < width; x++) {
        for (int32_t y = 0; y < height; y++) l->f[y] = grid[y * width + x];
        transform_line(l, height);
        for (int32_t y = 0; y < height; y++) grid[y * width + x] = (float)l->d[y];
    }
    for (int32_t y = 0; y < height; y++) {
        float *row = grid + (size_t)y * (size_t)width;
        for (int32_t x = 0; x < width; x++) l->f[x] = row[x];
        transform_line(l, width);
        for (int32_t x = 0; x < width; x++) row[x] = (float)l->d[x];
    }
}

void cog_gfx_sdf_from_coverage(const uint8_t *coverage, cog_size size, float spread, uint8_t *sdf) {
    int32_t width = 2 * size.w, height = 2 * size.h, longest = width > height ? width : height;
    size_t count = (size_t)width * (size_t)height;
    // Squared distances to the nearest inside pixel, and to the nearest outside one.
    float *to_inside = core_api->alloc(count * sizeof *to_inside);
    float *to_outside = core_api->alloc(count * sizeof *to_outside);
    for (size_t i = 0; i < count; i++) {
        bool inside = coverage[i] >= 128;
        to_inside[i] = inside ? 0 : unreached;
        to_outside[i] = inside ? unreached : 0;
    }
    line l = {.f = core_api->alloc((size_t)longest * sizeof *l.f),
              .d = core_api->alloc((size_t)longest * sizeof *l.d),
              .z = core_api->alloc(((size_t)longest + 1) * sizeof *l.z),
              .v = core_api->alloc((size_t)longest * sizeof *l.v)};
    transform(to_inside, width, height, &l);
    transform(to_outside, width, height, &l);
    // A raster pixel's signed distance to the edge, positive outside, is half a pixel less than to the nearest pixel
    // of the other side; an SDF pixel's is the mean of its 4, in its own pixels, half the raster's.
    double scale = cog_gfx_sdf_edge / (double)spread;
    for (int32_t y = 0; y < size.h; y++) {
        for (int32_t x = 0; x < size.w; x++) {
            double sum = 0;
            for (int32_t i = 0; i < 4; i++) {
                size_t at = (size_t)(2 * y + i / 2) * (size_t)width + (size_t)(2 * x + i % 2);
                sum += to_inside[at] > 0 ? sqrt((double)to_inside[at]) - 0.5 : 0.5 - sqrt((double)to_outside[at]);
            }
            double value = cog_gfx_sdf_edge - sum / 8 * scale;
            sdf[y * size.w + x] = (uint8_t)(value <= 0 ? 0 : value >= 255 ? 255 : value + 0.5);
        }
    }
    core_api->free(l.f);
    core_api->free(l.d);
    core_api->free(l.z);
    core_api->free(l.v);
    core_api->free(to_inside);
    core_api->free(to_outside);
}

void *gfx_image_make_sdf(void *payload, const uint8_t *rgba, cog_size size, cog_size *out_size) {
    static const char call[] = "gfx_api->image_make_sdf";
    const char *missing = !payload ? "payload" : !rgba ? "rgba" : !out_size ? "out_size" : nullptr;
    if (missing) {
        core_api->fail_at_call(call, "%s is NULL", missing);
        return nullptr;
    }
    if (!platform_api->size_ok(call, size)) return nullptr;
    float spread = *(const float *)payload;
    if (!(spread > 0)) {
        core_api->fail_at_call(call, "the spread is %g, not above 0", (double)spread);
        return nullptr;
    }
    // A field's pixel covers 2 by 2 of the image's, so reach image pixels both before and after the image are reach of
    // the field's. Counted as doubles, since a spread may be any number.
    double reach = ceil((double)spread), width = reach + ceil(size.w / 2.0), height = reach + ceil(size.h / 2.0);
    if (width > cog_gfx_max_page_size || height > cog_gfx_max_page_size) {
        core_api->fail_at_call(call,
                               "a spread of %g makes {%" PRId32 ", %" PRId32
                               "} a field larger than an atlas's largest page, %" PRIu32,
                               (double)spread, size.w, size.h, cog_gfx_max_page_size);
        return nullptr;
    }
    cog_size field = {(int32_t)width, (int32_t)height};
    // The image's alpha, clear past its sides: an odd side leaves its last pixel's half of the field's clear too.
    int32_t padding = (int32_t)reach, raster_width = 2 * field.w;
    uint8_t *coverage = core_api->alloc_zero((size_t)raster_width * (size_t)(2 * field.h));
    for (int32_t y = 0; y < size.h; y++) {
        const uint8_t *from = rgba + (size_t)y * (size_t)size.w * 4;
        uint8_t *to = coverage + (size_t)(y + padding) * (size_t)raster_width + padding;
        for (int32_t x = 0; x < size.w; x++) to[x] = from[x * 4 + 3];
    }
    uint8_t *sdf = core_api->alloc((size_t)field.w * (size_t)field.h);
    cog_gfx_sdf_from_coverage(coverage, field, spread / 2, sdf);
    core_api->free(coverage);
    *out_size = field;
    return sdf;
}
