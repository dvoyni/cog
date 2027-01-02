// How long a frame stops as fog comes on in the middle of a game (bench.h): until then things are drawn by the variants
// of their shaders that know no fog, and then each material's that does is compiled. Each of cog's shaders is timed
// alone, and then all at once; by height too; and where the camera had a fog that hid nothing from the start.
//
// Every material has a shader of its own, the text of cog's with two numbers in it that no other has, one in the vertex
// stage and one in the fragment's, since a driver keeps what it has compiled, and the second of a kind would cost
// nothing.

#include "bench.h"

#include "scene/builtin/scene.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __ANDROID__
enum { ROUND_COUNT = 3 }; // since a frame there takes many times as long
#else
enum { ROUND_COUNT = 5 };
#endif
enum { USUAL_FRAME_COUNT = 20, LAND_SIDE = 64 };

static const char sprite_wgsl[] = {
#embed <scene/builtin/wgsl/sprite_shader.wgsl>
    , 0};
static const char text_wgsl[] = {
#embed <scene/builtin/wgsl/text_shader.wgsl>
    , 0};
static const char unlit_wgsl[] = {
#embed <scene/builtin/wgsl/unlit.wgsl>
    , 0};
static const char lit_wgsl[] = {
#embed <scene/builtin/wgsl/lit.wgsl>
    , 0};
static const char terrain_wgsl[] = {
#embed <terrain/builtin/wgsl/terrain_shader.wgsl>
    , 0};

typedef enum thing { THING_SPRITE, THING_TEXT, THING_UNLIT, THING_LIT, THING_TERRAIN, THING_COUNT } thing;

// Of each, its shader's text and where the numbers go: after a place in the world or on the screen, and a colour.
static const struct {
    const char *name, *text, *place, *color;
} things[THING_COUNT] = {
    {"a sprite", sprite_wgsl, "cog_world(instance) * vec4f(at, 1.0)", "dpdx(at.zw), dpdy(at.zw))"},
    {"a text", text_wgsl, "cog_world(instance) * vec4f(position, 1.0)", "glyph.uv, glyph.page)"},
    {"unlit, a picture", unlit_wgsl, "world * vec4f(shape.position, 1.0)", "material.base_color * in.color"},
    {"lit, a picture", lit_wgsl, "world * vec4f(shape.position, 1.0)", "cog_lighting(surface, in.layers)"},
    {"terrain, 3 maps", terrain_wgsl, "scene.view * vec4f(world_position, 1.0)", "cog_lighting(surface, in.layers)"}};

// Copies text to at, with the first place where mark stands followed by added. False where there is none.
static bool copy_with(char *at, const char *text, const char *mark, const char *added) {
    const char *found = strstr(text, mark);
    if (!found) return false;
    const size_t before = (size_t)(found - text) + strlen(mark);
    memcpy(at, text, before);
    strcpy(at + before, added);
    strcat(at + before, found + strlen(mark));
    return true;
}

// A shader that draws as kind's does and that no program had before; {0} where its text has changed.
static cog_gfx_shader create_own_shader(thing kind) {
    static uint32_t made_count;
    const double unique = fmod(core_api->get_time() * 1e6, 1e6) + 1e6 * (double)++made_count;
    char place[64], color[64];
    snprintf(place, sizeof place, " + vec4f(0.0, %.9e, 0.0, 0.0)", unique * 1e-13);
    snprintf(color, sizeof color, " + %.9e", unique * 1e-13);
    const size_t size = strlen(things[kind].text) + 1;
    char *first = malloc(size + 64), *second = malloc(size + 128);
    cog_gfx_shader shader = {0};
    if (copy_with(first, things[kind].text, things[kind].place, place) &&
        copy_with(second, first, things[kind].color, color))
        shader = gfx_api->shader_create(core_api->new_resource_id(), second, NULL, 0);
    else
        printf("%s: its shader has no longer the lines that fog_start.c changes\n", things[kind].name);
    free(first);
    free(second);
    return shader;
}

// ---- what is drawn

// A terrain's maps, white, a layer for each of 4 grounds.
static cog_gfx_texture get_blank_maps(void) {
    static cog_gfx_texture maps;
    static uint8_t white[4][4];
    if (maps.id) return maps;
    memset(white, 255, sizeof white);
    return maps = gfx_api->texture_create(
               core_api->new_resource_id(),
               &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_RGBA8, .size = {1, 1},
                                       .layers = 4, .data = COG_BYTES(white)});
}

static cog_terrain get_small_land(void) {
    static cog_terrain flat;
    static uint16_t heights[(LAND_SIDE + 1) * (LAND_SIDE + 1)];
    static uint8_t weights[(LAND_SIDE + 1) * (LAND_SIDE + 1)][4];
    if (flat.id) return flat;
    for (uint32_t i = 0; i < sizeof weights / sizeof *weights; i++) weights[i][i % 4] = 255;
    return flat = terrain_api->create(core_api->new_resource_id(),
                                      &(cog_terrain_desc){.squares = LAND_SIDE, .grid_step = 1, .highest = 10,
                                                          .heights = heights, .splat_points = LAND_SIDE + 1,
                                                          .splat_maps = {&weights[0][0]}});
}

static cog_sprite get_sprite(void) {
    static cog_gfx_sprite white;
    static const cog_color pixels[1] = {{255, 255, 255, 255}};
    if (!white.id) {
        const cog_gfx_atlas atlas = gfx_api->atlas_create(
            core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 64});
        white = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){1, 1}, NULL);
    }
    return (cog_sprite){white, {2, 2}, {255, 255, 255, 255}};
}

static cog_text get_text(void) {
    static cog_gfx_text fog;
    if (!fog.id)
        fog = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "fog",
                                   &(cog_gfx_text_style){.size = 2});
    return (cog_text){.text = fog, .color = {255, 255, 255, 255}};
}

static cog_material create_own_material(thing kind, cog_gfx_shader shader) {
    const cog_gfx_texture picture =
        kind == THING_TERRAIN ? get_blank_maps() : gfx_api->texture_get("cog:textures/white");
    const cog_material_texture textures[] = {{"base_color_texture", picture}, {"normal_texture", picture},
                                             {"metallic_roughness_texture", picture}};
    const bool is_flat = kind == THING_SPRITE || kind == THING_TEXT;
    return scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader, .blend = is_flat ? COG_GFX_BLEND_ALPHA : COG_GFX_BLEND_NONE,
                             .no_depth_write = is_flat, .textures = textures,
                             .texture_count = is_flat ? 0 : kind == THING_TERRAIN ? 3 : 1});
}

// Puts kind 30 m before the camera, in a row with the others, drawn with material.
static void put_thing(thing kind, cog_material material) {
    const cog_vec3 at = kind == THING_TERRAIN ? (cog_vec3){-LAND_SIDE / 2, -3, -LAND_SIDE - 5}
                                              : (cog_vec3){(float)kind * 4 - 6, 0, -30};
    const cog_transform place = {at, {0, 0, 0, 1}, {1, 1, 1}};
    const cog_mesh mesh = scene_api->mesh_get(kind == THING_UNLIT ? "cog:meshes/quad" : "cog:meshes/sphere");
    const cog_sprite sprite = get_sprite();
    const cog_text text = get_text();
    const cog_terrain land = get_small_land();
    const cog_component shown[THING_COUNT] = {scene_api->sprite_component(), scene_api->text_component(),
                                              scene_api->mesh_component(), scene_api->mesh_component(),
                                              terrain_api->component()};
    const void *const values[THING_COUNT] = {&sprite, &text, &mesh, &mesh, &land};
    put_entity((cog_component[]){scene_api->transform_component(), shown[kind], scene_api->material_component()},
               (const void *[]){&place, values[kind], &material}, 3);
}

// ---- its times

typedef struct start_row {
    const char *name;
    thing first, end; // those drawn, end not among them
    fog_kind kind;
    bool is_known;    // the camera has such a fog from the start, its most_cover 0
    double usual[ROUND_COUNT], longest[ROUND_COUNT], until_shown[ROUND_COUNT]; // milliseconds
} start_row;

// Runs a frame, and gives what it took, in milliseconds.
static double time_frame(void) {
    const double began = core_api->get_time();
    run_frame();
    return (core_api->get_time() - began) * 1e3;
}

// Until count materials have been drawn for a while. False where they are not in half a minute.
static bool wait_until_things_are_drawn(const char *name, uint32_t count) {
    const double began = core_api->get_time();
    for (uint32_t alike = 0; alike < 10; alike++) {
        run_last_frame();
        run_frame(); // those after it drew nothing
        if (read_pipelines().count != count) alike = 0;
        if (core_api->get_time() - began < 30) continue;
        printf("%s: not drawn in half a minute\n", name);
        return false;
    }
    return true;
}

// Has the fog come and times the frames until all is drawn in it, and a few more.
static bool time_coming(start_row *row, uint32_t round, uint32_t count) {
    double usual[USUAL_FRAME_COUNT], longest = 0, until_shown = 0;
    for (uint32_t i = 0; i < USUAL_FRAME_COUNT; i++) usual[i] = time_frame();
    const drawn_pipelines before = read_pipelines();
    run_last_frame(); // so that no frame waits for those before it
    const cog_fog fog = get_fog(row->kind);
    set_fog(&fog);
    const double asked = core_api->get_time();
    for (uint32_t later = 0; later < 10; later += row->is_known || until_shown > 0) {
        longest = fmax(longest, time_frame());
        const drawn_pipelines now = read_pipelines();
        const double waited = core_api->get_time() - asked;
        if (!until_shown && count_new_pipelines(&now, &before) == count) until_shown = waited * 1e3;
        if (waited < 30) continue;
        printf("%s: no fog in half a minute\n", row->name);
        return false;
    }
    row->usual[round] = sort_and_get_median(usual, USUAL_FRAME_COUNT);
    row->longest[round] = longest;
    row->until_shown[round] = until_shown;
    return true;
}

static bool take_round(start_row *row, uint32_t round) {
    cog_gfx_shader shaders[THING_COUNT];
    cog_material materials[THING_COUNT];
    open_scene(&(cog_transform){{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}});
    if (row->is_known) {
        cog_fog hiding_nothing = get_fog(row->kind);
        hiding_nothing.most_cover = 0;
        set_fog(&hiding_nothing);
    }
    for (thing i = row->first; i < row->end; i++) {
        shaders[i] = create_own_shader(i);
        if (!shaders[i].id) return false;
        materials[i] = create_own_material(i, shaders[i]);
        put_thing(i, materials[i]);
    }
    scene_inspect(true);
    const uint32_t count = row->end - row->first;
    const bool is_whole = wait_until_things_are_drawn(row->name, count) && time_coming(row, round, count);
    scene_inspect(false);
    close_scene();
    run_last_frame();
    for (thing i = row->first; i < row->end; i++) {
        scene_api->material_destroy(materials[i]);
        gfx_api->shader_destroy(shaders[i]);
    }
    return is_whole;
}

static void print_rounds(double *rounds) {
    const double median = sort_and_get_median(rounds, ROUND_COUNT);
    if (median) printf("  %8.3f %8.3f", rounds[0], median);
    else printf("  %8s %8s", "-", "-"); // nothing to wait for
}

bool time_fog_start(void) {
    enum { ROW_COUNT = 2 * (THING_COUNT + 2) };
    static start_row rows[ROW_COUNT];
    for (uint32_t i = 0; i < ROW_COUNT; i++) {
        const uint32_t at = i % (THING_COUNT + 2);
        const bool is_alone = at < THING_COUNT;
        rows[i] = (start_row){.name = is_alone ? things[at].name : at == THING_COUNT ? "all five at once"
                                                                                     : "all five, in a fog of 0 before",
                              .first = is_alone ? at : 0, .end = is_alone ? at + 1 : THING_COUNT,
                              .kind = i < ROW_COUNT / 2 ? PLAIN_FOG : FOG_BY_HEIGHT, .is_known = at > THING_COUNT};
    }
    for (uint32_t round = 0; round < ROUND_COUNT; round++)
        for (uint32_t i = 0; i < ROW_COUNT; i++)
            if (!take_round(&rows[i], round)) return false;
    for (uint32_t i = 0; i < ROW_COUNT; i++) {
        if (i % (ROW_COUNT / 2) == 0)
            printf("\n%-46s  %-17s  %-17s  %-17s\n", i ? "as fog by height comes on, ms" : "as fog comes on, ms",
                   "a frame before", "the longest", "until it shows");
        printf("  %-44s", rows[i].name);
        print_rounds(rows[i].usual);
        print_rounds(rows[i].longest);
        print_rounds(rows[i].until_shown);
        printf("\n");
    }
    fflush(stdout);
    return true;
}
