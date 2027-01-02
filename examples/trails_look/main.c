// PROTOTYPE, throwaway, for cog #2565: how a trail looks right behind a sword, a rocket, a light cycle and sparks, in 3D
// and in 2D. Two sets of settings, A and B, over one motion, in place by Tab or side by side by V. trails.h has the trails.
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#include <cog.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cog_core_api *core_api; static const cog_platform_api *platform_api; static const cog_fs_api *fs_api; static const cog_gfx_api *gfx_api;
static const cog_ecs_api *ecs_api; static const cog_scene_api *scene_api; static const cog_ui_api *ui_api; static const cog_mesh_anim_api *mesh_anim_api;
#define NEW core_api->new_resource_id()
#define COUNT_OF(a) (sizeof(a) / sizeof *(a))
typedef cog_vec3 v3;
static v3 add(v3 a, v3 b) { return cog_vec3_add(a, b); }
static v3 mul(v3 a, float s) { return cog_vec3_scale(a, s); }
static constexpr float PI = 3.14159265f;
static constexpr cog_color WHITE = {255, 255, 255, 255};
#include "trails.h"

// ---- the settings

typedef struct setting { const char *name; int count; const char *const *names; } setting;
#define NAMES(...) COUNT_OF(((const char *const[]){__VA_ARGS__})), (const char *const[]){__VA_ARGS__}
enum { TRAIL, CURVE, FACING, CORNER, ENDS, END_ON, TAIL, END, JUMP, ALONG, IMAGE, SHAPE, SECONDS, WIDTH, LEAST, SET_SETTINGS };
static const setting set_settings[SET_SETTINGS] = {
    [TRAIL] = {"Trails", NAMES("none", "on")},
    [CURVE] = {"Between places", NAMES("straight", "smoothed")},
    [FACING] = {"Stands", NAMES("as picked for each", "turned to the camera", "as the thing stood")},
    [CORNER] = {"Sharp corners", NAMES("plain", "widened", "parted")},
    [ENDS] = {"Its ends", NAMES("cut", "rounded")},
    [END_ON] = {"Seen end on", NAMES("as it comes", "fades")},
    [TAIL] = {"Tail", NAMES("goes point by point", "drawn in")},
    [END] = {"The thing is gone", NAMES("its trail too", "its trail lives on")},
    [JUMP] = {"Put elsewhere", NAMES("a line", "a break")},
    [ALONG] = {"Image", NAMES("as picked for each", "stretched over it", "repeated, runs with the head", "repeated, stays as laid")},
    [IMAGE] = {"Picture", NAMES("as picked for each", "chevrons, to see how it lies", "flat")},
    [SHAPE] = {"Width along it", NAMES("as picked for each", "even", "narrows", "widens")},
    [SECONDS] = {"Seconds", NAMES("half as long", "as picked", "twice", "four times")},
    [WIDTH] = {"Width", NAMES("half", "as picked", "twice")},
    [LEAST] = {"A place is kept every", NAMES("as picked", "frame", "0.5 m", "1.5 m")},
};
static const int settled[SET_SETTINGS] = {[TRAIL] = 1, [CURVE] = 1, [CORNER] = 2, [ENDS] = 1, [END_ON] = 1, [TAIL] = 1, [END] = 1, [JUMP] = 1, [SECONDS] = 1, [WIDTH] = 1};
static int sets[2][SET_SETTINGS];
enum { SHOW, PLACE, SPEED, RATE, SPARKS, CAMERA, COMMON_SETTINGS };
enum { SHOW_A, SHOW_B, SHOW_BOTH };
enum { YARD, SWORD, ROCKET, CYCLE, CORNERS, COMET, JUMPS, FORGE, FLAT_2D, PLACE_COUNT };
enum { STILL, SWAYS, FREE };
static const setting common_settings[COMMON_SETTINGS] = {
    [SHOW] = {"Show", NAMES("A", "B", "A | B")},
    [PLACE] = {"Place", NAMES("all of it", "sword", "rocket", "light cycle", "sharp corners", "seen end on", "jumps", "sparks", "2D")},
    [SPEED] = {"Speed", NAMES("1", "1/4", "1/12", "stopped")},
    [RATE] = {"Frames a second", NAMES("the screen's", "60", "30", "20")},
    [SPARKS] = {"Sparks", NAMES("100", "1000", "1")},
    [CAMERA] = {"Camera", NAMES("still", "sways", "yours")},
};
static const float speeds[] = {1, .25f, 1 / 12.f, 0}, rates[] = {0, 60, 30, 20}; static const int spark_counts[] = {100, 1000, 1};
static int common[COMMON_SETTINGS] = {[SHOW] = SHOW_BOTH, [CAMERA] = SWAYS};

typedef struct change { int setting, value; } change;
typedef struct step { const char *text; int place, show, speed, rate, sparks; change a[8], b[8]; } step;
static const step steps[] = {
    {"Everything as proposed, to get a first look. Space: next step. C: every setting of A and B. T: slower. W A S D, Q, E and a drag fly.", YARD, SHOW_B, 0, 0, 0},
    {"A sword swung fast, at 30 frames a second. A: straight lines between the places it was at. B: a smooth curve through them.", SWORD, SHOW_BOTH, 1, 2, 0, .a = {{CURVE, 0}}},
    {"The same sword at full speed. A: straight. B: smoothed.", SWORD, SHOW_BOTH, 0, 0, 0, .a = {{CURVE, 0}}},
    {"How a sword's trail stands. A: as the blade did, from hilt to tip. B: a band that turns to the camera, behind the tip.", SWORD, SHOW_BOTH, 1, 0, 0, .b = {{FACING, 1}}},
    {"The rocket bursts. A: its trail goes with it. B: its trail lives on and fades.", ROCKET, SHOW_BOTH, 0, 0, 0, .a = {{END, 0}}},
    {"How the smoke lies along it. A: it runs along with the rocket. B: it stays where it was laid.", ROCKET, SHOW_BOTH, 0, 0, 0, .a = {{ALONG, 2}}},
    {"The same by a plain pattern. A: stretched over the whole length. B: repeated and laid.", ROCKET, SHOW_BOTH, 0, 0, 0, .a = {{ALONG, 1}, {IMAGE, 1}}, .b = {{IMAGE, 1}}},
    {"The tail, where places are kept far apart. A: it goes point by point, in jerks. B: it is drawn in.", CYCLE, SHOW_BOTH, 0, 0, 0, .a = {{TAIL, 0}, {LEAST, 3}}, .b = {{LEAST, 3}}},
    {"A light cycle's wall. A: it stands as the cycle does. B: a band turned to the camera.", CYCLE, SHOW_BOTH, 0, 0, 0, .b = {{FACING, 1}}},
    {"Sharp corners, with the trail turned to the camera. A: one band, widened there. B: parted there, each part with round ends.", CORNERS, SHOW_BOTH, 1, 0, 0, .a = {{CORNER, 1}}},
    {"The same. A: one band as it comes. B: parted.", CORNERS, SHOW_BOTH, 1, 0, 0, .a = {{CORNER, 0}}},
    {"The ends of a trail, seen best as the rocket bursts. A: cut. B: rounded.", ROCKET, SHOW_BOTH, 1, 0, 0, .a = {{ENDS, 0}}},
    {"A thing that flies at you: a flat band has nothing to show there. A: as it comes, folded. B: it fades where it is seen end on.", COMET, SHOW_BOTH, 1, 0, 0, .a = {{END_ON, 0}}},
    {"A thing put elsewhere at once. A: a line across the world. B: the trail breaks, and both parts stay.", JUMPS, SHOW_BOTH, 0, 0, 0, .a = {{JUMP, 0}}},
    {"100 sparks. A: no trails. B: short trails, which is also how they look fast.", FORGE, SHOW_BOTH, 0, 0, 0, .a = {{TRAIL, 0}}},
    {"1000 sparks, each with its own trail, in one draw.", FORGE, SHOW_B, 0, 0, 1},
    {"2D: the pointer leads the ship. Its trail lies under the ship and over the far rocks. A: straight. B: smoothed.", FLAT_2D, SHOW_B, 0, 0, 0, .a = {{CURVE, 0}}},
};
static int step_now;

// ---- the yard and the 2D place

typedef struct place { v3 eye; float yaw, pitch; } place;
static const place places[PLACE_COUNT] = {
    [YARD] = {{0, 4.2f, 17}, 0, -.1f}, [SWORD] = {{-7, 1.9f, 5.2f}, 0, -.14f}, [ROCKET] = {{0, 6, 20}, 0, .12f}, [CYCLE] = {{9, 5, 9.5f}, 0, -.38f},
    [CORNERS] = {{-2.2f, 2.6f, 2.6f}, 0, -.06f}, [COMET] = {{-2.2f, 2.3f, 5}, 0, 0}, [JUMPS] = {{2, 3.2f, 6}, 0, 0}, [FORGE] = {{3.4f, 1.9f, 7.6f}, 0, -.16f}, [FLAT_2D] = {{0, 0, 0}, 0, 0}};
static cog_world world, flat_world, ui_world; static cog_scene scene, flat_scene, ui_scene; static cog_ui ui; static cog_entity ui_camera, cameras[2], flat_cameras[2];
static v3 eye; static float yaw, pitch; static double place_seconds; static bool is_ready, is_hidden;
static cog_mesh ball, cube; static cog_material metal, orange, dark, white_glow, stone, ground, spark_material;
static cog_entity figure, rocket, cycle, pointer_ball, comet, jumper, ship, sun; static cog_prefab figure_prefab;
static void submit(cog_world w, cog_command_buffer buffer) { ecs_api->world_submit(w, buffer); ecs_api->world_drain_buffers(w); }
static cog_entity put(cog_world w, const cog_component *components, const void *const *values, uint32_t count) { cog_entity e; const cog_command_buffer b = ecs_api->world_get_command_buffer(w); ecs_api->command_buffer_create_entities(b, 1, components, values, count, &e); submit(w, b); return e; }
static cog_transform at(v3 p, float yaw_, v3 scale) { return (cog_transform){p, cog_quat_from_euler(0, yaw_, 0), scale}; }
static cog_entity put_mesh(cog_world w, cog_transform t, cog_mesh mesh, cog_material material) { return put(w, (cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(), scene_api->visibility_component()}, (const void *[]){&t, &mesh, &material, &(cog_visibility){true, 1}}, 4); }
static cog_transform *move(cog_world w, cog_entity e) { return ecs_api->entity_write(w, e, scene_api->transform_component()); }
static cog_material make_material(const char *shader, float r, float g, float b, float glow) {
    return scene_api->material_create(NEW, &(cog_material_desc){.shader = gfx_api->shader_get(shader), .vars = (cog_material_var[]){{"base_color", (float[]){r, g, b, 1}, 4}, {"roughness", (float[]){.8f}, 1}, {"emissive", (float[]){r * glow, g * glow, b * glow}, 3}}, .var_count = strstr(shader, "unlit") ? 1 : 3});
}
static void build(void) {
    cube = scene_api->mesh_get("cog:meshes/cube"), ball = scene_api->mesh_get("cog:meshes/sphere");
    metal = make_material("cog:shaders/lit", .55f, .58f, .62f, 0), orange = make_material("cog:shaders/lit", .9f, .35f, .1f, .2f), dark = make_material("cog:shaders/lit", .05f, .06f, .08f, 0), white_glow = make_material("cog:shaders/unlit", 1, 1, 1, 0), stone = make_material("cog:shaders/lit", .30f, .28f, .26f, 0), ground = make_material("cog:shaders/lit", .16f, .17f, .15f, 0), spark_material = make_material("cog:shaders/unlit", 1, .8f, .45f, 0);
    world = ecs_api->world_create(), scene = scene_api->create(world); scene_api->set_ambient_light(scene, (v3){.10f, .13f, .20f});
    const cog_transform light_at = {{0}, cog_quat_from_euler(-.7f, .7f, 0), {1, 1, 1}}; const cog_light light = {.type = COG_LIGHT_DIRECTIONAL, .color = {1, .78f, .58f}, .intensity = 1.5f, .layers = 7, .cast_shadows = true};
    sun = put(world, (cog_component[]){scene_api->transform_component(), scene_api->light_component()}, (const void *[]){&light_at, &light}, 2);
    put_mesh(world, at((v3){0, -.5f, 0}, 0, (v3){200, 1, 200}), cube, ground);
    for (int i = 0; i < 9; i++) put_mesh(world, at((v3){-20 + 5.f * i, 1.5f + .5f * (i % 3), -9}, 0, (v3){4.6f, 3 + 1.f * (i % 3), .6f}), cube, stone);
    for (int i = 0; i < 6; i++) put_mesh(world, at((v3){-15 + 6.f * i, 2.5f, -5.5f}, 0, (v3){.4f, 5, .4f}), cube, stone);
    put_mesh(world, at((v3){3.4f, .45f, 3}, .2f, (v3){.8f, .9f, .5f}), cube, dark);   // the anvil
    rocket = put_mesh(world, at((v3){0, -50, 0}, 0, (v3){.18f, .18f, .9f}), ball, orange), cycle = put_mesh(world, at((v3){0}, 0, (v3){.35f, .7f, 1.3f}), cube, metal), pointer_ball = put_mesh(world, at((v3){0}, 0, (v3){.16f, .16f, .16f}), ball, white_glow), comet = put_mesh(world, at((v3){0}, 0, (v3){.3f, .3f, .3f}), ball, orange), jumper = put_mesh(world, at((v3){0}, 0, (v3){.3f, .3f, .3f}), ball, white_glow);
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world); const cog_transform stands = at((v3){-7, 0, 1.2f}, 0, (v3){1, 1, 1});
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){.prefab = figure_prefab, .count = 1, .components = (const cog_component[]){scene_api->transform_component()}, .values = (const void *const[]){&stands}, .component_count = 1, .roots = &figure}); submit(world, buffer);
    flat_world = ecs_api->world_create(), flat_scene = scene_api->create(flat_world); const cog_sprite white = {gfx_api->sprite_get("cog:sprites/white"), {1, 1}, WHITE}; uint32_t h = 7;
    for (int i = 0; i < 60; i++) { float f[5]; for (int k = 0; k < 5; k++) h = h * 1664525u + 1013904223u, f[k] = (float)(h >> 8) / (float)(1 << 24); const bool is_near = i % 4 == 0; const float size = is_near ? 50 + 50 * f[2] : 20 + 40 * f[2]; cog_sprite s = white; s.size = (cog_vec2){size, size * (.7f + .3f * f[3])}; s.color = is_near ? (cog_color){92, 84, 96, 255} : (cog_color){38, 42, 66, 255};
        const cog_transform t = {{(f[0] - .5f) * 1700, (f[1] - .5f) * 860, 0}, cog_quat_from_euler(0, 0, f[4] * 3), {1, 1, 1}}; put(flat_world, (cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), scene_api->draw_order_component(), scene_api->visibility_component()}, (const void *[]){&t, &s, &(cog_draw_order){is_near ? 10 : 0}, &(cog_visibility){true, 1}}, 4); }
    { cog_sprite s = white; s.size = (cog_vec2){46, 26}, s.color = (cog_color){235, 240, 255, 255}; const cog_transform t = at((v3){0}, 0, (v3){1, 1, 1}); ship = put(flat_world, (cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), scene_api->draw_order_component(), scene_api->visibility_component()}, (const void *[]){&t, &s, &(cog_draw_order){6}, &(cog_visibility){true, 1}}, 4); }
}

// ---- who has a trail

enum { T_SWORD, T_ROCKET, T_FLAME, T_CYCLE, T_CORNERS, T_COMET, T_JUMPS, T_SHIP, T_SPARKS, T_KINDS };
static const look looks[T_KINDS] = {
    [T_SWORD] = {.seconds = .16f, .width = .36f, .end_width = .36f, .least = .05f, .jump = 4, .head = {.75f, .88f, 1, .85f}, .tail = {.25f, .45f, 1, 0}, .facing = AS_THING, .image = STREAKS},
    [T_ROCKET] = {.seconds = 2.2f, .width = .35f, .end_width = 1.9f, .least = .35f, .jump = 8, .cover = 1, .repeat = 3, .head = {.95f, .86f, .78f, .9f}, .tail = {.42f, .43f, .47f, 0}, .image = SMOKE, .along = AS_LAID},
    [T_FLAME] = {.seconds = .16f, .width = .38f, .end_width = .05f, .least = .1f, .jump = 8, .head = {1, .62f, .2f, 1}, .tail = {1, .15f, .02f, 0}, .image = LINE},
    [T_CYCLE] = {.seconds = 1.5f, .width = .7f, .end_width = .7f, .least = .5f, .jump = 6, .cover = .35f, .head = {.25f, .95f, 1, .9f}, .tail = {.05f, .35f, .9f, .5f}, .facing = AS_THING, .image = FLAT, .repeat = 1},
    [T_CORNERS] = {.seconds = .8f, .width = .34f, .end_width = .34f, .least = .08f, .jump = 3, .head = {1, .5f, .9f, 1}, .tail = {.6f, .1f, .9f, 0}, .image = LINE, .repeat = .5f},
    [T_COMET] = {.seconds = .8f, .width = .5f, .end_width = .1f, .least = .2f, .jump = 4, .cover = .8f, .repeat = 2, .head = {.9f, .9f, .95f, .9f}, .tail = {.4f, .5f, .7f, 0}, .image = SMOKE, .along = AS_LAID},
    [T_JUMPS] = {.seconds = .9f, .width = .32f, .end_width = 0, .least = .1f, .jump = 2.5f, .head = {.6f, 1, .6f, 1}, .tail = {.1f, .7f, .3f, 0}, .image = LINE, .repeat = .5f},
    [T_SHIP] = {.seconds = .7f, .width = 26, .end_width = 2, .least = 6, .jump = 500, .head = {.5f, .85f, 1, 1}, .tail = {.25f, .2f, 1, 0}, .image = LINE, .repeat = 40},
    [T_SPARKS] = {.seconds = .09f, .width = .035f, .end_width = .005f, .least = .03f, .jump = 3, .head = {1, .85f, .5f, 1}, .tail = {1, .3f, .05f, .2f}, .image = LINE},
};
static look look_of(int kind, int set) {
    look l = looks[kind]; const int *s = sets[set]; l.is_smoothed = s[CURVE], l.is_widened = s[CORNER] == 1, l.is_parted = s[CORNER] == 2, l.is_rounded = s[ENDS], l.fades_end_on = s[END_ON], l.is_drawn_in = s[TAIL], l.outlives = s[END]; if (!s[JUMP]) l.jump = 0;
    if (s[FACING]) { if (s[FACING] == 1 && kind == T_SWORD) l.width = l.end_width = .3f; l.facing = s[FACING] - 1; } if (s[ALONG]) l.along = s[ALONG] - 1; if (s[IMAGE]) l.image = s[IMAGE] == 1 ? CHEVRONS : FLAT;
    if (s[SHAPE]) l.end_width = s[SHAPE] == 1 ? l.width : s[SHAPE] == 2 ? 0 : l.width * 3; l.seconds *= (const float[]){.5f, 1, 2, 4}[s[SECONDS]]; const float w = (const float[]){.5f, 1, 2}[s[WIDTH]]; l.width *= w, l.end_width *= w; if (s[LEAST]) l.least = (const float[]){0, 0, .5f, 1.5f}[s[LEAST]] * (kind == T_SHIP ? 60 : 1);
    return l;
}
static trail *live[2][T_KINDS];
static void feed(int kind, float now, v3 p, v3 half) {
    for (int set = 0; set < 2; set++) { if (!sets[set][TRAIL]) continue; trail **t = &live[set][kind]; if (!*t && !(*t = trail_make(kind == T_SHIP ? flat_world : world, look_of(kind, set), 2u << set, kind == T_SHIP ? 5 : 0, MOST_SAMPLES))) continue;
        // turned to the camera, a sword's trail is a band behind its tip
        const bool is_tip = kind == T_SWORD && (*t)->look.facing == TO_CAMERA; trail_feed(*t, now, is_tip ? add(p, mul(half, .7f)) : p, is_tip ? (v3){0} : half); }
}
static void let_go(int kind) { for (int set = 0; set < 2; set++) if (live[set][kind]) live[set][kind]->has_thing = false, live[set][kind] = nullptr; }

typedef struct spark { v3 p, v; float age, lifetime; cog_entity entity; trail *trails[2]; } spark;
static spark sparks[1000]; static int spark_count; static uint32_t state = 77;
static float between(float a, float b) { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return a + (b - a) * (float)(state >> 8) / (float)(1u << 24); }
static void forget_trails(void) {   // all of them: a setting changed
    for (int w = 0; w < 2; w++) { const cog_world of = w ? flat_world : world; const cog_command_buffer b = ecs_api->world_get_command_buffer(of); for (uint32_t i = 0; i < trail_end; i++) if (trails[i].is_used && trails[i].world.id == of.id) trail_end_now(&trails[i], b); submit(of, b); }
    trail_end = 0, memset(live, 0, sizeof live); for (int i = 0; i < 1000; i++) sparks[i].trails[0] = sparks[i].trails[1] = nullptr;
}
static void live_sparks(float now, float by, int count) {
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world); const bool changed = count != spark_count;
    for (int i = count; i < spark_count; i++) { ecs_api->command_buffer_destroy_entities(buffer, &sparks[i].entity, 1); for (int s = 0; s < 2; s++) if (sparks[i].trails[s]) sparks[i].trails[s]->has_thing = false, sparks[i].trails[s] = nullptr; }
    for (int i = spark_count; i < count; i++) { const cog_transform t = at((v3){0, -9, 0}, 0, (v3){.03f, .03f, .03f}); sparks[i] = (spark){.age = 9}; ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(), scene_api->visibility_component()}, (const void *const[]){&t, &ball, &spark_material, &(cog_visibility){true, 1}}, 4, &sparks[i].entity); }
    spark_count = count; if (changed) submit(world, buffer); else ecs_api->world_submit(world, buffer);
    const look l[2] = {look_of(T_SPARKS, 0), look_of(T_SPARKS, 1)}; static float wait; static bool is_struck; wait -= by; is_struck = wait <= 0; if (is_struck) wait = .55f;
    for (int i = 0; i < count; i++) { spark *s = &sparks[i]; s->age += by;
        if (s->age >= s->lifetime) { for (int k = 0; k < 2; k++) if (s->trails[k]) s->trails[k]->has_thing = false, s->trails[k] = nullptr; if (!is_struck && count < 1000) { if (s->age < 5) move(world, s->entity)->position.y = -9; s->age = 9; continue; }
            const float a = between(0, 2 * PI), up = between(.15f, 1.2f), v = between(3, 9); *s = (spark){.p = {3.4f, .95f, 3.1f}, .v = {cosf(a) * cosf(up) * v, sinf(up) * v, sinf(a) * cosf(up) * v}, .lifetime = between(.5f, 1.3f), .age = 0, .entity = s->entity}; }
        else { s->v.y -= 9.8f * by; s->p = add(s->p, mul(s->v, by)); if (s->p.y < .02f && s->v.y < 0) s->p.y = .02f, s->v.y *= -.45f, s->v.x *= .7f, s->v.z *= .7f; }
        move(world, s->entity)->position = s->p;
        for (int k = 0; k < 2; k++) { if (!sets[k][TRAIL]) continue; if (!s->trails[k]) s->trails[k] = trail_make(world, l[k], 2u << k, 0, 24); if (s->trails[k]) trail_feed(s->trails[k], now, s->p, (v3){0}); } }
}

// ---- what moves, each by the time alone

static float ease(float a, float b, float t) { return cog_clamp((t - a) / (b - a), 0, 1) * cog_clamp((t - a) / (b - a), 0, 1) * (3 - 2 * cog_clamp((t - a) / (b - a), 0, 1)); }
static cog_quat turn_between(v3 a, v3 b) { const v3 c = cog_vec3_cross(a, b); return cog_vec3_length(c) < 1e-5f ? cog_quat_identity() : cog_quat_from_axis_angle(cog_vec3_normalize(c), angle_between(a, b)); }
static void swing_sword(float now) {
    // Three strokes in 2.6 s: down to the left, back across, and round over the head; 200 degrees in 0.17 s.
    const float t = fmodf(now, 2.6f); const float a = -1.75f + 3.5f * ease(.5f, .68f, t) - 3.5f * ease(1.1f, 1.28f, t), lift = .75f - 1.15f * ease(.5f, .68f, t) + .5f * ease(.8f, 1.05f, t) - .1f * ease(1.1f, 1.28f, t) + .75f * ease(1.9f, 2.4f, t), round = 2 * PI * ease(1.7f, 2.05f, t);
    const float w = a + round; const v3 arm = cog_vec3_normalize((v3){sinf(w) * cosf(lift), sinf(lift), cosf(w) * cosf(lift)}); const float lead = .5f * (ease(.4f, .5f, t) - ease(.6f, .72f, t)), b = w - lead; const v3 blade = cog_vec3_normalize((v3){sinf(b) * cosf(lift), sinf(lift), cosf(b) * cosf(lift)});
    const cog_quat arm_turn = turn_between((v3){0, -1, 0}, arm), hand_turn = turn_between((v3){0, 0, 1}, blade);
    mesh_anim_api->joint_turn(scene, figure, "upper_arm.r", arm_turn, COG_JOINT_SPACE_CHARACTER, COG_JOINT_TURN_REPLACE, 1); mesh_anim_api->joint_turn(scene, figure, "hand.r", hand_turn, COG_JOINT_SPACE_CHARACTER, COG_JOINT_TURN_REPLACE, 1);
    // The same worked out here, for where the sword is now: the joint's place comes with scene's update.
    const v3 hand = add((v3){-7 - .24f, 1.48f, 1.2f}, mul(arm, .54f)); const cog_quat held = cog_quat_mul(hand_turn, cog_quat_from_axis_angle((v3){1, 0, 0}, -.35f)); const v3 hilt = add(hand, cog_quat_rotate(hand_turn, (v3){0, -.05f, 0}));
    const v3 from = add(hilt, cog_quat_rotate(held, (v3){0, 0, .12f})), to = add(hilt, cog_quat_rotate(held, (v3){0, 0, .82f})); feed(T_SWORD, now, mul(add(from, to), .5f), mul(cog_vec3_sub(to, from), .5f));
}
static v3 rocket_at(float t) { const float u = ease(0, 1.2f, t) * .2f + t; return (v3){7 * sinf(1.55f * u) + 1.5f * sinf(3.9f * u), 1 + 9 * ease(0, 2.2f, t) + 2.4f * sinf(2.3f * u), -3 + 4 * cosf(1.3f * u)}; }
static void fly_rocket(float now) {
    static bool is_flying; const float t = fmodf(now, 7), lasts = 4.6f; cog_transform *to = move(world, rocket);
    if (t < lasts) { const v3 p = rocket_at(t), way = cog_vec3_normalize(cog_vec3_sub(rocket_at(t + .01f), p)); *to = (cog_transform){p, turn_between((v3){0, 0, 1}, way), {.18f, .18f, .9f}}; if (!is_flying) is_flying = true; feed(T_ROCKET, now, add(p, mul(way, -.45f)), (v3){0}), feed(T_FLAME, now, add(p, mul(way, -.4f)), (v3){0}); }
    else if (is_flying) is_flying = false, to->position.y = -50, let_go(T_ROCKET), let_go(T_FLAME);
}
static void ride_cycle(float now) {
    static const cog_vec2 turns[] = {{5, 2}, {12, 2}, {12, -2}, {8, -2}, {8, -4}, {13, -4}, {13, 4}, {6, 4}, {6, 0}, {5, 0}}; enum { N = COUNT_OF(turns) }; float whole = 0; for (int i = 0; i < N; i++) whole += fabsf(turns[(i + 1) % N].x - turns[i].x) + fabsf(turns[(i + 1) % N].y - turns[i].y);
    float way = fmodf(now * 9, whole); int i = 0; for (;; i++) { const float l = fabsf(turns[(i + 1) % N].x - turns[i].x) + fabsf(turns[(i + 1) % N].y - turns[i].y); if (way <= l || i == N - 1) { const float u = way / l, x = cog_lerp(turns[i].x, turns[(i + 1) % N].x, u), z = cog_lerp(turns[i].y, turns[(i + 1) % N].y, u); *move(world, cycle) = at((v3){x, .35f, z}, turns[i].x != turns[(i + 1) % N].x ? PI / 2 : 0, (v3){.3f, .6f, 1.1f}); feed(T_CYCLE, now, (v3){x, .38f, z}, (v3){0, .35f, 0}); return; } way -= l; }
}
static void go_round_corners(float now) {
    static const cog_vec2 star[] = {{-3.2f, 1.6f}, {-1.2f, 1.6f}, {-2.9f, 2.9f}, {-2.2f, .9f}, {-1.5f, 2.9f}}; const float t = fmodf(now * 2.6f, 5); const int i = (int)t; const float u = t - (float)i; const v3 p = {cog_lerp(star[i].x, star[(i + 1) % 5].x, u), cog_lerp(star[i].y, star[(i + 1) % 5].y, u) + .3f, -2};
    move(world, pointer_ball)->position = p; feed(T_CORNERS, now, p, (v3){0});
}
static void jump_about(float now) { const int k = (int)(now / .8f) % 3; const float a = now * 6; const v3 p = {-1.2f + 3.2f * (float)k + .9f * cosf(a), 2.6f + (k == 1 ? 1.5f : 0) + .9f * sinf(a), -2.5f}; move(world, jumper)->position = p; feed(T_JUMPS, now, p, (v3){0}); }
static void fly_comet(float now) { const float t = fmodf(now, 2.4f) / 2.4f; const v3 p = {-2.6f + .25f * sinf(9 * t) * (1 - t) + .4f * t, 2.5f + .25f * sinf(13 * t) * (1 - t) - .5f * t, -8 + 15 * t}; move(world, comet)->position = p; feed(T_COMET, now, p, (v3){0}); }
static cog_size target_size = {1600, 900};
static void steer_ship(float now, float by) {
    static v3 p, v; const cog_vec2 m = platform_api->get_mouse_position(); const cog_size window = platform_api->get_window_size(); const float k = 900 / (float)window.h; v3 to = {(m.x - (float)window.w / 2) * k, ((float)window.h / 2 - m.y) * k, 0};
    static double idle; static cog_vec2 before; idle = m.x == before.x && m.y == before.y ? idle + by : 0, before = m; if (idle > 1.5 || getenv("LOOK_LIST") || getenv("LOOK_BENCH")) to = (v3){560 * sinf(now * 1.9f), 300 * sinf(now * 3.1f), 0};
    const float part = 1 - expf(-by * 14); const v3 next = add(p, mul(cog_vec3_sub(to, p), part)); v = cog_vec3_sub(next, p), p = next; cog_transform *t = move(flat_world, ship); t->position = p; if (cog_vec3_length(v) > .5f) t->rotation = cog_quat_from_euler(0, 0, atan2f(v.y, v.x)); feed(T_SHIP, now, p, (v3){0});
}

// ---- drawing

static bool is_read_asked; static cog_gfx_readback read_back; static double build_ms, scene_ms, draw_ms;
static void render(void *, cog_gfx_texture target) {
    if (is_read_asked && !read_back.id) read_back = gfx_api->read_frame();
    const cog_size size = gfx_api->target_size(); if (!is_ready || size.h <= 0) return; target_size = size;
    const double start = core_api->get_time(); scene_api->render_forward(common[PLACE] == FLAT_2D ? flat_scene : scene, target); draw_ms += (core_api->get_time() - start) * 1e3; scene_api->render_forward(ui_scene, target);
}
static void set_cameras(void) {   // each half of the screen, or one of them alone
    for (int w = 0; w < 2; w++) { const cog_world of = w ? flat_world : world; cog_entity *c = w ? flat_cameras : cameras; const cog_command_buffer b = ecs_api->world_get_command_buffer(of);
        for (int set = 0; set < 2; set++) { if (c[set].generation) ecs_api->command_buffer_destroy_entities(b, &c[set], 1), c[set] = (cog_entity){0}; if (common[SHOW] != SHOW_BOTH && common[SHOW] != set) continue; const cog_transform t = at(eye, 0, (v3){1, 1, 1});
            cog_camera camera = {.projection = w ? COG_CAMERA_ORTHOGRAPHIC : COG_CAMERA_PERSPECTIVE, .height = w ? 900 : 0, .fov_y = 1, .layers = 1 | 2u << set, .order = set, .clear_color = w ? (cog_color){12, 14, 26, 255} : (cog_color){22, 28, 52, 255}}; if (common[SHOW] == SHOW_BOTH) camera.viewport = (cog_rect){set ? .501f : 0, 0, .499f, 1};
            ecs_api->command_buffer_create_entities(b, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()}, (const void *const[]){&t, &camera}, 2, &c[set]); }
        submit(of, b); }
}

// ---- the controls

static constexpr cog_color PANEL = {20, 25, 38, 205}, BUTTON = {52, 74, 112, 235}, CHANGED = {186, 104, 34, 245}, NEXT = {52, 128, 84, 245};
static constexpr cog_gfx_text_style small = {.size = 13}, large = {.size = 17};
typedef struct button { cog_entity entity; cog_gfx_text text; const setting *of; int *value; int set; } button;
static button buttons[2 * SET_SETTINGS + COMMON_SETTINGS]; static int button_count; static cog_entity next_button, back_button, ui_root, columns; static cog_gfx_text words, info;
static cog_entity element(cog_command_buffer buffer, cog_entity parent, cog_ui_element e) { cog_entity entity; ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->node_component(), ui_api->element_component(), scene_api->visibility_component()}, (const void *const[]){&(cog_node){.parent = parent}, &e, &(cog_visibility){true, 1}}, 3, &entity); return entity; }
static cog_gfx_text label(cog_command_buffer buffer, cog_entity parent, const char *string, const cog_gfx_text_style *style, unsigned flags, float width) { const cog_gfx_text text = gfx_api->text_create(NEW, gfx_api->font_get("cog:fonts/default"), string, style); element(buffer, parent, (cog_ui_element){.text = text, .color = WHITE, .flags = flags, .width = width}); return text; }
static cog_ui_element button_look(cog_color color) { return (cog_ui_element){.color = color, .flags = COG_UI_AUTO_SIZE | COG_UI_TARGET, .padding = {8, 4, 8, 4}}; }
static void name_button(button *b) {
    char text[96]; snprintf(text, sizeof text, "%s: %s", b->of->name, b->of->names[*b->value]); gfx_api->text_update(b->text, text, &small);
    const int i = (int)(b->value - sets[b->set < 0 ? 0 : b->set]); *(cog_ui_element *)ecs_api->entity_write(ui_world, b->entity, ui_api->element_component()) = button_look(b->set >= 0 && *b->value != settled[i] ? CHANGED : BUTTON);
}
static void record_button(cog_command_buffer buffer, cog_entity parent, const setting *of, int *value, int set) { button *b = &buttons[button_count++]; *b = (button){.of = of, .value = value, .set = set}; b->entity = element(buffer, parent, button_look(BUTTON)); b->text = label(buffer, b->entity, "", &small, COG_UI_AUTO_SIZE, 0); }
static void make_controls(void) {
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(ui_world); const cog_transform none = at((v3){0}, 0, (v3){1, 1, 1});
    ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->node_component(), scene_api->transform_component(), scene_api->camera_component()}, (const void *const[]){&(cog_node){}, &none, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 900, .layers = 1, .keep_color = true}}, 3, &ui_camera);
    ui_root = element(buffer, ui_camera, (cog_ui_element){.flags = COG_UI_FILL, .layout = COG_UI_VERTICAL, .align_y = COG_UI_SPACE_BETWEEN, .align_x = COG_UI_CENTER, .padding = {8, 8, 8, 8}});
    const cog_entity top = element(buffer, ui_root, (cog_ui_element){.color = PANEL, .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .gap_x = 6, .padding = {8, 6, 8, 6}, .align_y = COG_UI_CENTER});
    for (int i = 0; i < COMMON_SETTINGS; i++) record_button(buffer, top, &common_settings[i], &common[i], -1); info = label(buffer, top, "", &small, COG_UI_AUTO_SIZE, 0);
    const cog_entity middle = element(buffer, ui_root, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width_share = 1, .layout = COG_UI_HORIZONTAL, .align_x = COG_UI_SPACE_BETWEEN});
    columns = middle;
    for (int set = 0; set < 2; set++) { const cog_entity column = element(buffer, middle, (cog_ui_element){.color = PANEL, .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL, .gap_y = 4, .padding = {8, 6, 8, 6}}); label(buffer, column, set ? "B, right" : "A, left", &large, COG_UI_AUTO_SIZE, 0); for (int i = 0; i < SET_SETTINGS; i++) record_button(buffer, column, &set_settings[i], &sets[set][i], set); }
    const cog_entity low = element(buffer, ui_root, (cog_ui_element){.color = PANEL, .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .gap_x = 10, .align_y = COG_UI_CENTER, .padding = {12, 8, 12, 8}});
    back_button = element(buffer, low, button_look(NEXT)); label(buffer, back_button, "Back", &large, COG_UI_AUTO_SIZE, 0); words = label(buffer, low, "Loading", &large, COG_UI_AUTO_HEIGHT | COG_UI_WRAP, 1000); next_button = element(buffer, low, button_look(NEXT)); label(buffer, next_button, "Next", &large, COG_UI_AUTO_SIZE, 0);
    submit(ui_world, buffer); ((cog_visibility *)ecs_api->entity_write(ui_world, columns, scene_api->visibility_component()))->visible = false; for (int i = 0; i < button_count; i++) name_button(&buttons[i]);
}
static void enter_place(void) { const place *p = &places[common[PLACE]]; eye = p->eye, yaw = p->yaw, pitch = p->pitch, place_seconds = 0; if (common[CAMERA] == FREE) common[CAMERA] = SWAYS; }
static void take_step(int to) {
    step_now = (to + (int)COUNT_OF(steps)) % (int)COUNT_OF(steps); const step *s = &steps[step_now]; common[PLACE] = s->place, common[SHOW] = s->show, common[SPEED] = s->speed, common[RATE] = s->rate, common[SPARKS] = s->sparks;
    for (int set = 0; set < 2; set++) { memcpy(sets[set], settled, sizeof settled); for (int i = 0; i < 8; i++) { const change c = set ? s->b[i] : s->a[i]; if (c.value || c.setting) sets[set][c.setting] = c.value; } }
    enter_place(), forget_trails(), set_cameras(); char text[400]; snprintf(text, sizeof text, "%d of %d. %s", step_now + 1, (int)COUNT_OF(steps), s->text); gfx_api->text_update(words, text, &large); for (int i = 0; i < button_count; i++) name_button(&buttons[i]);
}
static void changed(const int *value) { if (value == &common[PLACE]) enter_place(); if (value == &common[SHOW]) set_cameras(); if (value < common || value >= common + COMMON_SETTINGS) forget_trails(); for (int i = 0; i < button_count; i++) name_button(&buttons[i]); }
static void set_common(int which, int value) { common[which] = value; changed(&common[which]); }
static void answer_controls(void) {
    uint32_t count; const cog_ui_interaction *told = ui_api->get_interactions(ui, &count); const auto pressed = platform_api->is_key_pressed; const bool is_back = platform_api->is_key_down(COG_KEY_LEFT_SHIFT) || platform_api->is_key_down(COG_KEY_RIGHT_SHIFT);
    for (uint32_t i = 0; i < count; i++) { if (told[i].kind != COG_UI_CLICK) continue;
        for (int k = 0; k < button_count; k++) if (cog_entity_equal(told[i].entity, buttons[k].entity)) { button *b = &buttons[k]; *b->value = (*b->value + (is_back ? -1 : 1) + b->of->count) % b->of->count; changed(b->value); break; }
        if (cog_entity_equal(told[i].entity, next_button)) { take_step(step_now + 1); break; } if (cog_entity_equal(told[i].entity, back_button)) { take_step(step_now - 1); break; } }
    if (pressed(COG_KEY_SPACE)) take_step(step_now + (is_back ? -1 : 1)); if (pressed(COG_KEY_BACKSPACE)) take_step(step_now - 1); if (pressed(COG_KEY_TAB)) set_common(SHOW, common[SHOW] == SHOW_A ? SHOW_B : SHOW_A); if (pressed(COG_KEY_V)) set_common(SHOW, SHOW_BOTH);
    if (pressed(COG_KEY_T)) set_common(SPEED, (common[SPEED] + 1) % 4); if (pressed(COG_KEY_P)) set_common(SPEED, common[SPEED] == 3 ? 0 : 3); if (pressed(COG_KEY_R)) set_common(RATE, (common[RATE] + 1) % 4); if (pressed(COG_KEY_M)) set_common(CAMERA, (common[CAMERA] + 1) % 3);
    if (pressed(COG_KEY_C)) { cog_visibility *v = ecs_api->entity_write(ui_world, columns, scene_api->visibility_component()); v->visible = !v->visible; }
    if (pressed(COG_KEY_H)) is_hidden = !is_hidden, ((cog_visibility *)ecs_api->entity_write(ui_world, ui_root, scene_api->visibility_component()))->visible = !is_hidden; if (pressed(COG_KEY_ESCAPE)) platform_api->quit();
}
static void move_camera(float by) {
    const auto down = platform_api->is_key_down; static bool is_held; const float ahead = (float)(down(COG_KEY_W) || down(COG_KEY_UP)) - (float)(down(COG_KEY_S) || down(COG_KEY_DOWN)), across = (float)(down(COG_KEY_D) || down(COG_KEY_RIGHT)) - (float)(down(COG_KEY_A) || down(COG_KEY_LEFT)), rise = (float)down(COG_KEY_E) - (float)down(COG_KEY_Q);
    if (!platform_api->is_mouse_button_down(COG_MOUSE_LEFT)) is_held = false; else if (!is_held) is_held = platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT) && !ui_api->is_pointer_taken(ui);
    const cog_vec2 moved = is_held ? platform_api->get_mouse_delta() : (cog_vec2){0}; if (common[PLACE] != FLAT_2D && (ahead || across || rise || moved.x || moved.y) && common[CAMERA] != FREE) set_common(CAMERA, FREE);
    if (common[CAMERA] == FREE) { const float turn = 2.f / (float)platform_api->get_window_size().h; yaw += moved.x * turn, pitch = cog_clamp(pitch + moved.y * turn, -1.55f, 1.5f); eye = add(eye, mul(add(cog_quat_rotate(cog_quat_from_euler(pitch, yaw, 0), (v3){across, 0, -ahead}), (v3){0, rise, 0}), (down(COG_KEY_LEFT_SHIFT) ? 18 : 5) * by)); }
    v3 from = eye; float turned = yaw; if (common[CAMERA] == SWAYS) { const float a = .16f * sinf((float)place_seconds * .5f), far = common[PLACE] == YARD || common[PLACE] == ROCKET ? 15 : 5; from = add(eye, cog_quat_rotate(cog_quat_from_euler(0, yaw, 0), (v3){far * sinf(a), 0, -far * (1 - cosf(a))})), turned += a; }
    for (int i = 0; i < 2; i++) if (cameras[i].generation) *move(world, cameras[i]) = (cog_transform){from, cog_quat_from_euler(pitch, turned, 0), {1, 1, 1}};
}

// ---- the frame

static float now_; static int draw_way;
static void step_world(float by) {
    now_ += by; const float t = now_; const int p = common[PLACE]; point_count = 0;
    if (p == FLAT_2D) { steer_ship(t, by); trails_build(flat_world, t, BY_BUFFER, eye); }
    else { swing_sword(t), fly_rocket(t), ride_cycle(t), go_round_corners(t), (p == COMET ? fly_comet(t) : (void)(let_go(T_COMET), move(world, comet)->position.y = -50)), jump_about(t), live_sparks(t, by, spark_counts[common[SPARKS]]); const double start = core_api->get_time(); trails_build(world, t, draw_way, eye); build_ms += (core_api->get_time() - start) * 1e3; }
    gfx_api->buffer_update(point_buffer, 0, (cog_bytes){points, point_count * sizeof *points}); if (point_count > most_points_seen) most_points_seen = point_count;
}

// LOOK_BENCH=<way>,<sparks>: 400 frames of sparks with one trail each, no vsync; the processor's times and the frame's.
static bool bench(double now) {
    static int way = -1, count, frames; [[maybe_unused]] static double start; const char *asked = getenv("LOOK_BENCH"); if (!asked) return false;
    if (way < 0) { sscanf(asked, "%d,%d", &way, &count); draw_way = way; gfx_api->set_vsync(false); common[SHOW] = SHOW_B, set_cameras(); }
    static float t; t += 1 / 60.f; point_count = 0; static v3 v[1000], p[1000]; static trail *of[1000]; if (!frames) for (int i = 0; i < count; i++) of[i] = trail_make(world, looks[T_JUMPS], 4, 0, 64), of[i]->look.is_smoothed = of[i]->look.is_widened = of[i]->look.is_drawn_in = of[i]->look.outlives = true, of[i]->look.seconds = .5f, of[i]->look.least = .2f, p[i] = (v3){between(-8, 8), between(1, 7), between(-6, 4)};
    eye = (v3){0, 4.2f, 17}; const double a = core_api->get_time();
    for (int i = 0; i < count; i++) { v[i] = (v3){6 * cosf(3 * t + i), 6 * sinf(3 * t + i), 0}; p[i] = add(p[i], mul(v[i], 1 / 60.f)); trail_feed(of[i], t, p[i], (v3){0}); }
    trails_build(world, t, way, eye); if (way == BY_BUFFER) gfx_api->buffer_update(point_buffer, 0, (cog_bytes){points, point_count * sizeof *points}); const double b = core_api->get_time(); for (int i = 0; i < 2; i++) if (cameras[i].generation) *move(world, cameras[i]) = (cog_transform){eye, cog_quat_identity(), {1, 1, 1}}; scene_api->update(scene); const double c = core_api->get_time();
    frames++; if (frames == 120) start = now, build_ms = scene_ms = draw_ms = 0; if (frames > 120) build_ms += (b - a) * 1e3, scene_ms += (c - b) * 1e3;
    if (frames == 420) { printf("%s, %d trails, %u points: made %.3f ms, scene's update %.3f ms, drawn %.3f ms\n", (const char *const[]){"one buffer", "a mesh each", "one mesh"}[way], count, point_count, build_ms / 300, scene_ms / 300, draw_ms / 300); fflush(stdout); platform_api->quit(); }
    return true;
}
static void update(void *) {
    static double last, smoothed, since; const double now = core_api->get_time(), by = last ? fmin(now - last, .1) : 0; last = now; smoothed += (by - smoothed) * .05, since += by; ui_api->input(ui);
    if (!is_ready) { if (ecs_api->prefab_get_state(figure_prefab, true) == COG_RESOURCE_READY) build(), is_ready = true, take_step(0), core_api->log(COG_LOG_INFO, "loaded"); ui_api->update(ui), scene_api->update(ui_scene); return; }
    if (bench(now)) return;
    answer_controls(); place_seconds += by; static double owed; const float rate = rates[common[RATE]], speed = speeds[common[SPEED]]; build_ms = 0;
    if (!rate) { if (speed) step_world((float)by * speed); } else { owed += by * (double)speed; while (owed >= 1 / (double)rate) owed -= 1 / (double)rate, step_world(1 / rate); }
    move_camera((float)by); ui_api->update(ui); scene_api->update(ui_scene); scene_api->update(common[PLACE] == FLAT_2D ? flat_scene : scene);
    if (since > .3) { since = 0; char text[96]; snprintf(text, sizeof text, "%.1f ms a frame, %u points, made in %.2f ms", smoothed * 1e3, point_count, build_ms); gfx_api->text_update(info, text, &small); }
    // LOOK_LIST, a file of lines "<path>|s<step> t<seconds> h<words>": pictures with no person, the motion stopped at that time.
    static FILE *list; static char path[300]; static bool is_waiting; static int held; const char *name = getenv("LOOK_LIST"); if (!name) return; static int words_shown, step_; static float to;
    if (!list && !(list = fopen(name, "r"))) { platform_api->quit(); return; }
    if (!is_waiting) { char line[400]; if (!fgets(line, sizeof line, list)) { platform_api->quit(); return; } char *k = strchr(line, '|'); *k++ = 0; snprintf(path, sizeof path, "%s", line); sscanf(k, "s%d t%f h%d", &step_, &to, &words_shown); take_step(step_ - 1); common[CAMERA] = STILL; const float r = rates[common[RATE]] ? rates[common[RATE]] : 60; now_ = to - 3.0f; common[SPEED] = 3; for (float t = 0; t < 3; t += 1 / r) step_world(1 / r); held = 0, is_waiting = true; ((cog_visibility *)ecs_api->entity_write(ui_world, ui_root, scene_api->visibility_component()))->visible = words_shown; }
    if (++held < 20) return; is_read_asked = true; if (!read_back.id || gfx_api->readback_poll(read_back) != COG_GFX_READBACK_READY) return;
    const cog_bytes data = gfx_api->readback_get_data(read_back); const cog_size size = gfx_api->readback_get_size(read_back); const bool is_bgra = gfx_api->get_screen_format() == COG_GFX_FORMAT_BGRA8_SRGB; FILE *f = fopen(path, "wb"); fprintf(f, "P6 %d %d 255\n", (int)size.w, (int)size.h);
    for (size_t i = 0; i < data.size; i += 4) { const uint8_t *q = (const uint8_t *)data.ptr + i; fwrite((uint8_t[]){q[is_bgra ? 2 : 0], q[1], q[is_bgra ? 0 : 2]}, 1, 3, f); } fclose(f); gfx_api->readback_close(read_back), read_back = (cog_gfx_readback){0}, is_read_asked = false, is_waiting = false;
}
int main(void) {
    cog_plugin_register_builtins(); cog_plugin_register_builtins_3d(); cog_decoder_register_builtins();
    core_api = cog_core_api_get(), platform_api = cog_platform_api_get(), fs_api = cog_fs_api_get(), gfx_api = cog_gfx_api_get(), ecs_api = cog_ecs_api_get(), scene_api = cog_scene_api_get(), ui_api = cog_ui_api_get(), mesh_anim_api = cog_mesh_anim_api_get();
    platform_api->set_window_title("cog: PROTOTYPE, trails"); platform_api->set_window_size((cog_size){1600, 900}); fs_api->mount_read_only(fs_api->create_pack("data.pack"), "", 10);
    ui_world = ecs_api->world_create(), ui_scene = scene_api->create(ui_world), ui = ui_api->create(ui_scene); figure_prefab = ecs_api->prefab_get("figure.glb"); ecs_api->prefabs_load(&figure_prefab, 1, true);
    memcpy(sets[0], settled, sizeof settled), memcpy(sets[1], settled, sizeof settled); trails_start(); make_controls(); platform_api->on_update(update, nullptr); platform_api->on_render(render, nullptr); cog_run(); return 0;
}
