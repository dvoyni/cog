// What the benchmark's parts share: bench.c, the scenes and their times, land.c, the land and how it is painted,
// grounds.c, the images it is painted with, as files, fog.c, what a camera's fog adds, and fog_start.c, how long a
// frame stops as it comes on.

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

// ---- bench.c

// What frames draw: nothing while scene is 0.
extern cog_world world;
extern cog_scene scene;
extern cog_entity camera;

// Makes them, with a camera at place and a sun.
void open_scene(const cog_transform *place);
void close_scene(void);

cog_entity put_entity(const cog_component *components, const void *const *values, uint32_t count);

void run_frame(void);
// Runs a frame and goes on once the GPU has done it and all before it, as a browser tells some frames later.
void run_last_frame(void);

// The median of count times, which it sorts; 0 of none.
double sort_and_get_median(double *sorted, uint32_t count);

enum { LAND_SQUARES = 4096, GROUND_COUNT = 12 };

// Noise, -1 to 1 or so, that repeats every period along both x and y; 0 = never: octaves of it, each of half the size
// and half the height of the one before.
float noise_get_sum(float x, float y, int octaves, uint32_t seed, int period);

// Each ground's colour, linear.
extern const float ground_colors[GROUND_COUNT][3];

// ---- land.c

// Runs run for each of count items on all threads, and waits for the last.
void run_items(cog_job_fn run, void *payload, uint32_t count);

// Makes the heights and the splat maps, once, however often it is called.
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

// ---- fog.c

// What fog is put over, by which its rows and their limits are chosen.
typedef enum fogged_subject { FOG_OVER_LAND_FROM_AIR, FOG_OVER_LAND_FROM_GROUND, FOG_OVER_BARE_LAND, FOG_OVER_SPRITES } fogged_subject;

// Times the scene with no fog and with each kind of it, by turns, and prints a table of title. False, printing why,
// where a kind is not drawn in half a minute.
bool time_fog(const char *title, fogged_subject over);

// The same over sprites that each cover the whole screen.
bool time_fog_over_sprites(void);

typedef enum fog_kind { NO_FOG, PLAIN_FOG, FOG_BY_HEIGHT } fog_kind;

// Half hidden 1000 m away, and by height full up to 200 m and halving every 40 above.
cog_fog get_fog(fog_kind kind);

// Gives the camera fog, or takes its own away for NULL.
void set_fog(const cog_fog *fog);

// The pipelines that the camera's view of the last frame was drawn with, each once.
typedef struct drawn_pipelines {
    uint64_t ids[16];
    uint32_t count;
} drawn_pipelines;

// scene_inspect is on in the frame before.
drawn_pipelines read_pipelines(void);

// How many of now's before has not.
uint32_t count_new_pipelines(const drawn_pipelines *now, const drawn_pipelines *before);

// ---- fog_start.c

bool time_fog_start(void);

#endif // BENCH_H
