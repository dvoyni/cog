// PROTOTYPE: the land of bench/terrain/, 4 x 4 km of hills, ridges and cliffs, painted with the terrain example's first
// four grounds: 0 grass, 1 rock, 2 sand, 3 gravel. A height every 2 m, a splat point every 4.
#include "land.h"
#include <math.h>
enum { SQUARES = 2048, POINTS = SQUARES + 1, SPLATS = SQUARES / 2 + 1 };
static uint16_t *heights; static uint8_t *splats;
static uint32_t hash(int x, int y, uint32_t seed) { uint32_t h = (uint32_t)x * 0x8da6b343u ^ (uint32_t)y * 0xd8163841u ^ seed * 0xcb1ab31fu; h ^= h >> 13; h *= 0x5bd1e995u; return h ^ h >> 15; }
static float corner(int x, int y, uint32_t seed, float across, float down) {
    static const float slopes[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {.7071f, .7071f}, {-.7071f, .7071f}, {.7071f, -.7071f}, {-.7071f, -.7071f}};
    const float *s = slopes[hash(x, y, seed) & 7]; return s[0] * across + s[1] * down;
}
static float ease(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
float land_noise(float x, float y, uint32_t seed) {
    const float l = floorf(x), t = floorf(y), u = x - l, v = y - t, a = ease(u); const int i = (int)l, j = (int)t;
    return cog_lerp(cog_lerp(corner(i, j, seed, u, v), corner(i + 1, j, seed, u - 1, v), a), cog_lerp(corner(i, j + 1, seed, u, v - 1), corner(i + 1, j + 1, seed, u - 1, v - 1), a), ease(v));
}
static float sum(float x, float y, int octaves, uint32_t seed) { float s = 0, part = 1; for (int o = 0; o < octaves; o++) s += part * land_noise(x, y, seed + (uint32_t)o), x *= 2, y *= 2, part *= .5f; return s; }
static float smooth(float from, float to, float v) { const float t = cog_clamp((v - from) / (to - from), 0, 1); return t * t * (3 - 2 * t); }
static float make_height(float x, float z) {
    float h = 230 + 330 * sum(x / 1500, z / 1500, 4, 1); const float ridge = 1 - fabsf(sum(x / 1000, z / 1000, 3, 20)) * 1.6f;
    h += 170 * ridge * ridge * ridge * smooth(-.1f, .4f, land_noise(x / 1900, z / 1900, 40));
    const float cliffs = smooth(0, .2f, land_noise(x / 700 + 9, z / 700, 50)), steps = (h + 8 * sum(x / 90, z / 90, 3, 60)) / 42, step = floorf(steps);
    h += ((step + smooth(.4f, .6f, steps - step)) * 42 - h) * cliffs; h += 7 * sum(x / 70, z / 70, 6, 70); return cog_clamp(h, 0, 650);
}
static bool make_row(void *, uint32_t z) { for (uint32_t x = 0; x < POINTS; x++) heights[z * POINTS + x] = (uint16_t)(make_height(2.f * x, 2.f * z) * 100 + .5f); return true; }
static float height(int x, int z) { x = x < 0 ? 0 : x > SQUARES ? SQUARES : x, z = z < 0 ? 0 : z > SQUARES ? SQUARES : z; return (float)heights[z * POINTS + x] / 100; }
static bool paint_row(void *, uint32_t z) {
    for (int x = 0; x < SPLATS; x++) {
        const int i = 2 * x, j = 2 * (int)z; const float a = (height(i + 1, j) - height(i - 1, j)) / 4, b = (height(i, j + 1) - height(i, j - 1)) / 4, steep = smooth(.65f, .95f, sqrtf(a * a + b * b)), wx = 4.f * x, wz = 4.f * z;
        float s[4] = {.25f, steep * 3 - 1.2f, -.12f, -.1f}, most = -9, all = 0;
        for (int g = 0; g < 4; g++) s[g] += land_noise(wx / 110 + 17.f * g, wz / 110, 100 + (uint32_t)g) + .35f * land_noise(wx / 13, wz / 13 + 31.f * g, 200 + (uint32_t)g), most = fmaxf(most, s[g]);
        for (int g = 0; g < 4; g++) all += s[g] = fmaxf(s[g] - (most - .12f), 0); for (int g = 0; g < 4; g++) splats[(z * SPLATS + (uint32_t)x) * 4 + (uint32_t)g] = (uint8_t)(s[g] / all * 255 + .5f);
    }
    return true;
}
cog_terrain create_land(const cog_core_api *core, const cog_terrain_api *terrain) {
    heights = core->alloc(POINTS * POINTS * sizeof *heights), splats = core->alloc(SPLATS * SPLATS * 4);
    cog_job job = core->job_run(make_row, nullptr, POINTS, COG_JOB_HIGH); core->job_wait(job), core->job_release(job); job = core->job_run(paint_row, nullptr, SPLATS, COG_JOB_HIGH); core->job_wait(job), core->job_release(job);
    const cog_terrain made = terrain->create(core->new_resource_id(), &(cog_terrain_desc){.squares = SQUARES, .grid_step = 2, .lowest = 0, .highest = 655.35f, .heights = heights, .splat_points = SPLATS, .splat_maps = {splats}});
    core->free(heights), core->free(splats); return made;
}
