// The land of the benchmark, made in code (bench.h): 4 x 4 km with a height every metre, 35 to 585 m high, of hills,
// ridges and cliffs, a tenth of it steeper than 45 degrees, and a splat point every 2 m. It is the land that the
// research timed (https://github.com/dvoyni/cog/issues/2335), so that its figures may be set beside these.

#include "bench.h"

#include <math.h>
#include <string.h>

enum { LAND_POINTS = LAND_SQUARES + 1, SPLAT_STEP = 2, SPLAT_SQUARES = LAND_SQUARES / SPLAT_STEP,
       SPLAT_POINTS = SPLAT_SQUARES + 1, PICTURE_SIDE = 1024, HOLE_COUNT = 400 };

static const size_t splat_map_size = (size_t)SPLAT_POINTS * SPLAT_POINTS * 4;
static const float highest = 655.35f; // so that a whole number is a centimetre

static uint16_t *heights, *heights_with_holes;
static uint8_t *splat_maps_of_4, *splat_maps_of_8; // of 4 grounds, one, and of 8, one after another

// ---- noise

static uint32_t hash_corner(int x, int y, uint32_t seed) {
    uint32_t hash = (uint32_t)x * 0x8da6b343u ^ (uint32_t)y * 0xd8163841u ^ seed * 0xcb1ab31fu;
    hash ^= hash >> 13;
    hash *= 0x5bd1e995u;
    return hash ^ hash >> 15;
}

static int wrap(int corner, int period) {
    return period ? (corner % period + period) % period : corner;
}

// What the slope of the corner at x, y gives at a place across and down from it.
static float get_corner_part(int x, int y, uint32_t seed, int period, float across, float down) {
    static const float slopes[8][2] = {{1, 0},           {-1, 0},           {0, 1},            {0, -1},
                                       {.7071f, .7071f}, {-.7071f, .7071f}, {.7071f, -.7071f}, {-.7071f, -.7071f}};
    const float *slope = slopes[hash_corner(wrap(x, period), wrap(y, period), seed) & 7];
    return slope[0] * across + slope[1] * down;
}

static float ease(float t) {
    return t * t * t * (t * (t * 6 - 15) + 10);
}

// Noise, -0.7 to 0.7 or so, that repeats every period along both x and y; 0 = never.
static float noise_get(float x, float y, uint32_t seed, int period) {
    const float left = floorf(x), top = floorf(y);
    const int i = (int)left, j = (int)top;
    const float across = x - left, down = y - top, a = ease(across), b = ease(down);
    const float above = cog_lerp(get_corner_part(i, j, seed, period, across, down),
                                 get_corner_part(i + 1, j, seed, period, across - 1, down), a);
    const float below = cog_lerp(get_corner_part(i, j + 1, seed, period, across, down - 1),
                                 get_corner_part(i + 1, j + 1, seed, period, across - 1, down - 1), a);
    return cog_lerp(above, below, b);
}

float noise_get_sum(float x, float y, int octaves, uint32_t seed, int period) {
    float sum = 0, part = 1;
    for (int octave = 0; octave < octaves; octave++) {
        sum += part * noise_get(x, y, seed + (uint32_t)octave, period);
        x *= 2, y *= 2, period *= 2, part *= .5f;
    }
    return sum;
}

// ---- heights

static float smooth(float from, float to, float value) {
    const float t = cog_clamp((value - from) / (to - from), 0, 1);
    return t * t * (3 - 2 * t);
}

static float make_height(float x, float z) {
    float height = 230 + 330 * noise_get_sum(x / 1500, z / 1500, 4, 1, 0);
    const float ridge = 1 - fabsf(noise_get_sum(x / 1000, z / 1000, 3, 20, 0)) * 1.6f;
    height += 170 * ridge * ridge * ridge * smooth(-.1f, .4f, noise_get(x / 1900, z / 1900, 40, 0));
    // Where there are cliffs the land is in steps of 42 m, most of whose rise is in a fifth of their width.
    const float cliffs = smooth(0, .2f, noise_get(x / 700 + 9, z / 700, 50, 0));
    const float steps = (height + 8 * noise_get_sum(x / 90, z / 90, 3, 60, 0)) / 42, step = floorf(steps);
    height += ((step + smooth(.4f, .6f, steps - step)) * 42 - height) * cliffs;
    height += 7 * noise_get_sum(x / 70, z / 70, 6, 70, 0);
    return cog_clamp(height, 0, 650);
}

static bool make_height_row(void *, uint32_t z) {
    for (uint32_t x = 0; x < LAND_POINTS; x++)
        heights[z * LAND_POINTS + x] = (uint16_t)(make_height((float)x, (float)z) * 100 + .5f);
    return true;
}

static uint16_t *find_height(int x, int z) {
    x = x < 0 ? 0 : x > LAND_SQUARES ? LAND_SQUARES : x;
    z = z < 0 ? 0 : z > LAND_SQUARES ? LAND_SQUARES : z;
    return &heights[z * LAND_POINTS + x];
}

float land_get_height(int x, int z) {
    return (float)*find_height(x, z) / 100;
}

// 400 round holes, 4 to 12 m in radius, all over the land.
static void cut_holes(void) {
    const size_t size = (size_t)LAND_POINTS * LAND_POINTS * sizeof *heights;
    heights_with_holes = core_api->alloc(size);
    memcpy(heights_with_holes, heights, size);
    for (int i = 0; i < HOLE_COUNT; i++) {
        const int middle_x = (int)(hash_corner(i, 1, 7) % LAND_SQUARES);
        const int middle_z = (int)(hash_corner(i, 2, 7) % LAND_SQUARES), radius = 4 + (int)(hash_corner(i, 3, 7) % 9);
        for (int z = middle_z - radius; z <= middle_z + radius; z++)
            for (int x = middle_x - radius; x <= middle_x + radius; x++)
                if (x >= 0 && z >= 0 && x <= LAND_SQUARES && z <= LAND_SQUARES &&
                    (x - middle_x) * (x - middle_x) + (z - middle_z) * (z - middle_z) <= radius * radius)
                    heights_with_holes[z * LAND_POINTS + x] = UINT16_MAX;
    }
}

// ---- paint

const float ground_colors[GROUND_COUNT][3] = {
    {.30f, .42f, .14f}, {.45f, .36f, .22f}, {.62f, .55f, .38f}, {.42f, .40f, .38f},
    {.22f, .35f, .12f}, {.50f, .48f, .30f}, {.35f, .27f, .18f}, {.50f, .45f, .42f},
    {.38f, .50f, .20f}, {.70f, .66f, .55f}, {.28f, .30f, .20f}, {.55f, .42f, .30f}};

// How strongly each of ground_count grounds asks for the point at x, z, in metres: patches of each some 100 m wide, and
// rock, the last quarter of them, where it is steep.
static void score_grounds(int x, int z, uint32_t ground_count, float *scores) {
    const float slope_x = (land_get_height(x + 1, z) - land_get_height(x - 1, z)) / 2;
    const float slope_z = (land_get_height(x, z + 1) - land_get_height(x, z - 1)) / 2;
    const float steep = smooth(.75f, 1.05f, sqrtf(slope_x * slope_x + slope_z * slope_z));
    for (uint32_t ground = 0; ground < ground_count; ground++) {
        const bool is_rock = ground >= ground_count - ground_count / 4;
        scores[ground] = noise_get((float)x / 110 + (float)ground * 17, (float)z / 110, 100 + ground, 0) +
                         .35f * noise_get((float)x / 13, (float)z / 13 + (float)ground * 31, 200 + ground, 0) +
                         (is_rock ? steep * 3 - 1.5f : 0);
    }
}

// The strongest ground has a point nearly alone, but for a few metres where another is nearly as strong.
static void paint_point(int x, int z, uint32_t ground_count, uint8_t *maps) {
    float scores[8], strongest = -INFINITY, sum = 0;
    score_grounds(x * SPLAT_STEP, z * SPLAT_STEP, ground_count, scores);
    for (uint32_t i = 0; i < ground_count; i++) strongest = fmaxf(strongest, scores[i]);
    for (uint32_t i = 0; i < ground_count; i++) sum += scores[i] = fmaxf(scores[i] - (strongest - .1f), 0);
    for (uint32_t i = 0; i < ground_count; i++) {
        const size_t point = (size_t)(i / 4 * SPLAT_POINTS + (uint32_t)z) * SPLAT_POINTS + (size_t)x;
        maps[point * 4 + i % 4] = (uint8_t)(scores[i] / sum * 255 + .5f);
    }
}

static bool paint_row(void *, uint32_t z) {
    for (int x = 0; x < SPLAT_POINTS; x++) {
        paint_point(x, (int)z, 4, splat_maps_of_4);
        paint_point(x, (int)z, 8, splat_maps_of_8);
    }
    return true;
}

void run_items(cog_job_fn run, void *payload, uint32_t count) {
    const cog_job job = core_api->job_run(run, payload, count, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
}

void create_land(void) {
    if (heights) return;
    heights = core_api->alloc((size_t)LAND_POINTS * LAND_POINTS * sizeof *heights);
    splat_maps_of_4 = core_api->alloc(splat_map_size);
    splat_maps_of_8 = core_api->alloc(splat_map_size * 2);
    run_items(make_height_row, NULL, LAND_POINTS);
    run_items(paint_row, NULL, SPLAT_POINTS);
    cut_holes();
}

// ---- terrains

// The points of side by side, each of size bytes, whose first is first_x, first_z of a map of map_side.
static void *copy_part(const void *map, uint32_t map_side, uint32_t first_x, uint32_t first_z, uint32_t side,
                       size_t size) {
    uint8_t *part = core_api->alloc((size_t)side * side * size);
    for (uint32_t z = 0; z < side; z++)
        memcpy(part + (size_t)z * side * size,
               (const uint8_t *)map + ((size_t)(first_z + z) * map_side + first_x) * size, side * size);
    return part;
}

cog_terrain create_terrain(const land_look *look, uint32_t x, uint32_t z, cog_gfx_texture picture, double *cutting) {
    const double began = core_api->get_time();
    const uint32_t squares = LAND_SQUARES / look->terrains, splat_squares = SPLAT_SQUARES / look->terrains;
    const bool has_holes = look->hole_step && x % look->hole_step == 0 && z % look->hole_step == 0;
    uint16_t *own_heights = copy_part(has_holes ? heights_with_holes : heights, LAND_POINTS, x * squares,
                                      z * squares, squares + 1, sizeof *heights);
    uint8_t *own_maps[2] = {0};
    for (uint32_t i = 0; i < look->ground_count / 4; i++)
        own_maps[i] = copy_part(look->ground_count == 4 ? splat_maps_of_4 : splat_maps_of_8 + i * splat_map_size,
                                SPLAT_POINTS, x * splat_squares, z * splat_squares, splat_squares + 1, 4);
    *cutting += core_api->get_time() - began;
    const cog_terrain terrain = terrain_api->create(
        core_api->new_resource_id(),
        &(cog_terrain_desc){.squares = squares, .grid_step = 1, .lowest = 0, .highest = highest, .heights = own_heights,
                            .holes = has_holes, .splat_points = splat_squares + 1,
                            .splat_maps = {own_maps[0], own_maps[1]}, .color_picture = picture});
    core_api->free(own_heights);
    for (uint32_t i = 0; i < 2; i++) core_api->free(own_maps[i]);
    return terrain;
}

cog_gfx_texture create_land_picture(void) {
    uint8_t *pixels = core_api->alloc((size_t)PICTURE_SIDE * PICTURE_SIDE * 4);
    for (int y = 0; y < PICTURE_SIDE; y++) {
        for (int x = 0; x < PICTURE_SIDE; x++) {
            const int splat_x = x * SPLAT_SQUARES / (PICTURE_SIDE - 1);
            const int splat_z = y * SPLAT_SQUARES / (PICTURE_SIDE - 1);
            const uint8_t *weights = &splat_maps_of_4[(splat_z * SPLAT_POINTS + splat_x) * 4];
            uint8_t *pixel = &pixels[(y * PICTURE_SIDE + x) * 4];
            for (int channel = 0; channel < 3; channel++) {
                float color = 0;
                for (int ground = 0; ground < 4; ground++)
                    color += (float)weights[ground] / 255 * ground_colors[ground][channel];
                pixel[channel] = (uint8_t)(sqrtf(cog_clamp(color, 0, 1)) * 255);
            }
            pixel[3] = 255;
        }
    }
    const cog_gfx_texture picture = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {PICTURE_SIDE, PICTURE_SIDE},
                                .mips = COG_GFX_ALL_MIPS,
                                .data = {pixels, (size_t)PICTURE_SIDE * PICTURE_SIDE * 4}});
    gfx_api->texture_generate_mips(picture);
    core_api->free(pixels);
    return picture;
}
