// What the benchmark's parts share: bench.c, the scenes and their times, land.c, the land and how it is painted, and
// grounds.c, the images it is painted with, as files.

#ifndef BENCH_H
#define BENCH_H

#include <cog.h>

// Got right after the composition.
extern const cog_core_api *core_api;
extern const cog_platform_api *platform_api;
extern const cog_gfx_api *gfx_api;
extern const cog_ecs_api *ecs_api;
extern const cog_scene_api *scene_api;
extern const cog_terrain_api *terrain_api;

enum { LAND_SQUARES = 4096, GROUND_COUNT = 12 };

// Noise, -1 to 1 or so, that repeats every period along both x and y; 0 = never: octaves of it, each of half the size
// and half the height of the one before.
float noise_get_sum(float x, float y, int octaves, uint32_t seed, int period);

// Each ground's colour, linear.
extern const float ground_colors[GROUND_COUNT][3];

// ---- land.c

// Runs run for each of count items on all threads, and waits for the last.
void run_items(cog_job_fn run, void *payload, uint32_t count);

// Makes the heights and the splat maps, once.
void create_land(void);

// A height, in metres, at a whole metre of the land.
float land_get_height(int x, int z);

// How the land is cut and painted.
typedef struct land_look {
    const char *name;
    uint32_t terrains;     // a side
    uint32_t ground_count; // 4 or 8
    uint32_t hole_step;    // the 400 holes are cut in every hole_step-th terrain along each side alone; 0 = in none
    bool has_picture;
    const char *at_most;   // of a whole frame; NULL = no limit
} land_look;

// The terrain of look at x, z, counted in terrains from the land's corner. picture is the whole land's, for one with a
// picture. Adds to *cutting the seconds that cutting its arrays out of the land took, which is no work of terrain's.
cog_terrain create_terrain(const land_look *look, uint32_t x, uint32_t z, cog_gfx_texture picture, double *cutting);

// The land from above, in 1024 x 1024 pixels.
cog_gfx_texture create_land_picture(void);

// ---- grounds.c

typedef enum ground_map { GROUND_COLOR, GROUND_NORMAL, GROUND_METALLIC_ROUGHNESS, GROUND_MAP_COUNT } ground_map;

// Three images of 1024 x 1024 for each ground, as files.
typedef struct ground_files {
    cog_bytes images[GROUND_MAP_COUNT][GROUND_COUNT];
} ground_files;

// Makes them as PNG, or as KTX2 with all their mips in the format given, BC7 or ASTC 4x4. free_ground_files frees them.
ground_files create_ground_files(bool is_png, cog_gfx_format format);
void free_ground_files(ground_files *files);

#endif // BENCH_H
