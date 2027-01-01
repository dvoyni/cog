// Shadows' proof (spec-v0.3.0.md, The proof): what a frame takes with them and without, for the props of bench/lods/
// under a sun and two spot lights, drawn offscreen by scene's own pipeline on the machine's GPU; then what has no
// limit: by which faces things cast, each setting that saves, maps kept while nothing in them changes, many lamps, and
// a phone's scene at three sizes.
//
// A table's rows take turns, as bench/lods/'s do. In all but those that say so the camera walks, 2.5 cm a frame, so
// that the sun's maps are drawn in each frame, as in a game: standing still every map would be kept.
//
// Arguments name the parts to run. With none a phone has its own scene's and first-light, and any other system all but
// its scene's.
//
// Prints a row for each thing timed. Fails where a scene does not come to draw all it should.

#include "bench.h"

#include <math.h>
#include <stdio.h>

extern bool scene_casts_by_own_faces; // shadow_maps.c's, in this benchmark's library alone

#ifdef __ANDROID__
enum { IS_PHONE = true };
#else
enum { IS_PHONE = false };
#endif

static cog_metric drawn_maps, kept_maps;

// ---- a table

typedef struct row {
    const char *name;
    const stage *shown;
    cog_shadow_settings set;
    cog_size size; // {0} = 1920 x 1080
    bool is_still, casts_by_own_faces;
    const char *at_most; // NULL = no limit
    // Of each turn, as turn_times has them.
    double frames[ROUND_COUNT], gpu[ROUND_COUNT], processor[ROUND_COUNT], scene[ROUND_COUNT];
    double drawn_maps, kept_maps; // in all frames of its turns but each one's last
    uint32_t counted_frames, turn_frames;
} row;

static cog_gfx_texture picture; // {0} = the window's

static void draw_forward(const stage *shown, cog_gfx_texture target) {
    scene_api->render_forward(shown->scene, picture.id ? picture : target);
}

static void move_camera(const stage *of, float ahead) {
    cog_transform *at = ecs_api->entity_write(of->world, of->camera, scene_api->transform_component());
    at->position.z = -ahead;
}

// The picture that size asks for, made once for each.
static cog_gfx_texture get_picture(cog_size size) {
    static struct { cog_size size; cog_gfx_texture texture; } made[4];
    if (!size.w) return (cog_gfx_texture){0};
    uint32_t i = 0;
    while (made[i].texture.id && (made[i].size.w != size.w || made[i].size.h != size.h)) i++;
    if (!made[i].texture.id) {
        made[i].size = size;
        made[i].texture = gfx_api->texture_create(
            core_api->new_resource_id(),
            &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = size, .render_target = true});
    }
    return made[i].texture;
}

static void show_row(const row *shown) {
    picture = get_picture(shown->size);
    scene_casts_by_own_faces = shown->casts_by_own_faces;
    scene_api->set_shadow_settings(&shown->set);
    move_camera(shown->shown, 0);
    show(shown->shown, &default_settings);
}

static uint32_t walked_frames; // since the turn began

static void walk(void *payload) {
    row *timed = payload;
    if (walked_frames) {
        timed->drawn_maps += core_api->metric_read(drawn_maps);
        timed->kept_maps += core_api->metric_read(kept_maps);
        timed->counted_frames++;
    }
    walked_frames++;
    if (!timed->is_still) move_camera(timed->shown, (float)walked_frames * .025f);
}

static turn_times take_turn_of(row *timed, uint32_t frame_count) {
    show_row(timed);
    walked_frames = 0;
    return take_turn(frame_count, walk, timed);
}

// Times count rows by turns.
static bool time_rows(row *rows, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        show_row(&rows[i]);
        double draws = 0, triangles = 0;
        if (!wait_until_drawn(rows[i].name, 1, &draws, &triangles)) return false;
        rows[i].turn_frames = choose_turn_frames(take_turn_of(&rows[i], LEAST_TURN_FRAMES).frame);
        rows[i].drawn_maps = rows[i].kept_maps = rows[i].counted_frames = 0;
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

static bool time_table(const char *title, row *rows, uint32_t count) {
    if (!time_rows(rows, count)) return false;
    printf("\n%-44s  %-15s  %-15s  %-15s  %-15s  %-11s\n%-44s", title, "a whole frame", "the GPU's count",
           "the processor's", "of it scene's", "maps", "ms, the least and the median");
    for (int i = 0; i < 4; i++) printf("  %7s %7s", "least", "median");
    printf("  %5s %5s\n", "drawn", "kept");
    for (uint32_t i = 0; i < count; i++) {
        row *timed = &rows[i];
        printf("%-44s", timed->name);
        print_times(timed->frames);
        print_times(timed->gpu);
        print_times(timed->processor);
        print_times(timed->scene);
        printf("  %5.1f %5.1f%s%s\n", timed->drawn_maps / timed->counted_frames,
               timed->kept_maps / timed->counted_frames, timed->at_most ? "  " : "", timed->at_most ? timed->at_most : "");
    }
    fflush(stdout);
    return true;
}

// ---- the lights

void set_casting(const stage *of, cog_entity entity, bool is_casting) {
    cog_light *light = ecs_api->entity_write(of->world, entity, scene_api->light_component());
    light->cast_shadows = is_casting;
}

// A spot light at from that shines on to.
static void put_lamp(const stage *under, cog_vec3 from, cog_vec3 to, float range, float angle, bool is_casting) {
    const cog_vec3 along = cog_vec3_normalize(cog_vec3_sub(to, from));
    const cog_transform place = {from, cog_quat_from_euler(asinf(along.y), atan2f(-along.x, -along.z), 0), {1, 1, 1}};
    const cog_light lamp = {.type = COG_LIGHT_SPOT, .range = range, .inner_angle = angle * .7f, .outer_angle = angle,
                            .intensity = range * range / 3, .cast_shadows = is_casting};
    put_entity(under->world, (cog_component[]){scene_api->transform_component(), scene_api->light_component()},
               (const void *[]){&place, &lamp}, 2);
}

// The props under a sun and two spot lights over what is near, which ask for shadows or not.
static stage open_props(bool is_casting) {
    const stage opened = open_field(PROP_COUNT, PROP_RANGE, SHOWING_LEVELS);
    set_casting(&opened, opened.sun, is_casting);
    put_lamp(&opened, (cog_vec3){-14, 24, -18}, (cog_vec3){-8, 0, -40}, 80, .76f, is_casting);
    put_lamp(&opened, (cog_vec3){18, 26, -30}, (cog_vec3){12, 0, -55}, 80, .76f, is_casting);
    return opened;
}

// The props under a sun that asks for none and count lamps in two rows, 12 m high, each lighting 40 m, the first pair
// 20 m before the camera and each next one farther by apart.
static stage open_lamps(uint32_t count, float apart, bool is_casting) {
    const stage opened = open_field(PROP_COUNT, PROP_RANGE, SHOWING_LEVELS);
    for (uint32_t i = 0; i < count; i++) {
        const float side = i % 2 ? 14 : -14, ahead = -20 - apart * (float)(i / 2);
        put_lamp(&opened, (cog_vec3){side, 12, ahead}, (cog_vec3){side, 0, ahead - 3}, 40, .9f, is_casting);
    }
    return opened;
}

// ---- the props

// What a game has that sets nothing, kept as the program begins.
static cog_shadow_settings defaults;

// What architecture.md says a game sets on a phone.
static cog_shadow_settings get_phone_settings(void) {
    cog_shadow_settings set = defaults;
    set.camera.cascades = 1;
    set.sun_edge.samples = set.spot_edge.samples = 1;
    set.sun_size = set.spot_size = 1024;
    set.level_choice = COG_SCENE_LEVEL_SIMPLEST;
    return set;
}

#if defined(__wasm__)
static const char at_most_of_props[] = "GPU at most 10, processor 2";
#elif defined(__ANDROID__)
static const char *const at_most_of_props = NULL;
#else
static const char at_most_of_props[] = "GPU at most 16.6, processor 4.5";
#endif

static bool time_props(void) {
    const stage casting = open_props(true), plain = open_props(false);
    cog_shadow_settings none = defaults, sun = defaults, spots = defaults;
    none.camera.cascades = 0, none.camera.spot_lights = false;
    sun.camera.spot_lights = false;
    spots.camera.cascades = 0;
    row rows[] = {{.name = "no light asks", .shown = &plain, .set = defaults},
                  {.name = "the defaults", .shown = &casting, .set = defaults, .at_most = at_most_of_props},
                  {.name = "  the sun's alone", .shown = &casting, .set = sun},
                  {.name = "  the spot lights' alone", .shown = &casting, .set = spots},
                  {.name = "  they ask, and the camera shows none", .shown = &casting, .set = none},
                  {.name = "standing still, no light asks", .shown = &plain, .set = defaults, .is_still = true},
                  {.name = "  the defaults, so all maps are kept", .shown = &casting, .set = defaults,
                   .is_still = true}};
    char title[48];
    snprintf(title, sizeof title, "%u props, a sun and two spot lights", PROP_COUNT);
    const bool is_whole = time_table(title, rows, sizeof rows / sizeof *rows);
    close_stage(&casting);
    close_stage(&plain);
    return is_whole;
}

static bool time_faces(void) {
    const stage casting = open_props(true);
    row rows[] = {{.name = "both faces cast, as cog has it", .shown = &casting, .set = defaults},
                  {.name = "the material's own alone", .shown = &casting, .set = defaults, .casts_by_own_faces = true}};
    const bool is_whole = time_table("which faces cast", rows, sizeof rows / sizeof *rows);
    close_stage(&casting);
    return is_whole;
}

// ---- each setting alone

// Times of, the defaults and then each setting that saves, and two that cost, alone.
static bool time_each_setting(const char *title, const stage *of, cog_size size) {
    enum { MOST_COUNT = 24 };
    row rows[MOST_COUNT];
    uint32_t count = 0;
#define ADD(named, ...)                                                                      \
    do {                                                                                     \
        rows[count] = (row){.name = named, .shown = of, .set = defaults, .size = size};      \
        cog_shadow_settings *set = &rows[count++].set;                                       \
        __VA_ARGS__;                                                                         \
    } while (0)
    ADD("the defaults", (void)set);
    ADD("  3 cascades", set->camera.cascades = 3);
    ADD("  2 cascades", set->camera.cascades = 2);
    ADD("  1 cascade", set->camera.cascades = 1);
    if (!IS_PHONE) ADD("  a distance of 250 m", set->camera.distance = 250);
    if (!IS_PHONE) ADD("  a distance of 125 m", set->camera.distance = 125);
    if (IS_PHONE) ADD("  a distance of 60 m", set->camera.distance = 60);
    ADD("  a caster distance of 50 m", set->camera.caster_distance = 50);
    ADD("  no shadows of spot lights", set->camera.spot_lights = false);
    ADD("  both edges of 1 sample", set->sun_edge.samples = set->spot_edge.samples = 1);
    ADD("  the sun's maps of 1024", set->sun_size = 1024);
    ADD("  the spot lights' maps of 512", set->spot_size = 512);
    ADD("  16 bits", set->depth_bits = 16);
    ADD("  levels that switch", set->level_choice = COG_SCENE_LEVEL_SWITCHING);
    ADD("  the simplest level", set->level_choice = COG_SCENE_LEVEL_SIMPLEST);
    ADD("  a smallest size of 8 pixels", set->smallest_size = 8);
    ADD("  a smallest size of 16 pixels", set->smallest_size = 16);
    ADD("a phone's settings", *set = get_phone_settings());
    ADD("  and a smallest size of 8 pixels", *set = get_phone_settings(), set->smallest_size = 8);
    ADD("dearer: edges of 5 samples", set->sun_edge.samples = set->spot_edge.samples = 5);
#undef ADD
    return time_table(title, rows, count);
}

static bool time_settings(void) {
    const stage casting = open_props(true);
    const bool is_whole = time_each_setting("each setting alone", &casting, (cog_size){0});
    close_stage(&casting);
    return is_whole;
}

// ---- maps kept, and many lamps

// Walks before the lamps of by, and prints in how many of a hundred frames as many of their maps were drawn again.
static void count_redrawn_maps(const row *by) {
    enum { LAMP_COUNT = 8, FRAME_COUNT = 400 };
    uint32_t frames[LAMP_COUNT + 1] = {0};
    show_row(by);
    run_frame();
    for (uint32_t i = 0; i < FRAME_COUNT; i++) {
        move_camera(by->shown, (float)(i + 1) * .025f);
        run_frame();
        const uint32_t redrawn = (uint32_t)core_api->metric_read(drawn_maps);
        frames[redrawn < LAMP_COUNT ? redrawn : LAMP_COUNT]++;
    }
    printf("%-44s", by->name);
    for (uint32_t i = 0; i <= LAMP_COUNT; i++) printf("  %4.0f", frames[i] * 100. / FRAME_COUNT);
    printf("\n");
}

// The clock of a test's stands still, and with it every fade, so lamps that take the places of another scene's have to
// have their shadows at once.
static cog_shadow_settings get_lamps_settings(void) {
    cog_shadow_settings set = defaults;
    set.spot_fade_time = 0;
    return set;
}

static bool time_lamps(void) {
    const stage casting = open_lamps(8, 25, true), plain = open_lamps(8, 25, false);
    const cog_shadow_settings kept = get_lamps_settings();
    cog_shadow_settings redrawn = kept, simplest = kept, simplest_redrawn = kept;
    redrawn.always_redraw = simplest_redrawn.always_redraw = true;
    simplest.level_choice = simplest_redrawn.level_choice = COG_SCENE_LEVEL_SIMPLEST;
    row rows[] = {{.name = "standing still, none asks", .shown = &plain, .set = kept, .is_still = true},
                  {.name = "  maps kept", .shown = &casting, .set = kept, .is_still = true},
                  {.name = "  always drawn again", .shown = &casting, .set = redrawn, .is_still = true},
                  {.name = "walking, none asks", .shown = &plain, .set = kept},
                  {.name = "  maps kept where nothing changes", .shown = &casting, .set = kept},
                  {.name = "  always drawn again", .shown = &casting, .set = redrawn},
                  {.name = "  the simplest level casts, maps kept", .shown = &casting, .set = simplest},
                  {.name = "  the simplest level, always drawn again", .shown = &casting, .set = simplest_redrawn}};
    const bool is_whole = time_table("eight lamps, the sun casting none", rows, sizeof rows / sizeof *rows);
    if (is_whole) {
        printf("\n%-44s", "of a hundred frames of the walk, maps drawn:");
        for (int i = 0; i <= 8; i++) printf("  %4d", i);
        printf("\n");
        count_redrawn_maps(&rows[4]);
        count_redrawn_maps(&rows[6]);
        show(NULL, NULL);
        fflush(stdout);
    }
    close_stage(&casting);
    close_stage(&plain);
    return is_whole;
}

static bool time_lights(void) {
    // 200 take a phone so long that it draws no frame.
    enum { LAMP_COUNT = IS_PHONE ? 40 : 200 };
    const float apart = (PROP_RANGE - 48.f) / (LAMP_COUNT / 2 - 1); // so that the last stand where the props end
    const stage casting = open_lamps(LAMP_COUNT, apart, true), plain = open_lamps(LAMP_COUNT, apart, false);
    const cog_shadow_settings eight = get_lamps_settings();
    cog_shadow_settings none = eight;
    none.most_spots = 0;
    row rows[] = {{.name = "none asks", .shown = &plain, .set = eight},
                  {.name = "all ask, and none may cast", .shown = &casting, .set = none},
                  {.name = "all ask, and eight cast", .shown = &casting, .set = eight}};
    char title[48];
    snprintf(title, sizeof title, "%u lamps, the sun casting none", LAMP_COUNT);
    const bool is_whole = time_table(title, rows, sizeof rows / sizeof *rows);
    close_stage(&casting);
    close_stage(&plain);
    return is_whole;
}

// ---- a phone's scene

// 300 things of few triangles on plain ground, seen from 4 m up, under a sun and a spot light over the near ones.
static stage open_phone_scene(bool is_casting) {
    const stage opened = open_mixed_field(300, 120, 0, SHOWING_LEVELS);
    cog_transform *at = ecs_api->entity_write(opened.world, opened.camera, scene_api->transform_component());
    at->position.y = 4;
    set_casting(&opened, opened.sun, is_casting);
    put_lamp(&opened, (cog_vec3){-6, 10, -8}, (cog_vec3){0, 0, -20}, 40, .87f, is_casting);
    return opened;
}

static bool time_phone(void) {
    const stage casting = open_phone_scene(true), plain = open_phone_scene(false);
    static const struct { cog_size size; const char *names[3]; } sizes[] = {
        {{1230, 540}, {"1230 x 540, no light asks", "  a phone's settings", "  the defaults"}},
        {{1640, 720}, {"1640 x 720, no light asks", "  a phone's settings", "  the defaults"}},
        {{820, 360}, {"820 x 360, no light asks", "  a phone's settings", "  the defaults"}}};
    enum { COUNT = 9 };
    row rows[COUNT];
    for (int i = 0; i < COUNT; i++)
        rows[i] = (row){.name = sizes[i / 3].names[i % 3], .size = sizes[i / 3].size,
                        .shown = i % 3 ? &casting : &plain, .set = i % 3 == 1 ? get_phone_settings() : defaults,
                        .at_most = i == 1 ? "a whole frame at most 16.6" : NULL};
    const bool is_whole = time_table("300 things on plain ground", rows, COUNT);
    close_stage(&casting);
    close_stage(&plain);
    return is_whole;
}

static bool time_phone_settings(void) {
    const stage casting = open_phone_scene(true);
    const bool is_whole = time_each_setting("each setting alone, 1230 x 540", &casting, (cog_size){1230, 540});
    close_stage(&casting);
    return is_whole;
}

// ---- the whole

// A table leaves the last row's picture, settings and faces.
static bool time_first_light_by_defaults(void) {
    picture = (cog_gfx_texture){0};
    scene_casts_by_own_faces = false;
    scene_api->set_shadow_settings(&defaults);
    return time_first_light();
}

static const part parts[] = {{"props", time_props, .is_by_name_alone = IS_PHONE},
                             {"faces", time_faces, .is_by_name_alone = IS_PHONE},
                             {"settings", time_settings, .is_by_name_alone = IS_PHONE},
                             {"lamps", time_lamps, .is_by_name_alone = IS_PHONE},
                             {"lights", time_lights, .is_by_name_alone = IS_PHONE},
                             {"phone", time_phone, .is_by_name_alone = !IS_PHONE},
                             {"phone-settings", time_phone_settings, .is_by_name_alone = !IS_PHONE},
                             {"first-light", time_first_light_by_defaults, .is_by_name_alone = false}};

static void begin(void) {
    printf("%s %s\n", gfx_api->adapter_vendor(), gfx_api->adapter_name());
    drawn_maps = core_api->metric_get("cog.scene.shadow_maps", COG_METRIC_COUNT, false);
    kept_maps = core_api->metric_get("cog.scene.shadow_maps_kept", COG_METRIC_COUNT, false);
    defaults = scene_api->get_shadow_settings();
    create_material();
    start_rendering(draw_forward);
}

int main(int argc, char **argv) {
    return run_benchmark(argc, argv, &(benchmark){.parts = parts, .part_count = sizeof parts / sizeof *parts,
                                                  .register_own = cog_shadows_register, .begin = begin});
}
