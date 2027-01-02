// Terrain's proof (spec-v0.3.0.md, The proof): 4 x 4 km of land with a height every metre, drawn offscreen at 1080p on
// the machine's GPU: a whole frame's time, from the air and from the ground, terrain's own work in it, and what other
// land, looks, lights and changes take, with the calls a game makes and the loading of the land's grounds. That is the
// part named land; fog's, what a camera's fog adds and how long a frame stops as it comes on, are in fog.c and
// fog_start.c. Arguments name the parts to run, all with none.
//
// A whole frame's time is the clock's, of many frames drawn one after another as fast as they go, up to when the GPU
// has done the last: that is the GPU's time wherever the processor is not the slower, and every system can tell it.
// Beside it is cog.gpu, the GPU's own count, where the system has it. terrain's own work is all it does as a subscriber
// of scene's two hooks: subscribers are called in the order they subscribed, so the benchmark subscribes to both before
// and after it, and what lies between is its time.
//
// Prints a row for each thing timed, the least and the median, in milliseconds. Fails where an image or the land does
// not load, where fog does not come, and where an argument names no part.

#include "bench.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const cog_core_api *core_api;
const cog_platform_api *platform_api;
const cog_gfx_api *gfx_api;
const cog_ecs_api *ecs_api;
const cog_scene_api *scene_api;
const cog_terrain_api *terrain_api;

enum { MOST_TIMES = 1024, ROUND_COUNT = 10, LEAST_ROUNDS = 3, MOST_ROUND_FRAMES = 40, CALL_COUNT = 50, LOAD_COUNT = 3,
       MOST_LIGHTS = 8, PLACE_COUNT = 1000, CHANGED_SIDE = 256 };

#ifdef __ANDROID__
enum { IS_PHONE = true };
#else
enum { IS_PHONE = false };
#endif

// Of a whole frame, on the small Radeon, and with 4 grounds on a phone, 60 frames a second.
#if defined(__wasm__)
static const char *const at_most_of_4 = "at most 7", *const at_most_of_8 = "at most 9";
#elif defined(__ANDROID__)
static const char *const at_most_of_4 = "at most 16.7", *const at_most_of_8 = NULL;
#else
static const char *const at_most_of_4 = "at most 6", *const at_most_of_8 = "at most 8";
#endif

// ---- times

typedef struct times {
    double items[MOST_TIMES]; // milliseconds
    uint32_t count;
} times;

static void add_time(times *list, double seconds) {
    if (list->count < MOST_TIMES) list->items[list->count++] = seconds * 1e3;
}

static int compare_times(const void *a, const void *b) {
    const double first = *(const double *)a, second = *(const double *)b;
    return (first > second) - (first < second);
}

double sort_and_get_median(double *sorted, uint32_t count) {
    qsort(sorted, count, sizeof *sorted, compare_times);
    return count ? sorted[count / 2] : 0;
}

// The least and the median, or dashes for none.
static void print_times(times *list) {
    if (!list->count) {
        printf("  %8s %8s", "-", "-");
        return;
    }
    const double median = sort_and_get_median(list->items, list->count);
    printf("  %8.3f %8.3f", list->items[0], median);
}

static void print_call(const char *name, times *list) {
    printf("%-46s", name);
    print_times(list);
    printf("\n");
    fflush(stdout);
}

// ---- a frame

static cog_metric gpu_time, patch_count, draw_count;
static double update_began, draw_began, update_seconds, draw_seconds; // terrain's own, of the last frame drawn
static double patches_drawn, draws_drawn;                             // in it

static void begin_update(void *, void *) {
    update_began = core_api->get_time();
}

static void end_update(void *, void *) {
    update_seconds += core_api->get_time() - update_began;
}

static void begin_draw(void *, void *) {
    draw_began = core_api->get_time();
}

static void end_draw(void *, void *) {
    draw_seconds += core_api->get_time() - draw_began;
}

cog_scene scene;
static bool is_waiting; // for the GPU: nothing is drawn meanwhile either
static bool is_read_asked;
static cog_gfx_readback read_back;

static void render(void *, cog_gfx_texture target) {
    if (scene.id && !is_waiting) {
        scene_api->update(scene);
        scene_api->render_forward(scene, target);
    }
    if (!is_read_asked) return;
    is_read_asked = false;
    read_back = gfx_api->read_texture(target, &(cog_gfx_texture_region){.size = {1, 1}});
}

void run_frame(void) {
    update_seconds = draw_seconds = 0;
    platform_api->test_step();
    patches_drawn = core_api->metric_read(patch_count);
    draws_drawn = core_api->metric_read(draw_count);
}

void run_last_frame(void) {
    is_read_asked = true;
    run_frame();
    is_waiting = true;
    while (gfx_api->readback_poll(read_back) == COG_GFX_READBACK_PENDING) platform_api->test_step();
    is_waiting = false;
    gfx_api->readback_close(read_back);
}

// ---- the land in a scene

typedef struct view {
    const char *name;
    cog_vec3 eye;
    float turn, tilt; // radians
} view;

// 180 m up, looking down 22 degrees along the land's diagonal; 2 m up; and 14 m from a cliff of 61 degrees and more,
// facing it, which fills the screen.
static const view from_air = {"from the air", {500, 457.6f, 500}, -2.3561945f, -.3839724f};
static const view from_ground = {"from the ground", {700, 213, 900}, -2.3561945f, -.0349066f};
static const view at_cliff = {"a cliff", {508.7f, 272.7f, 2608}, 1.5725465f, -.4331462f};

cog_world world;
cog_entity camera;
static cog_entity lights[MOST_LIGHTS];
static cog_entity *land; // the terrains' entities
static cog_terrain *terrains;
static uint32_t terrain_count;

cog_entity put_entity(const cog_component *components, const void *const *values, uint32_t count) {
    cog_entity entity;
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &entity);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return entity;
}

static cog_transform make_view_place(const view *seen) {
    return (cog_transform){seen->eye, cog_quat_from_euler(seen->tilt, seen->turn, 0), {1, 1, 1}};
}

void open_scene(const cog_transform *place) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    const cog_camera seeing = {.projection = COG_CAMERA_PERSPECTIVE, .near_plane = .1f, .far_plane = 6000,
                               .clear_color = {128, 166, 217, 255}};
    camera = put_entity((cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                        (const void *[]){place, &seeing}, 2);
    const cog_transform sun_place = {.rotation = cog_quat_from_euler(-.67f, 2.45f, 0), .scale = {1, 1, 1}};
    const cog_light sun = {.type = COG_LIGHT_DIRECTIONAL, .intensity = 2.6f};
    put_entity((cog_component[]){scene_api->transform_component(), scene_api->light_component()},
               (const void *[]){&sun_place, &sun}, 2);
    scene_api->set_ambient_light(scene, (cog_vec3){.25f, .28f, .33f});
}

void close_scene(void) {
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    scene = (cog_scene){0};
}

// What land takes to come, in seconds.
typedef struct loading {
    double ready;          // until the last of it was drawn
    double longest_update; // terrain's own in scene's update, of one frame
} loading;

// Runs frames until all of the land in view is drawn: until as many patches and draws are for a while. Each waits for
// the GPU, which would have hundreds to do otherwise before it came to what is timed next.
static loading wait_until_drawn(double began) {
    loading waited = {0};
    double patches = 0, draws = 0, last_change = core_api->get_time();
    for (uint32_t alike = 0; alike < 10 || core_api->get_time() - last_change < .25 || !draws; alike++) {
        run_last_frame();
        waited.longest_update = fmax(waited.longest_update, update_seconds);
        if (patches_drawn == patches && draws_drawn == draws) continue;
        patches = patches_drawn, draws = draws_drawn;
        last_change = core_api->get_time();
        waited.ready = last_change - began;
        alike = 0;
    }
    return waited;
}

static void close_land(void) {
    close_scene();
    for (uint32_t i = 0; i < terrain_count; i++) terrain_api->destroy(terrains[i]);
    core_api->free(terrains);
    core_api->free(land);
    run_last_frame(); // the GPU's copies go with it
}

// With material {0} the land has the one that terrain gives it, which has no textures.
static loading open_land(const land_look *look, cog_material material, cog_gfx_texture picture) {
    const cog_transform place = make_view_place(&from_air);
    open_scene(&place);
    terrain_count = look->terrains * look->terrains;
    terrains = core_api->alloc(terrain_count * sizeof *terrains);
    land = core_api->alloc(terrain_count * sizeof *land);
    double began = core_api->get_time();
    const float side = (float)(LAND_SQUARES / look->terrains);
    for (uint32_t i = 0; i < terrain_count; i++) {
        const uint32_t x = i % look->terrains, z = i / look->terrains;
        double cutting = 0;
        terrains[i] = create_terrain(look, x, z, picture, &cutting);
        began += cutting;
        const cog_transform corner = {{(float)x * side, 0, (float)z * side}, {0, 0, 0, 1}, {1, 1, 1}};
        land[i] = put_entity((cog_component[]){scene_api->transform_component(), terrain_api->component(),
                                               scene_api->material_component()},
                             (const void *[]){&corner, &terrains[i], &material}, material.id ? 3 : 2);
    }
    return wait_until_drawn(began);
}

// ---- a row of frames

static cog_material plain; // the grounds' maps and no feature

typedef struct frames_row {
    const char *name;
    const view *seen;
    cog_material material;
    const char *at_most;       // of a whole frame; NULL = no limit
    void (*before_frame)(void); // NULL = none
} frames_row;

static void print_frames_header(void) {
    printf("\n%-46s  %-17s  %-17s  %-17s  %7s\n", "least and median ms", "a whole frame", "the GPU's count",
           "terrain's own", "patches");
}

// Has the land drawn with material, as seen.
static void look_at_land(const view *seen, cog_material material) {
    *(cog_transform *)ecs_api->entity_write(world, camera, scene_api->transform_component()) = make_view_place(seen);
    for (uint32_t i = 0; i < terrain_count; i++)
        *(cog_material *)ecs_api->entity_write(world, land[i], scene_api->material_component()) = material;
    wait_until_drawn(0);
}

static void time_frames(const frames_row *row) {
    static times frames, gpu, own;
    frames.count = gpu.count = own.count = 0;
    look_at_land(row->seen, row->material);

    // Rounds of a fifth of a second or so, the first to learn how many frames that is, and fewer where frames are slow.
    uint32_t round_frames = 4;
    const double row_began = core_api->get_time();
    for (int round = -1; round < ROUND_COUNT; round++) {
        if (round >= LEAST_ROUNDS && core_api->get_time() - row_began >= 3) break;
        const double began = core_api->get_time();
        for (uint32_t i = 0; i < round_frames; i++) {
            if (row->before_frame) row->before_frame();
            if (i + 1 < round_frames) run_frame();
            else run_last_frame();
            if (round < 0) continue;
            add_time(&own, update_seconds + draw_seconds);
            // What it counts trails the frames, by all that the GPU has still to do.
            if (round && core_api->metric_read(gpu_time) > 0) add_time(&gpu, core_api->metric_read(gpu_time));
        }
        const double seconds = (core_api->get_time() - began) / round_frames;
        if (round < 0) round_frames = (uint32_t)cog_clamp((float)(.2 / seconds), 4, MOST_ROUND_FRAMES);
        else add_time(&frames, seconds);
    }
    printf("%-46s", row->name);
    print_times(&frames);
    print_times(&gpu);
    print_times(&own);
    printf("  %7.0f%s%s\n", patches_drawn, row->at_most ? "  " : "", row->at_most ? row->at_most : "");
    fflush(stdout);
}

static void time_views(const char *name, cog_material material, const char *at_most) {
    const view *const views[] = {&from_air, &from_ground};
    for (uint32_t i = 0; i < 2; i++) {
        char text[64];
        snprintf(text, sizeof text, "%s, %s", name, views[i]->name);
        time_frames(&(frames_row){.name = text, .seen = views[i], .material = material, .at_most = at_most});
    }
}

static void time_cliff(const char *name, cog_material material) {
    time_frames(&(frames_row){.name = name, .seen = &at_cliff, .material = material});
}

// ---- lights

// Puts the point lights from first until end, of a row before the cliff, 10 m from it, each with all that is seen in
// its range.
static void put_lights(uint32_t first, uint32_t end) {
    for (uint32_t i = first; i < end; i++) {
        const cog_transform place = {{506, 270, 2601 + (float)i * 2}, {0, 0, 0, 1}, {1, 1, 1}};
        const cog_light light = {.type = COG_LIGHT_POINT, .intensity = 40, .range = 100};
        lights[i] = put_entity((cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                               (const void *[]){&place, &light}, 2);
    }
}

static void time_lights(void) {
    put_lights(0, 4);
    time_cliff("a cliff, 4 point lights that reach it", plain);
    put_lights(4, 8);
    time_cliff("a cliff, 8 point lights that reach it", plain);
    for (uint32_t i = 0; i < MOST_LIGHTS; i++) {
        cog_light *light = ecs_api->entity_write(world, lights[i], scene_api->light_component());
        light->range = 2;
    }
    time_cliff("a cliff, 8 point lights that reach nothing", plain);
}

// ---- calls

static const cog_terrain_area changed_area = {600, 600, CHANGED_SIDE, CHANGED_SIDE}; // before the view from the air
static float heights_before[CHANGED_SIDE * CHANGED_SIDE], heights_after[CHANGED_SIDE * CHANGED_SIDE];
static times writes;

// Writes the area again, each time the other of its two shapes, whose every height differs.
static void change_heights(void) {
    static bool is_after;
    is_after = !is_after;
    const double began = core_api->get_time();
    terrain_api->write_heights(world, changed_area, is_after ? heights_after : heights_before);
    add_time(&writes, core_api->get_time() - began);
}

static void time_changes(void) {
    terrain_api->read_heights(world, changed_area, heights_before);
    for (uint32_t i = 0; i < CHANGED_SIDE * CHANGED_SIDE; i++) heights_after[i] = heights_before[i] - 5;
    writes.count = 0;
    time_frames(&(frames_row){"256 x 256 heights changed each frame", &from_air, plain,
                              .before_frame = change_heights});
}

static cog_vec3 places[PLACE_COUNT];
static cog_ray clicks[PLACE_COUNT], level_rays[PLACE_COUNT];

static void ask_points(void) {
    static cog_terrain_point points[PLACE_COUNT];
    terrain_api->get_points(world, places, points, PLACE_COUNT);
}

static void cast_rays(const cog_ray *rays) {
    cog_terrain_hit hit;
    for (uint32_t i = 0; i < PLACE_COUNT; i++) terrain_api->raycast(world, rays[i], &hit);
}

static void cast_clicks(void) {
    cast_rays(clicks);
}

static void cast_level_rays(void) {
    cast_rays(level_rays);
}

static void time_call(const char *name, void (*call)(void)) {
    static times calls;
    calls.count = 0;
    for (uint32_t i = 0; i < CALL_COUNT; i++) {
        const double began = core_api->get_time();
        call();
        add_time(&calls, core_api->get_time() - began);
    }
    print_call(name, &calls);
}

static void time_questions(void) {
    cog_rng rng = core_api->rng_seed(2384);
    for (uint32_t i = 0; i < PLACE_COUNT; i++) {
        const float x = 100 + core_api->rng_float(&rng) * (LAND_SQUARES - 200);
        const float z = 100 + core_api->rng_float(&rng) * (LAND_SQUARES - 200);
        const float height = land_get_height((int)x, (int)z), turn = core_api->rng_float(&rng) * 6.2831853f;
        places[i] = (cog_vec3){x, 0, z};
        clicks[i] = (cog_ray){{x, height + 50, z}, cog_vec3_normalize((cog_vec3){cosf(turn), -1, sinf(turn)})};
        level_rays[i] = (cog_ray){{x, height + 2, z}, {cosf(turn), 0, sinf(turn)}};
    }
    time_call("1000 points", ask_points);
    time_call("1000 rays down from 50 m up, as clicks", cast_clicks);
    time_call("1000 level rays, 2 m up", cast_level_rays);
}

// ---- the grounds

static cog_gfx_format compressed; // what the GPU has of BC7 and ASTC
static cog_gfx_texture ground_maps[GROUND_MAP_COUNT];

static void destroy_grounds(void) {
    for (ground_map map = 0; map < GROUND_MAP_COUNT; map++) gfx_api->texture_destroy(ground_maps[map]);
}

// Loads the 12 grounds' 3 maps into ground_maps, as a game does with the files read, and times it, up to when all may
// be drawn with. The clock of a test's frames stands still, so no background budget spreads the work over them.
static bool load_grounds(const ground_files *files, times *ready) {
    const double began = core_api->get_time();
    for (ground_map map = 0; map < GROUND_MAP_COUNT; map++)
        ground_maps[map] = gfx_api->texture_create_image_array(
            core_api->new_resource_id(), files->images[map], GROUND_COUNT,
            &(cog_gfx_image_desc){.linear = map != GROUND_COLOR});
    for (uint32_t loaded = 0; loaded < GROUND_MAP_COUNT;) {
        run_frame();
        loaded = 0;
        for (ground_map map = 0; map < GROUND_MAP_COUNT; map++) {
            const cog_resource_state state = gfx_api->texture_get_state(ground_maps[map]);
            if (state == COG_RESOURCE_FAILED) {
                printf("the grounds did not load: %s\n", core_api->get_last_error());
                return false;
            }
            loaded += state == COG_RESOURCE_READY;
        }
    }
    run_last_frame();
    add_time(ready, core_api->get_time() - began);
    return true;
}

// Loads the grounds from KTX2, for the land, where time_grounds has not.
static bool load_ground_maps(void) {
    static times untold;
    if (ground_maps[0].id) return true;
    ground_files files = create_ground_files(false, compressed);
    const bool is_loaded = load_grounds(&files, &untold);
    free_ground_files(&files);
    return is_loaded;
}

// The grounds stay loaded from KTX2, for the land.
static bool time_grounds(bool is_png) {
    static times ready;
    ready.count = 0;
    ground_files files = create_ground_files(is_png, compressed);
    size_t size = 0;
    for (ground_map map = 0; map < GROUND_MAP_COUNT; map++)
        for (uint32_t ground = 0; ground < GROUND_COUNT; ground++) size += files.images[map][ground].size;
    for (uint32_t i = 0; i < LOAD_COUNT; i++) {
        if (i) destroy_grounds();
        run_last_frame();
        if (!load_grounds(&files, &ready)) return false;
    }
    free_ground_files(&files);
    if (is_png) destroy_grounds();
    const char *form = is_png ? "PNG" : compressed == COG_GFX_FORMAT_BC7 ? "KTX2 of BC7" : "KTX2 of ASTC 4x4";
    char name[64];
    snprintf(name, sizeof name, "12 grounds from %s, %.0f MB", form, (double)size / 1e6);
    print_call(name, &ready);
    return true;
}

static cog_material create_material(const char *const *features, uint32_t feature_count) {
    const cog_material_texture maps[] = {{"base_color_texture", ground_maps[GROUND_COLOR]},
                                         {"normal_texture", ground_maps[GROUND_NORMAL]},
                                         {"metallic_roughness_texture", ground_maps[GROUND_METALLIC_ROUGHNESS]}};
    return scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/terrain"), .textures = maps,
                             .texture_count = GROUND_MAP_COUNT, .features = features,
                             .feature_count = feature_count});
}

// ---- the whole

static const char *const features[] = {"HIDE_REPEATS", "TRIPLANAR"};

static void print_loading(const land_look *look, const loading *waited) {
    char text[64];
    snprintf(text, sizeof text, "%s, made and first drawn", look->name);
    printf("%-46s  %8.3f\n", text, waited->ready * 1e3);
    if (look->terrains > 1) printf("%-46s  %8.3f\n", "  terrain's update as they come", waited->longest_update * 1e3);
}

static bool time_land(void) {
    printf("\nleast and median ms\n");
    if (!time_grounds(true) || !time_grounds(false)) return false;
    create_land();
    plain = create_material(NULL, 0);
    const cog_material hidden = create_material(&features[0], 1), triplanar = create_material(&features[1], 1);
    const cog_material both = create_material(features, 2);

    enum { LOOK_COUNT = 7 };
    const land_look looks[LOOK_COUNT] = {
        {.name = "4 grounds", .terrains = 1, .ground_count = 4, .at_most = at_most_of_4},
        {.name = "8 grounds", .terrains = 1, .ground_count = 8, .at_most = at_most_of_8},
        {.name = "400 holes", .terrains = 1, .ground_count = 4, .hole_step = 1},
        {.name = "a colour picture", .terrains = 1, .ground_count = 4, .has_picture = true},
        {.name = "16 terrains", .terrains = 4, .ground_count = 4},
        {.name = "256 terrains", .terrains = 16, .ground_count = 4},
        {.name = "holes in 16 of 256", .terrains = 16, .ground_count = 4, .hole_step = 4}};
    loading waited[LOOK_COUNT];
    const cog_gfx_texture picture = create_land_picture();
    print_frames_header();
    for (uint32_t i = 0; i < LOOK_COUNT; i++) {
        waited[i] = open_land(&looks[i], plain, looks[i].has_picture ? picture : (cog_gfx_texture){0});
        time_views(looks[i].name, plain, looks[i].at_most);
        if (i == 0) {
            time_changes();
            time_cliff("a cliff that fills the screen", plain);
            time_cliff("  HIDE_REPEATS", hidden);
            time_cliff("  TRIPLANAR", triplanar);
            time_cliff("  both", both);
            time_lights();
        }
        close_land();
    }

    printf("\nms, once\n");
    for (uint32_t i = 0; i < LOOK_COUNT; i++) print_loading(&looks[i], &waited[i]);
    printf("\nleast and median ms\n");
    open_land(&looks[1], plain, (cog_gfx_texture){0});
    print_call("256 x 256 heights written, the call alone", &writes);
    time_questions();
    close_land();
    return true;
}

// What fog adds to the land with 4 grounds, and with no textures, the one a phone is held to, where three maps take so
// long that fog is lost in them.
static bool time_fog_over_land(void) {
    create_land();
    const land_look look = {.name = "4 grounds", .terrains = 1, .ground_count = 4};
    const view *const views[] = {&from_air, &from_ground};
    if (!IS_PHONE && !load_ground_maps()) return false;
    open_land(&look, (cog_material){0}, (cog_gfx_texture){0});
    const cog_material bare = *(const cog_material *)ecs_api->entity_read(world, land[0],
                                                                          scene_api->material_component());
    if (!IS_PHONE) plain = create_material(NULL, 0);
    bool is_whole = true;
    for (uint32_t i = 0; i < 4 && is_whole; i++) {
        const bool is_bare = i >= 2;
        if (!is_bare && IS_PHONE) continue;
        char title[64];
        snprintf(title, sizeof title, "%s, %s", is_bare ? "no textures" : "4 grounds", views[i % 2]->name);
        look_at_land(views[i % 2], is_bare ? bare : plain);
        is_whole = time_fog(title, is_bare      ? FOG_OVER_BARE_LAND
                                   : i % 2 == 0 ? FOG_OVER_LAND_FROM_AIR
                                                : FOG_OVER_LAND_FROM_GROUND);
    }
    close_land();
    return is_whole;
}

// The parts, by the names that arguments give. fog-start is before the others of fog, as what it times is made once.
static const struct part {
    const char *name;
    bool (*time)(void); // false where something does not load or is not drawn, which is printed
} parts[] = {{"land", time_land}, {"fog-start", time_fog_start}, {"fog-land", time_fog_over_land},
             {"fog-sprites", time_fog_over_sprites}};
enum { PART_COUNT = sizeof parts / sizeof *parts };

static int argument_count;
static char **arguments;

static bool is_asked_for(const char *name) {
    for (int i = 1; i < argument_count; i++)
        if (strcmp(arguments[i], name) == 0) return true;
    return argument_count < 2;
}

static int run_benchmark(void *) {
    for (int i = 1; i < argument_count; i++) {
        uint32_t at = 0;
        while (at < PART_COUNT && strcmp(arguments[i], parts[at].name) != 0) at++;
        if (at < PART_COUNT) continue;
        printf("no part is named %s\n", arguments[i]);
        return 1;
    }
    platform_api->on_render(render, NULL);
    gpu_time = core_api->metric_get("cog.gpu", COG_METRIC_SECONDS, true);
    patch_count = core_api->metric_get("cog.terrain.patches", COG_METRIC_COUNT, false);
    draw_count = core_api->metric_get("cog.gfx.draws", COG_METRIC_COUNT, false);
    printf("%s %s, 1920 x 1080\n", gfx_api->adapter_vendor(), gfx_api->adapter_name());
    fflush(stdout);
    compressed = gfx_api->is_format_supported(COG_GFX_FORMAT_BC7) ? COG_GFX_FORMAT_BC7 : COG_GFX_FORMAT_ASTC_4X4;
    for (uint32_t i = 0; i < PART_COUNT; i++)
        if (is_asked_for(parts[i].name) && !parts[i].time()) return 1;
    return 0;
}

#ifdef __wasm__
#include <wasi/api.h>

// The program's arguments from the page, since cog's entry calls main with none.
static char **read_page_arguments(int *count) {
    __wasi_size_t found, size;
    if (__wasi_args_sizes_get(&found, &size)) return NULL;
    char **read = calloc(found + 1, sizeof *read), *bytes = malloc(size);
    if (__wasi_args_get((uint8_t **)read, (uint8_t *)bytes)) return NULL;
    *count = (int)found;
    return read;
}
#endif

int main(int argc, char **argv) {
#ifdef __wasm__
    argv = read_page_arguments(&argc);
#endif
    argument_count = argc, arguments = argv;
    cog_core_builtin_register();
    cog_core_metrics_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_gfx_default_font_register();
    cog_audio_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, begin_update, NULL);
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, begin_draw, NULL);
    cog_terrain_builtin_register();
    cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, end_update, NULL);
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, end_draw, NULL);
    cog_decoder_register_png();
    cog_decoder_register_ktx2();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    terrain_api = cog_terrain_api_get();
    return cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {1920, 1080}}, run_benchmark,
                        NULL);
}
