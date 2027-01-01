// What the benchmark's parts share (README.md), and bench/shadows/ but for bench.c and loading.c: bench.c, what is
// timed and how it is printed; program.c, what runs its parts; turns.c, how long frames take; stage.c, the scenes and what draws them; models.c, the props and the characters that stand in them; loading.c, models loaded from files in
// memory; and internals.c, what only cog's private headers tell.

#ifndef BENCH_H
#define BENCH_H

#include <cog.h>

// Got right after the composition (program.c).
extern const cog_core_api *core_api;
extern const cog_platform_api *platform_api;
extern const cog_gfx_api *gfx_api;
extern const cog_ecs_api *ecs_api;
extern const cog_scene_api *scene_api;
extern const cog_mesh_anim_api *mesh_anim_api;

// What is drawn here: on a desktop, and on the web and a phone.
#if defined(__wasm__) || defined(__ANDROID__)
enum { PROP_COUNT = 2000, PROP_RANGE = 400, CHARACTER_COUNT = 100, CHARACTER_RANGE = 32, SHADOW_SIDE = 1024 };
#else
enum { PROP_COUNT = 10000, PROP_RANGE = 800, CHARACTER_COUNT = 1000, CHARACTER_RANGE = 100, SHADOW_SIDE = 2048 };
#endif

enum { PACK_MODEL_COUNT = 100, DENSE_MODEL_COUNT = 24, PROP_MODEL_COUNT = PACK_MODEL_COUNT + DENSE_MODEL_COUNT,
       CHARACTER_MODEL_COUNT = 4 };

// ---- models.c

typedef struct vertex {
    cog_vec3 position, normal;
    cog_vec2 uv;
    uint8_t joints[4], weights[4]; // of a character alone
} vertex;

// A mesh as it is given to scene and to what makes its levels.
typedef struct shape {
    vertex *vertices;
    uint32_t *indices;
    uint32_t vertex_count, index_count, vertex_capacity, index_capacity;
} shape;

// A dense thing of some triangle_count triangles, a bumpy round one as a rock or a statue is, another for each seed.
// free_shape frees it.
shape create_dense_shape(uint32_t triangle_count, uint64_t seed);
void free_shape(shape *freed);

typedef struct model {
    cog_mesh whole;           // no levels
    cog_mesh_lods lods;       // the levels cog makes of it, over one pair of buffers
    cog_mesh_lods alike;      // as many levels, each of them the whole mesh, so that choosing one changes nothing
    cog_mesh_lods separate;   // the same levels as lods, each with buffers of its own; {0} until they are created
    float diagonal, bottom;   // of its box
} model;

extern model props[PROP_MODEL_COUNT]; // the packs' first
extern model characters[CHARACTER_MODEL_COUNT];

// lit's, all of one texture, which everything is drawn with.
extern cog_material material;

// Another material of lit's, {0} for no texture, and 0 for no cutoff.
cog_material create_shaded_material(cog_gfx_texture texture, float alpha_cutoff);

// The characters' joints, and poses they stand in.
enum { POSE_COUNT = 4 };
extern cog_skeleton skeleton;
extern cog_skin skin;
extern cog_motion poses[POSE_COUNT];

void create_material(void);
void create_props(void); // once, however often it is called
void create_separate_levels(void); // the props'
void create_characters(void);

// ---- stage.c

// How what a scene shows is made.
typedef enum showing { SHOWING_WHOLE, SHOWING_LEVELS, SHOWING_ALIKE, SHOWING_SEPARATE } showing;

// What a game sets for levels, and for its shadows. The defaults are default_settings.
typedef struct level_settings {
    float fade, detail, smallest_size;
    cog_scene_level_choice shadow_choice;
    bool is_sorted_by_mesh; // opaque draws, in place of front to back
} level_settings;

extern const level_settings default_settings;

typedef struct stage {
    cog_world world;
    cog_scene scene;
    cog_entity camera;
    cog_entity sun; // which asks for no shadows
    float range;    // how far from the camera things stand, and its shadows reach
} stage;

// A field of count props before a camera that stands 6 m up, a fifth of them dense, from 4 m to range away.
stage open_field(uint32_t count, float range, showing shown);
// The same with dense_share of them dense, 0 to 1.
stage open_mixed_field(uint32_t count, float range, float dense_share, showing shown);
// A crowd of the four characters by turns.
stage open_crowd(uint32_t count, float range, showing shown);
// A scene with its camera and its sun, and nothing else.
stage open_empty(float range, cog_vec3 eye, float tilt);
void close_stage(const stage *closed);

cog_entity put_entity(cog_world world, const cog_component *components, const void *const *values, uint32_t count);

// Has frames drawn: what is shown, updated already, by draw, into target or wherever it likes.
void start_rendering(void (*draw)(const stage *shown, cog_gfx_texture target));

// What this benchmark's frames are drawn by: the three views of depth, and the camera's.
void draw_with_depth_views(const stage *shown, cog_gfx_texture target);

// What frames draw, from the next on, nothing where shown is NULL, and the settings, left as they are where set is.
void show(const stage *shown, const level_settings *set);

// What scene took of the last frame's render, its update and its views, in seconds.
double get_scene_seconds(void);

void run_frame(void);
// Runs a frame and goes on once the GPU has done it and all before it, as a browser tells some frames later, which
// draw nothing.
void run_last_frame(void);

// ---- loading.c

// Loads models with levels made of them and without, and prints what each took. False where one does not load.
bool time_loading(void);

// ---- internals.c

// What the last frame drew of its camera's view, and of all four: its things, and those that are drawn twice, as they
// fade from a level into the next.
typedef struct drawn_counts {
    uint32_t things, fading, all_things, all_fading;
} drawn_counts;

// Runs a frame and counts what it drew.
drawn_counts count_drawn(void);

extern bool scene_is_sorted_by_mesh; // render.c's, in this benchmark's library alone

// The levels that cog makes of a mesh, each as a mesh with buffers of its own, its vertices those it uses alone.
cog_mesh_lods create_separate_lods(cog_mesh_layout layout, size_t vertex_size, cog_bytes vertices, cog_bytes indices);

// ---- program.c

typedef struct part {
    const char *name;
    bool (*time)(void);        // times it and prints what it gave; false where something is not drawn or does not load
    bool (*is_run_here)(void); // NULL = always
    bool is_by_name_alone;     // left out where no argument names a part
} part;

typedef struct benchmark {
    const part *parts;
    uint32_t part_count;
    void (*register_own)(void); // what it has beside scene and mesh_anim
    void (*begin)(void);        // before its first part: prints what it runs on, and has frames drawn
} benchmark;

// What main returns: runs the parts that the arguments name, all with none.
int run_benchmark(int argc, char **argv, const benchmark *ran);

// ---- turns.c

enum { ROUND_COUNT = 9, LEAST_TURN_FRAMES = 12, MOST_TURN_FRAMES = 200 };

// Of a turn: a whole frame's time, and the medians of its frames' others, in milliseconds.
typedef struct turn_times {
    double frame, gpu, processor, scene;
} turn_times;

// Before any other of these, once the metrics are registered.
void find_metrics(void);

// Times frame_count frames of what is shown, calling before_frame, which may be NULL, before each.
turn_times take_turn(uint32_t frame_count, void (*before_frame)(void *payload), void *payload);

// How many frames a turn has where one takes frame milliseconds.
uint32_t choose_turn_frames(double frame);

// Runs frames of what is shown until as much is drawn for a while, as its shaders and its meshes come, at least
// least_draws, and gives how much; false, printing name, where nothing is in a minute.
bool wait_until_drawn(const char *name, uint32_t least_draws, double *draws, double *triangles);

// The median of count times, which it sorts; 0 of none.
double sort_and_get_median(double *times, uint32_t count);

// Prints the least and the median of a row's turns, or dashes for what the system does not tell.
void print_times(double times[ROUND_COUNT]);

#endif // BENCH_H
