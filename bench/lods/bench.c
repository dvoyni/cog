// Levels of detail's proof (spec-v0.3.0.md, The proof): what they save and what they cost, for a field of props, a
// fifth of them dense, and for a crowd of characters, each seen by one camera and by three views of the sun's for its
// shadows, drawn offscreen at 1080p on the machine's GPU.
//
// A table's rows are the same scene by other settings, or with its meshes whole. They take turns, so that a clock of
// the GPU that changes, or another program, touches all alike. A frame is timed by the clock, of many drawn one after
// another as fast as they go, up to when the GPU has done the last; by cog.gpu, the GPU's own count, where the system
// has it; and by what it took the processor, from its start to its return.
//
// What choosing takes is held to one thread, so on a system with threads the benchmark is two programs, of which one
// has cog in single-thread mode and times that alone. Arguments name the parts to run, all of them with none.
//
// Prints a row for each thing timed. Fails where a scene does not come to draw all it should, or a model does not load.

#include "bench.h"

#include <math.h>
#include <stdio.h>

static cog_metric pipeline_count;

// ---- a table

typedef struct row {
    const char *name;
    const stage *shown;
    level_settings set;
    const char *at_most; // NULL = no limit
    uint32_t least_draws; // with fewer it is not drawn yet
    // Of each turn, as turn_times has them.
    double frames[ROUND_COUNT], gpu[ROUND_COUNT], processor[ROUND_COUNT], scene[ROUND_COUNT];
    double draws, triangles;
    drawn_counts seen;
    uint32_t vanishing; // things its camera draws that it would not with no fade
    uint32_t turn_frames;
} row;

// Has timed's scene drawn, and waits until all of it is.
static bool wait_until_whole(row *timed) {
    show(timed->shown, &timed->set);
    return wait_until_drawn(timed->name, timed->least_draws, &timed->draws, &timed->triangles);
}

static turn_times take_turn_of(const row *timed, uint32_t frame_count) {
    show(timed->shown, &timed->set);
    return take_turn(frame_count, NULL, NULL);
}

static void count_row(row *counted) {
    level_settings no_fade = counted->set;
    no_fade.fade = 0;
    show(counted->shown, &no_fade);
    counted->vanishing = count_drawn().things;
    show(counted->shown, &counted->set);
    counted->seen = count_drawn();
    counted->vanishing = counted->seen.things - counted->vanishing;
}

// Times count rows by turns.
static bool time_rows(row *rows, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        if (!wait_until_whole(&rows[i])) return false;
        count_row(&rows[i]);
        rows[i].turn_frames = choose_turn_frames(take_turn_of(&rows[i], LEAST_TURN_FRAMES).frame);
    }
    for (uint32_t round = 0; round < ROUND_COUNT; round++)
        for (uint32_t i = 0; i < count; i++) {
            row *next = &rows[(round + i) % count];
            const turn_times taken = take_turn_of(next, next->turn_frames);
            next->frames[round] = taken.frame, next->gpu[round] = taken.gpu;
            next->processor[round] = taken.processor, next->scene[round] = taken.scene;
        }
    show(NULL, NULL);
    return true;
}

static void print_header(const char *title) {
    printf("\n%-46s  %-15s  %-15s  %-15s  %6s  %7s  %-20s\n%-46s  %7s %7s  %7s %7s  %7s %7s  %6s  %7s  %6s %6s %6s\n",
           title, "a whole frame", "the GPU's count", "the processor's", "draws", "1000", "its camera's things", "ms",
           "least", "median", "least", "median", "least", "median", "", "triang.", "all", "fading", "going");
}

static void print_row(row *timed) {
    printf("%-46s", timed->name);
    print_times(timed->frames);
    print_times(timed->gpu);
    print_times(timed->processor);
    printf("  %6.0f  %7.0f  %6u %6u %6u%s%s\n", timed->draws, timed->triangles / 1e3, timed->seen.things,
           timed->seen.fading, timed->vanishing, timed->at_most ? "  " : "", timed->at_most ? timed->at_most : "");
    fflush(stdout);
}

static bool time_table(const char *title, row *rows, uint32_t count) {
    if (!time_rows(rows, count)) return false;
    print_header(title);
    for (uint32_t i = 0; i < count; i++) print_row(&rows[i]);
    return true;
}

// ---- what levels save

// What architecture.md says a game sets on a phone, all of it.
static const level_settings phone_settings = {.fade = 0, .detail = .5f, .smallest_size = 1,
                                        .shadow_choice = COG_SCENE_LEVEL_SIMPLEST};
static const level_settings no_fade = {.fade = 0, .detail = 1, .smallest_size = 1};
// The other two of a phone's, each alone.
static const level_settings half_detail = {.fade = .2f, .detail = .5f, .smallest_size = 1},
                            simplest_shadows = {.fade = .2f, .detail = 1, .smallest_size = 1,
                                                .shadow_choice = COG_SCENE_LEVEL_SIMPLEST};

#if defined(__wasm__)
static const char at_most_of_props[] = "GPU at most 6, processor 2", at_most_of_crowd[] = "GPU at most 5";
#elif defined(__ANDROID__)
static const char at_most_of_props[] = "GPU at most half of no levels'", *const at_most_of_crowd = NULL;
#else
static const char at_most_of_props[] = "GPU at most 14, processor 4", at_most_of_crowd[] = "GPU at most 10";
#endif

static bool time_scene(const char *title, const stage *levels, const stage *whole, const char *at_most) {
    row rows[] = {{.name = "levels, by every default", .shown = levels, .set = default_settings, .at_most = at_most},
                  {.name = "  no fade", .shown = levels, .set = no_fade},
                  {.name = "  a detail of 0.5", .shown = levels, .set = half_detail},
                  {.name = "  shadows by the simplest level", .shown = levels, .set = simplest_shadows},
                  {.name = "  by a phone's settings, all three", .shown = levels, .set = phone_settings},
                  {.name = "no levels", .shown = whole, .set = default_settings},
                  {.name = "  no fade", .shown = whole, .set = no_fade}};
    return time_table(title, rows, sizeof rows / sizeof *rows);
}

static bool time_props(void) {
    const stage levels = open_field(PROP_COUNT, PROP_RANGE, SHOWING_LEVELS),
                whole = open_field(PROP_COUNT, PROP_RANGE, SHOWING_WHOLE);
    char title[32];
    snprintf(title, sizeof title, "%u props", PROP_COUNT);
    const bool is_whole = time_scene(title, &levels, &whole, at_most_of_props);
    close_stage(&levels);
    close_stage(&whole);
    return is_whole;
}

static bool time_crowd(void) {
    create_characters();
    const stage levels = open_crowd(CHARACTER_COUNT, CHARACTER_RANGE, SHOWING_LEVELS),
                whole = open_crowd(CHARACTER_COUNT, CHARACTER_RANGE, SHOWING_WHOLE);
    char title[32];
    snprintf(title, sizeof title, "%u characters", CHARACTER_COUNT);
    const bool is_whole = time_scene(title, &levels, &whole, at_most_of_crowd);
    close_stage(&levels);
    close_stage(&whole);
    return is_whole;
}

// ---- opaque things by mesh, and a copy of the vertices for each level

static bool time_order(void) {
    enum { NEAR_COUNT = 300, NEAR_RANGE = 25 };
    const stage far = open_field(PROP_COUNT, PROP_RANGE, SHOWING_LEVELS),
                near = open_field(NEAR_COUNT, NEAR_RANGE, SHOWING_LEVELS);
    level_settings by_mesh = default_settings;
    by_mesh.is_sorted_by_mesh = true;
    row rows[] = {{.name = "all, front to back", .shown = &far, .set = default_settings},
                  {.name = "  by mesh", .shown = &far, .set = by_mesh},
                  {.name = "300 within 25 m, front to back", .shown = &near, .set = default_settings},
                  {.name = "  by mesh", .shown = &near, .set = by_mesh}};
    const bool is_whole = time_table("the order of opaque things", rows, sizeof rows / sizeof *rows);
    close_stage(&far);
    close_stage(&near);
    return is_whole;
}

static bool time_copies(void) {
    create_separate_levels();
    const stage shared = open_field(PROP_COUNT, PROP_RANGE, SHOWING_LEVELS),
                separate = open_field(PROP_COUNT, PROP_RANGE, SHOWING_SEPARATE);
    row rows[] = {{.name = "one copy for all simpler levels, as cog's", .shown = &shared, .set = no_fade},
                  {.name = "a copy for each level", .shown = &separate, .set = no_fade}};
    const bool is_whole = time_table("the levels' vertices, no fade", rows, sizeof rows / sizeof *rows);
    close_stage(&shared);
    close_stage(&separate);
    return is_whole;
}

// ---- how many props hold 60 frames a second

// A whole frame's median, in milliseconds, for count props; 0 where they are not drawn.
static double time_count(uint32_t count, level_settings set) {
    const stage field = open_field(count, PROP_RANGE, SHOWING_LEVELS);
    row timed = {.name = "a field", .shown = &field, .set = set};
    double median = 0;
    if (wait_until_whole(&timed)) {
        double frames[5];
        for (int i = 0; i < 5; i++) frames[i] = take_turn_of(&timed, LEAST_TURN_FRAMES * 2).frame;
        median = sort_and_get_median(frames, 5);
    }
    show(NULL, NULL);
    close_stage(&field);
    return median;
}

static bool search_count(const char *name, level_settings set) {
    enum { MOST_COUNT = 200000 };
    const double frame = 1000 / 60.;
    uint32_t most_held = 0, least_over = PROP_COUNT;
    double held = 0;
    // Doubled until it is too many, then halved between, down to a thirtieth.
    while (least_over <= MOST_COUNT) {
        const double took = time_count(least_over, set);
        if (!took) return false;
        if (took > frame) break;
        most_held = least_over, held = took;
        least_over *= 2;
    }
    while (least_over - most_held > most_held / 30 + 10 && most_held < MOST_COUNT) {
        const uint32_t middle = (most_held + least_over) / 2;
        const double took = time_count(middle, set);
        if (!took) return false;
        if (took > frame) least_over = middle;
        else most_held = middle, held = took;
    }
    printf("%-46s  %7u  %7.3f ms a frame\n", name, most_held, held);
    fflush(stdout);
    return true;
}

static bool search_counts(void) {
    level_settings switching = phone_settings, fading = phone_settings;
    switching.detail = 1, switching.shadow_choice = COG_SCENE_LEVEL_FADING;
    fading.fade = .1f;
    printf("\nprops that hold 60 frames a second, %u m around\n", PROP_RANGE);
    return search_count("by every default", default_settings) && search_count("no fade", switching) &&
           search_count("by a phone's settings", phone_settings) &&
           search_count("  with a fade of 0.1", fading);
}

// ---- a material's variant that fades, as it is first made

// What a material's first fade gave, in milliseconds but for the last two.
typedef struct first_fade {
    double usual, longest;     // a frame before it, and the longest after
    double pipelines, waited;  // those made, and how many frames passed until the last was asked for
} first_fade;

// Has one thing that stood whole begin to fade, with a variant of lit that no program made before, so that no driver
// kept it: a cutoff is a constant of the shader's. False where it was not drawn.
static bool take_first_fade(first_fade *taken) {
    enum { FRAME_COUNT = 40 };
    create_props();
    const model *of = &props[PROP_MODEL_COUNT - 1], *after = &props[PROP_MODEL_COUNT - 2];
    const stage alone = open_empty(100, (cog_vec3){0, 1, 0}, 0);
    const cog_material own = create_shaded_material(
        (cog_gfx_texture){0}, .001f + (float)fmod(core_api->get_time() * 1e3, 1) * .01f);
    const cog_transform place = {{0, 1, -40}, {0, 0, 0, 1}, {1, 1, 1}};
    show(NULL, &default_settings); // the last one's detail no longer
    const cog_scene_detail seen = scene_api->camera_get_detail(alone.scene, alone.camera, (cog_size){1920, 1080});
    const float pixels = of->diagonal * cog_scene_detail_get_pixels(&seen, place.position);
    const cog_mesh_lod levels[] = {{of->whole, 0}, {after->whole, pixels / 2}};
    const cog_mesh_lods lods = scene_api->mesh_lods_create(core_api->new_resource_id(), levels, 2);
    put_entity(alone.world, (cog_component[]){scene_api->transform_component(), scene_api->mesh_lods_component(),
                                              scene_api->material_component()},
               (const void *[]){&place, &lods, &own}, 3);
    row timed = {.name = "one thing", .shown = &alone, .set = default_settings, .least_draws = 2};
    const bool is_drawn = wait_until_whole(&timed);
    double usual[FRAME_COUNT];
    *taken = (first_fade){0};
    for (int frame = -FRAME_COUNT; frame < FRAME_COUNT; frame++) {
        // Nine tenths of the size at which the second level comes: half way through its fade.
        if (!frame) timed.set.detail = .45f, show(&alone, &timed.set);
        const double began = core_api->get_time();
        run_frame();
        const double took = (core_api->get_time() - began) * 1e3;
        if (frame < 0) {
            usual[frame + FRAME_COUNT] = took;
            continue;
        }
        taken->longest = fmax(taken->longest, took);
        const double made = core_api->metric_read(pipeline_count);
        taken->pipelines += made;
        if (made) taken->waited = frame + 1;
    }
    taken->usual = sort_and_get_median(usual, FRAME_COUNT);
    show(NULL, NULL);
    run_last_frame();
    close_stage(&alone);
    scene_api->mesh_lods_destroy(lods);
    scene_api->material_destroy(own);
    return is_drawn;
}

static bool time_first_fades(void) {
    double usual[ROUND_COUNT], longest[ROUND_COUNT];
    first_fade taken;
    for (int i = 0; i < ROUND_COUNT; i++) {
        if (!take_first_fade(&taken)) return false;
        usual[i] = taken.usual, longest[i] = taken.longest;
    }
    printf("\n%-46s  %8s %8s\n", "a material's first fade, ms", "least", "median");
    const double usual_median = sort_and_get_median(usual, ROUND_COUNT);
    printf("%-46s  %8.3f %8.3f\n", "a frame before it", usual[0], usual_median);
    const double longest_median = sort_and_get_median(longest, ROUND_COUNT);
    printf("%-46s  %8.3f %8.3f  most %.3f, %.0f pipelines made, the last in frame %.0f\n", "the longest frame after",
           longest[0], longest_median, longest[ROUND_COUNT - 1], taken.pipelines, taken.waited);
    fflush(stdout);
    return true;
}

// ---- what choosing takes

// Each row has one thing more than the one before it, so what each adds is that thing's.
static bool time_choosing(void) {
    const stage whole = open_field(PROP_COUNT, PROP_RANGE, SHOWING_WHOLE),
                alike = open_field(PROP_COUNT, PROP_RANGE, SHOWING_ALIKE),
                levels = open_field(PROP_COUNT, PROP_RANGE, SHOWING_LEVELS);
    const level_settings none_small = {.fade = .2f, .detail = 1}, switching = {.fade = 0, .detail = 1};
    row rows[] = {{.name = "no levels, and nothing left out", .shown = &whole, .set = none_small},
                  {.name = "levels chosen, each the same mesh", .shown = &alike, .set = none_small},
                  {.name = "levels drawn, switching at once", .shown = &levels, .set = switching},
                  {.name = "levels that fade", .shown = &levels, .set = none_small},
                  {.name = "and what is under a pixel fading out: defaults", .shown = &levels, .set = default_settings},
                  {.name = "no levels, by the defaults", .shown = &whole, .set = default_settings}};
    enum { COUNT = sizeof rows / sizeof *rows };
    const bool is_whole = time_rows(rows, COUNT);
    if (is_whole) {
        char title[64];
        snprintf(title, sizeof title, "scene's time on one thread, %u props", PROP_COUNT);
        printf("\n%-46s  %7s %7s %7s  %6s  %7s\n", title, "least", "median", "added", "draws", "rows");
    }
    double first = 0;
    for (uint32_t i = 0; is_whole && i < COUNT; i++) {
        const double median = sort_and_get_median(rows[i].scene, ROUND_COUNT);
        if (!i) first = median;
        printf("%-46s  %7.3f %7.3f %+7.3f  %6.0f  %7u\n", rows[i].name, rows[i].scene[0], median, median - first,
               rows[i].draws, rows[i].seen.all_things + rows[i].seen.all_fading);
    }
    fflush(stdout);
    close_stage(&whole);
    close_stage(&alike);
    close_stage(&levels);
    return is_whole;
}

// ---- the whole

static bool is_threaded(void) {
#ifdef __wasm__
    return true; // the one program has all there
#else
    return core_api->job_get_worker_count();
#endif
}

static bool is_on_one_thread(void) {
    return !core_api->job_get_worker_count();
}

static const part parts[] = {{"props", time_props, .is_run_here = is_threaded},
                             {"crowd", time_crowd, .is_run_here = is_threaded},
                             {"order", time_order, .is_run_here = is_threaded},
                             {"copies", time_copies, .is_run_here = is_threaded},
                             {"search", search_counts, .is_run_here = is_threaded},
                             {"first-fade", time_first_fades, .is_run_here = is_threaded},
                             {"loading", time_loading, .is_run_here = is_threaded},
                             {"choosing", time_choosing, .is_run_here = is_on_one_thread}};

static void begin(void) {
    pipeline_count = core_api->metric_get("cog.gfx.pipelines_made", COG_METRIC_COUNT, false);
    printf("%s %s, 1920 x 1080, shadows %u x %u\n", gfx_api->adapter_vendor(), gfx_api->adapter_name(), SHADOW_SIDE,
           SHADOW_SIDE);
    create_material();
    start_rendering(draw_with_depth_views);
}

int main(int argc, char **argv) {
    return run_benchmark(argc, argv, &(benchmark){.parts = parts, .part_count = sizeof parts / sizeof *parts,
                                                  .register_own = cog_gltf_loader_register, .begin = begin});
}
