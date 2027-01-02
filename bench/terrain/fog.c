// What a camera's fog adds to a frame (bench.h): over the land, and over sprites that each cover the whole screen. Each
// kind of fog takes turns with no fog, a few frames each, and what it adds is told by the turns beside one another, since
// two runs differ by more than fog adds.

#include "bench.h"

#include "scene/builtin/scene.h"

#include <stdio.h>

enum { TURN_COUNT = 15, LEAST_TURN_FRAMES = 12, MOST_TURN_FRAMES = 40, MOST_ROWS = 4,
       TRAILING_FRAME_COUNT = 6 }; // of a turn, whose count of the GPU's may still be of the turn before

#ifdef __ANDROID__
enum { SPRITE_COUNT = 16 };
#else
enum { SPRITE_COUNT = 40 };
#endif

cog_fog get_fog(fog_kind kind) {
    cog_fog fog = scene_api->get_default_fog();
    fog.half_distance = 1000;
    if (kind == FOG_BY_HEIGHT) fog.level = 200, fog.thinning = 40;
    return fog;
}

void set_fog(const cog_fog *fog) {
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    if (fog) ecs_api->command_buffer_set_or_add(buffer, &camera, 1, scene_api->fog_component(), fog);
    else ecs_api->command_buffer_remove(buffer, &camera, 1, scene_api->fog_component());
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

static bool has_pipeline(const drawn_pipelines *read, uint64_t id) {
    for (uint32_t i = 0; i < read->count; i++)
        if (read->ids[i] == id) return true;
    return false;
}

drawn_pipelines read_pipelines(void) {
    drawn_pipelines read = {0};
    uint32_t pass_count;
    const scene_inspected_pass *passes = scene_inspection(&pass_count);
    for (uint32_t i = 0; i < pass_count; i++)
        for (uint32_t d = 0; passes[i].camera.index && d < passes[i].draw_count; d++) {
            const uint64_t id = passes[i].draws[d].pipeline.id;
            if (read.count < sizeof read.ids / sizeof *read.ids && !has_pipeline(&read, id)) read.ids[read.count++] = id;
        }
    return read;
}

uint32_t count_new_pipelines(const drawn_pipelines *now, const drawn_pipelines *before) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < now->count; i++) count += !has_pipeline(before, now->ids[i]);
    return count;
}

// ---- rows

// The first of a table has no fog, and what the others add is told against it.
typedef struct fog_row {
    const char *name;
    fog_kind kind;
    bool keeps_clear_color;
    const char *at_most; // of what it adds; NULL = no limit
    double frames[TURN_COUNT], gpu[TURN_COUNT];
} fog_row;

static cog_metric gpu_time;

static void show_row(const fog_row *row) {
    cog_fog fog = get_fog(row->kind);
    fog.keep_clear_color = row->keeps_clear_color;
    set_fog(row->kind ? &fog : NULL);
}

// Until each row was drawn once as it is to be: by other shaders than the one before, where its fog is of another kind,
// and then by the same for a while, since one may stand in for another that is not ready yet. The background's triangle,
// which no material draws, comes meanwhile.
static bool wait_until_shown(const fog_row *rows, uint32_t count) {
    scene_inspect(true);
    drawn_pipelines before = {0}, now = {0};
    for (uint32_t i = 0; i < count; i++) {
        show_row(&rows[i]);
        const bool is_changed = !i || rows[i].kind != rows[i - 1].kind;
        const double began = core_api->get_time();
        double alike_since = began;
        while (core_api->get_time() - alike_since < .4) {
            run_last_frame();
            run_frame(); // those after it drew nothing
            const drawn_pipelines last = now;
            now = read_pipelines();
            if (!count_new_pipelines(&now, &last) && !(is_changed && !count_new_pipelines(&now, &before))) continue;
            alike_since = core_api->get_time();
            if (alike_since - began < 30) continue;
            printf("%s: not drawn in half a minute\n", rows[i].name);
            return false;
        }
        before = now;
    }
    scene_inspect(false);
    return true;
}

static void take_turn(fog_row *row, uint32_t turn, uint32_t frame_count) {
    double counts[MOST_TURN_FRAMES];
    uint32_t count = 0;
    show_row(row);
    run_frame();
    run_last_frame();
    const double began = core_api->get_time();
    for (uint32_t i = 0; i < frame_count; i++) {
        if (i + 1 < frame_count) run_frame();
        else run_last_frame();
        if (i >= TRAILING_FRAME_COUNT) counts[count++] = core_api->metric_read(gpu_time) * 1e3;
    }
    row->frames[turn] = (core_api->get_time() - began) / frame_count * 1e3;
    row->gpu[turn] = sort_and_get_median(counts, count);
}

// By the GPU's count, or by whole frames where the system does not tell it.
static double get_added(const fog_row *row, const fog_row *to) {
    const bool is_counted = row->gpu[0] > 0 && to->gpu[0] > 0;
    double added[TURN_COUNT];
    for (uint32_t i = 0; i < TURN_COUNT; i++)
        added[i] = is_counted ? row->gpu[i] - to->gpu[i] : row->frames[i] - to->frames[i];
    return sort_and_get_median(added, TURN_COUNT);
}

static void print_turns(double *turns) {
    const double median = sort_and_get_median(turns, TURN_COUNT);
    if (median) printf("  %8.3f %8.3f", turns[0], median);
    else printf("  %8s %8s", "-", "-");
}

static bool time_rows(const char *title, fog_row *rows, uint32_t count) {
    gpu_time = core_api->metric_get("cog.gpu", COG_METRIC_SECONDS, true);
    if (!wait_until_shown(rows, count)) return false;
    take_turn(&rows[0], 0, LEAST_TURN_FRAMES);
    const uint32_t frames = (uint32_t)cog_clamp((float)(150 / rows[0].frames[0]), LEAST_TURN_FRAMES, MOST_TURN_FRAMES);
    for (uint32_t turn = 0; turn < TURN_COUNT; turn++)
        for (uint32_t i = 0; i < count; i++) take_turn(&rows[(i + turn) % count], turn, frames);
    set_fog(NULL); // so that what is drawn next is not first drawn in this one's
    double added[MOST_ROWS];
    for (uint32_t i = 0; i < count; i++) added[i] = get_added(&rows[i], &rows[0]);
    printf("\n%-46s  %-17s  %-17s  %8s\n", title, "a whole frame", "the GPU's count", "it adds");
    for (uint32_t i = 0; i < count; i++) {
        printf("%-46s", rows[i].name);
        print_turns(rows[i].frames);
        print_turns(rows[i].gpu);
        if (rows[i].kind) printf("  %+8.3f", added[i]);
        printf("%s%s\n", rows[i].at_most ? "  at most " : "", rows[i].at_most ? rows[i].at_most : "");
    }
    fflush(stdout);
    return true;
}

// ---- what it is put over

// Out of fog, 10 m round the camera wherever it looks from, and drawn first of all, so that the background in fog by
// height is drawn before it, over the whole viewport.
static cog_entity put_sky(void) {
    static cog_material blue;
    if (!blue.id)
        blue = scene_api->material_create(
            core_api->new_resource_id(),
            &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit"), .cull = COG_GFX_CULL_FRONT,
                                 .no_depth_write = true, .features = (const char *const[]){"NO_FOG"},
                                 .feature_count = 1,
                                 .vars = &(cog_material_var){"base_color", .values = (const float[]){.2f, .4f, .8f, 1}, .count = 4},
                                 .var_count = 1});
    const cog_transform *eye = ecs_api->entity_read(world, camera, scene_api->transform_component());
    const cog_transform place = {eye->position, {0, 0, 0, 1}, {20, 20, 20}};
    const cog_mesh sphere = scene_api->mesh_get("cog:meshes/sphere");
    return put_entity((cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()},
                      (const void *[]){&place, &sphere, &blue}, 3);
}

static void destroy_entity(cog_entity destroyed) {
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &destroyed, 1);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

// Of what fog adds and fog by height does, in milliseconds; NULL = no limit.
static const char *const at_most[][2] = {
#ifdef __ANDROID__
    [FOG_OVER_BARE_LAND] = {"2.5", "3.5"}, [FOG_OVER_SPRITES] = {"4", "4"},
#else
    [FOG_OVER_LAND_FROM_AIR] = {"0.3", "0.7"}, [FOG_OVER_LAND_FROM_GROUND] = {"0.3", "0.5"},
    [FOG_OVER_SPRITES] = {"3", "3"},
#endif
};

bool time_fog(const char *title, fogged_subject over) {
    fog_row rows[] = {{.name = "  no fog"},
                      {.name = "  fog", .kind = PLAIN_FOG, .at_most = at_most[over][0]},
                      {.name = "  fog by height", .kind = FOG_BY_HEIGHT, .at_most = at_most[over][1]},
                      {.name = "    the background kept clear", .kind = FOG_BY_HEIGHT, .keeps_clear_color = true}};
    if (over == FOG_OVER_SPRITES) return time_rows(title, rows, 3); // the background is behind them all
    if (!time_rows(title, rows, 4)) return false;
    // A table of its own, since the sky takes time itself.
    fog_row under_sky[] = {{.name = "  no fog"}, {.name = "  fog by height", .kind = FOG_BY_HEIGHT}};
    char longer_title[64];
    snprintf(longer_title, sizeof longer_title, "%s, a sky first", title);
    const cog_entity sky = put_sky();
    const bool is_whole = time_rows(longer_title, under_sky, 2);
    destroy_entity(sky);
    return is_whole;
}

// Each sprite over the whole screen, seen through by a fifth, from 20 m to 600 m away.
bool time_fog_over_sprites(void) {
    enum { SIDE = 64 };
    static cog_color pixels[SIDE * SIDE];
    for (int i = 0; i < SIDE * SIDE; i++)
        pixels[i] = (cog_color){(uint8_t)(i % SIDE * 4), (uint8_t)(i / SIDE * 4), 128, 255};
    const cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(),
        &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_LINEAR});
    const cog_gfx_sprite picture = gfx_api->atlas_insert(core_api->new_resource_id(), atlas,
                                                         (cog_bytes){pixels, sizeof pixels}, (cog_size){SIDE, SIDE},
                                                         NULL);
    open_scene(&(cog_transform){{0, 200, 0}, {0, 0, 0, 1}, {1, 1, 1}});
    for (uint32_t i = 0; i < SPRITE_COUNT; i++) {
        const float away = 20 + 580 * (float)i / (SPRITE_COUNT - 1);
        // At 60 degrees from top to bottom the camera sees 1.155 by 2.053 of how far it looks.
        const cog_transform place = {{0, 200, -away}, {0, 0, 0, 1}, {1, 1, 1}};
        const cog_sprite sprite = {picture, {away * 2.1f, away * 1.2f}, {255, (uint8_t)(i * 5), 200, 200}};
        put_entity((cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
                   (const void *[]){&place, &sprite}, 2);
    }
    char title[64];
    snprintf(title, sizeof title, "%d sprites over the whole screen", SPRITE_COUNT);
    const bool is_whole = time_fog(title, FOG_OVER_SPRITES);
    close_scene();
    return is_whole;
}
