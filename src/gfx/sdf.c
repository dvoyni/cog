// SDFs from a coverage raster at twice their size (architecture.md, Graphics, Fonts; gfx.h, Fonts): the raster is
// thresholded at half, and the exact Euclidean distance transform of Felzenszwalb and Huttenlocher, "Distance
// Transforms of Sampled Functions" (Theory of Computing, 2012), run twice, gives each pixel its distance to the nearest
// pixel of the other side. The edge lies half a pixel from the centres of the pixels on each side of it, and each SDF
// pixel averages the 4 raster pixels it covers. The fonts research (#1429) measured this at 0.11 SDF pixels from the
// analytic field on average, right for CFF outlines and overlapping contours alike, as Mapbox's TinySDF builds its
// fields from a canvas's raster.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>

// The squared distance of a pixel no seed reaches: far beyond any raster, finite so the transform's differences of it
// stay numbers.
constexpr double unreached = 1e20;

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
// distance to the nearest seed: down each column, then along each row.
static void transform(double *grid, int32_t width, int32_t height, line *l) {
    for (int32_t x = 0; x < width; x++) {
        for (int32_t y = 0; y < height; y++) l->f[y] = grid[y * width + x];
        transform_line(l, height);
        for (int32_t y = 0; y < height; y++) grid[y * width + x] = l->d[y];
    }
    for (int32_t y = 0; y < height; y++) {
        double *row = grid + (size_t)y * (size_t)width;
        for (int32_t x = 0; x < width; x++) l->f[x] = row[x];
        transform_line(l, width);
        for (int32_t x = 0; x < width; x++) row[x] = l->d[x];
    }
}

void cog_gfx_sdf_from_coverage(const uint8_t *coverage, cog_size size, float spread, uint8_t *sdf) {
    int32_t width = 2 * size.w, height = 2 * size.h, longest = width > height ? width : height;
    size_t count = (size_t)width * (size_t)height;
    // Squared distances to the nearest inside pixel, and to the nearest outside one.
    double *to_inside = core_api->alloc(count * sizeof *to_inside), *to_outside = core_api->alloc(count * sizeof *to_outside);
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
                sum += to_inside[at] ? sqrt(to_inside[at]) - 0.5 : 0.5 - sqrt(to_outside[at]);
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
