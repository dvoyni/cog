// PROTOTYPE, throwaway, for cog #2566: the effects cog ships, judged by eye: fire, smoke, sparks, an explosion, dust,
// magic, rain and snow, by night, by day and in 2D. Two sets of settings, A and B, over one motion, in place by Tab or
// side by side by V. fx.h has the effects, trails.h the trails of cog #2565.
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#include <cog.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cog_core_api *core_api; static const cog_platform_api *platform_api; static const cog_fs_api *fs_api; static const cog_gfx_api *gfx_api;
static const cog_ecs_api *ecs_api; static const cog_scene_api *scene_api; static const cog_ui_api *ui_api;
#define NEW core_api->new_resource_id()
#define COUNT_OF(a) (sizeof(a) / sizeof *(a))
typedef cog_vec3 v3;
static v3 add(v3 a, v3 b) { return cog_vec3_add(a, b); }
static v3 mul(v3 a, float s) { return cog_vec3_scale(a, s); }
static constexpr float PI = 3.14159265f;
static constexpr cog_color WHITE = {255, 255, 255, 255};
#include "trails.h"
#include "fx.h"

// ---- the settings

typedef struct setting { const char *name; int count; const char *const *names; } setting;
#define NAMES(...) COUNT_OF(((const char *const[]){__VA_ARGS__})), (const char *const[]){__VA_ARGS__}
enum { LAYERS, SHAPES, FADE, LIT, NOISE, SOFT, LIGHT, SPARKS, AMOUNT, WHICH_FIRE, SET_SETTINGS };
static const setting set_settings[SET_SETTINGS] = {
    [LAYERS] = {"Layers", NAMES("the main one and smoke", "all")},
    [SHAPES] = {"Images", NAMES("one soft dot", "drawn shapes")},
    [FADE] = {"Smoke and flames go", NAMES("by fading", "eaten away")},
    [LIT] = {"Smoke and dust", NAMES("one brightness", "lit by the lights")},
    [NOISE] = {"Turbulence", NAMES("none", "on")},
    [SOFT] = {"Edge at the ground", NAMES("hard", "soft")},
    [LIGHT] = {"Brings a light", NAMES("no", "yes")},
    [SPARKS] = {"Sparks", NAMES("dots", "stretched sprites", "with trails")},
    [AMOUNT] = {"Particles", NAMES("half", "as picked", "twice")},
    [WHICH_FIRE] = {"Fire", NAMES("the first", "many soft puffs", "images that burn")},
};
static const int settled[SET_SETTINGS] = {[WHICH_FIRE] = 2, [LAYERS] = 1, 1, 1, 1, 1, 1, 1, 1, 1};
static int sets[2][SET_SETTINGS];
enum { SHOW, PLACE, SPEED, RATE, TIME, CAMERA, COMMON_SETTINGS };
enum { SHOW_A, SHOW_B, SHOW_BOTH };
enum { ALL, AT_FIRE, AT_SMOKE, AT_SPARKS, AT_EXPLOSION, AT_DUST, AT_MAGIC, IN_RAIN, IN_SNOW, TINTS, FLAT_2D, PLACE_COUNT };
enum { NIGHT, DAY };
enum { STILL, SWAYS, FREE };
static const setting common_settings[COMMON_SETTINGS] = {
    [SHOW] = {"Show", NAMES("A", "B", "A | B")},
    [PLACE] = {"Place", NAMES("all", "fire", "smoke", "sparks", "explosion", "dust", "magic", "rain", "snow", "tints and sizes", "2D")},
    [SPEED] = {"Speed", NAMES("1", "1/4", "1/12", "stopped")},
    [RATE] = {"Frames a second", NAMES("the screen's", "60", "30", "20")},
    [TIME] = {"Light", NAMES("night", "day")},
    [CAMERA] = {"Camera", NAMES("still", "sways", "yours")},
};
static const float speeds[] = {1, .25f, 1 / 12.f, 0}, rates[] = {0, 60, 30, 20};
static int common[COMMON_SETTINGS] = {[SHOW] = SHOW_BOTH, [CAMERA] = SWAYS};

typedef struct change { int setting, value; } change;
typedef struct step { const char *text; int place, show, speed, time; change a[4], b[4]; } step;
static const step steps[] = {
    {"All of it by night. Space: next step. C: the settings of A and B. T: slower. W A S D, Q, E and a drag fly.", ALL, SHOW_B, 0, NIGHT},
    {"All of it by day.", ALL, SHOW_B, 0, DAY},
    {"The fire anew. A: as it was. B: flames whose images burn, from a small simulation.", AT_FIRE, SHOW_BOTH, 0, NIGHT, .a = {{WHICH_FIRE + 1, 0}}},
    {"The fire anew. A: many soft puffs, with no new images. B: images that burn.", AT_FIRE, SHOW_BOTH, 0, NIGHT, .a = {{WHICH_FIRE + 1, 1}}},
    {"The same by day.", AT_FIRE, SHOW_BOTH, 0, DAY, .a = {{WHICH_FIRE + 1, 1}}},
    {"Smoke by day. A: it only fades. B: its thin parts go first, so it breaks up.", AT_SMOKE, SHOW_BOTH, 0, DAY, .a = {{FADE + 1, 0}}},
    {"Smoke by day. A: no turbulence. B: turbulence.", AT_SMOKE, SHOW_BOTH, 0, DAY, .a = {{NOISE + 1, 0}}},
    {"Smoke by night, a fire beside it. A: one brightness. B: lit by what is round it, in the shade dark.", AT_SMOKE, SHOW_BOTH, 0, NIGHT, .a = {{LIT + 1, 0}}},
    {"Sparks. A: dots. B: sprites stretched along their flight.", AT_SPARKS, SHOW_BOTH, 0, NIGHT, .a = {{SPARKS + 1, 0}}},
    {"Sparks. A: stretched sprites. B: each with a real trail, which bends with its path and costs more.", AT_SPARKS, SHOW_BOTH, 0, NIGHT, .b = {{SPARKS + 1, 2}}},
    {"The same, four times slower.", AT_SPARKS, SHOW_BOTH, 1, NIGHT, .b = {{SPARKS + 1, 2}}},
    {"An explosion by night. A: the fireball and smoke alone. B: a flash, a ring, sparks and a light too.", AT_EXPLOSION, SHOW_BOTH, 0, NIGHT, .a = {{LAYERS + 1, 0}, {LIGHT + 1, 0}}},
    {"An explosion by day.", AT_EXPLOSION, SHOW_B, 0, DAY},
    {"Dust as a ball lands. A: it cuts the ground by a hard line. B: soft edges.", AT_DUST, SHOW_BOTH, 0, DAY, .a = {{SOFT + 1, 0}}},
    {"Magic: a glow that stays, and a pickup that bursts.", AT_MAGIC, SHOW_B, 0, NIGHT},
    {"Rain.", IN_RAIN, SHOW_B, 0, DAY},
    {"Snow.", IN_SNOW, SHOW_B, 0, NIGHT},
    {"One fire at three sizes by its emitter's scale, a fire with colours of its own, and smoke with a tint.", TINTS, SHOW_B, 0, NIGHT},
    {"The same effects in 2D, 70 pixels a metre, with no light and no soft edges.", FLAT_2D, SHOW_B, 0, NIGHT},
};
static int step_now;

// ---- what each place shows

typedef struct item { int effect; v3 p; float scale, every, late; v3 tint; float lean; bool is_recolored; } item;
#define ONE {1, 1, 1}
static const item items[PLACE_COUNT][9] = {
    [ALL] = {{FIRE, {-4.5f, 0, 0}, 1, 0, 0, ONE}, {SMOKE_COLUMN, {-8.5f, 0, -3}, 1, 0, 0, ONE}, {SPARKS_BURST, {-1.4f, .95f, .4f}, 1, .8f, 0, ONE}, {EXPLOSION, {6.5f, .3f, -4}, 1, 3.4f, 0, ONE}, {MAGIC, {1.6f, 0, 1}, 1, 0, 0, ONE}, {PICKUP, {3.6f, 1, 1.6f}, 1, 1.5f, .4f, ONE}, {DUST, {5.6f, 0, 2}, 1, 1.2f, .6f, ONE}, {MUZZLE, {8.3f, 1.3f, 1}, 1, .35f, 0, ONE, -PI / 2}},
    [AT_FIRE] = {{FIRE, {0, 0, 0}, 1, 0, 0, ONE}}, [AT_SMOKE] = {{SMOKE_COLUMN, {0, 0, 0}, 1, 0, 0, ONE}, {FIRE, {-1.9f, 0, .6f}, .8f, 0, 0, ONE}}, [AT_SPARKS] = {{SPARKS_BURST, {-1.4f, .95f, .4f}, 1, .8f, 0, ONE}},
    [AT_EXPLOSION] = {{EXPLOSION, {0, .3f, -2}, 1, 3.2f, 0, ONE}}, [AT_DUST] = {{DUST, {0, 0, .6f}, 1, 1.2f, .6f, ONE}}, [AT_MAGIC] = {{MAGIC, {5.3f, 0, 0}, 1, 0, 0, ONE}, {PICKUP, {7.3f, 1, .3f}, 1, 1.4f, 0, ONE}},
    [IN_RAIN] = {{SMOKE_COLUMN, {-5, 0, -4}, 1, 0, 0, ONE}}, [IN_SNOW] = {{FIRE, {-4.5f, 0, 0}, 1, 0, 0, ONE}},
    [TINTS] = {{FIRE, {4.9f, 0, 0}, .4f, 0, 0, ONE}, {FIRE, {6.4f, 0, 0}, 1, 0, 0, ONE}, {FIRE, {12.6f, 0, -2}, 2.2f, 0, 0, ONE}, {FIRE, {8.3f, 0, 0}, 1, 0, 0, {.25f, .5f, 1}, 0, true}, {SMOKE_COLUMN, {10, 0, .3f}, .6f, 0, 0, {1, .35f, .3f}}},
    [FLAT_2D] = {{FIRE, {-560, -250, 0}, 70, 0, 0, ONE}, {SMOKE_COLUMN, {-360, -250, 0}, 70, 0, 0, ONE}, {SPARKS_BURST, {-170, -130, 0}, 70, .8f, 0, ONE}, {MAGIC, {40, -250, 0}, 70, 0, 0, ONE}, {PICKUP, {210, -130, 0}, 70, 1.3f, .3f, ONE}, {EXPLOSION, {440, -180, 0}, 50, 3, 0, ONE}, {DUST, {650, -250, 0}, 70, 1.2f, .6f, ONE}, {MUZZLE, {-60, 180, 0}, 70, .35f, 0, ONE, -PI / 2}},
};

// ---- the yard and the 2D place

typedef struct place { v3 eye; float yaw, pitch; } place;
static const place places[PLACE_COUNT] = {
    [ALL] = {{0, 2.6f, 10.5f}, 0, -.02f}, [AT_FIRE] = {{0, 1.6f, 5}, 0, -.06f}, [AT_SMOKE] = {{.3f, 2.2f, 7.5f}, 0, .1f}, [AT_SPARKS] = {{-1.4f, 1.5f, 4.2f}, 0, -.06f}, [AT_EXPLOSION] = {{0, 2.2f, 9.5f}, 0, 0}, [AT_DUST] = {{0, 1.3f, 3.6f}, 0, -.24f},
    [AT_MAGIC] = {{6.2f, 1.6f, 4.6f}, 0, -.1f}, [IN_RAIN] = {{0, 1.8f, 7}, 0, .02f}, [IN_SNOW] = {{-3, 1.8f, 6}, 0, .02f}, [TINTS] = {{8, 2.2f, 8.5f}, 0, -.02f}, [FLAT_2D] = {{0, 0, 0}, 0, 0}};
static cog_world world, flat_world, ui_world; static cog_scene scene, flat_scene, ui_scene; static cog_ui ui; static cog_entity ui_camera, cameras[2], flat_cameras[2];
static v3 eye; static float yaw, pitch; static double place_seconds; static bool is_ready, is_hidden;
static cog_mesh ball, cube, quads; static cog_material metal, orange, dark, stone, ground, wood, fx_materials[2]; static cog_gfx_buffer fx_buffers[2]; static cog_gfx_texture images, flames;
static cog_entity sun, balls[2]; static cog_prefab prefabs[2];
static void submit(cog_world w, cog_command_buffer buffer) { ecs_api->world_submit(w, buffer); ecs_api->world_drain_buffers(w); }
static cog_entity put(cog_world w, const cog_component *components, const void *const *values, uint32_t count) { cog_entity e; const cog_command_buffer b = ecs_api->world_get_command_buffer(w); ecs_api->command_buffer_create_entities(b, 1, components, values, count, &e); submit(w, b); return e; }
static cog_transform at(v3 p, float yaw_, v3 scale) { return (cog_transform){p, cog_quat_from_euler(0, yaw_, 0), scale}; }
static uint32_t layers_now = 7;
static cog_entity put_mesh(cog_world w, cog_transform t, cog_mesh mesh, cog_material material) { return put(w, (cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(), scene_api->visibility_component()}, (const void *[]){&t, &mesh, &material, &(cog_visibility){true, layers_now}}, 4); }
static cog_transform *move(cog_world w, cog_entity e) { return ecs_api->entity_write(w, e, scene_api->transform_component()); }
static cog_material make_material(const char *shader, float r, float g, float b, float glow) {
    return scene_api->material_create(NEW, &(cog_material_desc){.shader = gfx_api->shader_get(shader), .vars = (cog_material_var[]){{"base_color", (float[]){r, g, b, 1}, 4}, {"roughness", (float[]){.8f}, 1}, {"emissive", (float[]){r * glow, g * glow, b * glow}, 3}}, .var_count = strstr(shader, "unlit") ? 1 : 3});
}

static void show_in(cog_entity e, uint32_t layers, cog_command_buffer b) { const cog_visibility v = {true, layers}; ecs_api->command_buffer_set_or_add(b, &e, 1, scene_api->visibility_component(), &v); for (cog_entity c = scene_api->node_get_first_child(world, e); c.generation; c = scene_api->node_get_next_sibling(world, c)) show_in(c, layers, b); }
static void put_prefab(cog_prefab prefab, cog_transform t) {
    cog_entity root; cog_command_buffer b = ecs_api->world_get_command_buffer(world); ecs_api->command_buffer_instantiate_prefab(b, &(cog_prefab_copies){.prefab = prefab, .count = 1, .components = (const cog_component[]){scene_api->transform_component()}, .values = (const void *const[]){&t}, .component_count = 1, .roots = &root}); submit(world, b);
    b = ecs_api->world_get_command_buffer(world); show_in(root, layers_now, b); submit(world, b);
}
static void put_rect(float x, float y, float w, float h, cog_color c, int order) { cog_sprite s = {gfx_api->sprite_get("cog:sprites/white"), {w, h}, c}; const cog_transform t = at((v3){x, y, 0}, 0, (v3)ONE); put(flat_world, (cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), scene_api->draw_order_component(), scene_api->visibility_component()}, (const void *[]){&t, &s, &(cog_draw_order){order}, &(cog_visibility){true, 7}}, 4); }
static void build(void) {
    cube = scene_api->mesh_get("cog:meshes/cube"), ball = scene_api->mesh_get("cog:meshes/sphere");
    metal = make_material("cog:shaders/lit", .55f, .58f, .62f, 0), orange = make_material("cog:shaders/lit", .9f, .35f, .1f, 0), dark = make_material("cog:shaders/lit", .05f, .06f, .08f, 0), stone = make_material("cog:shaders/lit", .30f, .28f, .26f, 0), ground = make_material("cog:shaders/lit", .20f, .20f, .16f, 0), wood = make_material("cog:shaders/lit", .16f, .09f, .05f, 0);
    world = ecs_api->world_create(), scene = scene_api->create(world);
    const cog_transform light_at = {{0}, cog_quat_from_euler(-.8f, .7f, 0), ONE}; const cog_light light = {.type = COG_LIGHT_DIRECTIONAL, .color = ONE, .intensity = 1, .layers = 7, .cast_shadows = true};
    sun = put(world, (cog_component[]){scene_api->transform_component(), scene_api->light_component()}, (const void *[]){&light_at, &light}, 2);
    for (int set = 0; set < 2; set++) { layers_now = 2u << set;
        put_mesh(world, at((v3){0, -.5f, 0}, 0, (v3){200, 1, 200}), cube, ground);
        for (int i = 0; i < 9; i++) put_mesh(world, at((v3){-20 + 5.f * i, 1.1f + .3f * (i % 3), -8}, 0, (v3){4.6f, 2.2f + .6f * (i % 3), .6f}), cube, stone);
        for (int i = 0; i < 3; i++) put_mesh(world, (cog_transform){{-4.5f, .1f, 0}, cog_quat_from_euler(.12f, 2.1f * i, 0), {.12f, .12f, .9f}}, cube, wood), put_mesh(world, (cog_transform){{0, .1f, 0}, cog_quat_from_euler(.12f, 2.1f * i, 0), {.1f, .1f, .5f}}, cube, wood);
        put_mesh(world, at((v3){-1.4f, .45f, .2f}, .2f, (v3){.7f, .9f, .45f}), cube, metal), put_mesh(world, at((v3){3.2f, .5f, -1.2f}, .5f, (v3){1, 1, 1}), cube, wood), put_mesh(world, at((v3){-2.6f, .35f, -1.8f}, .2f, (v3){.7f, .7f, .7f}), cube, wood);
        balls[set] = put_mesh(world, at((v3){0, -9, 0}, 0, (v3){.36f, .36f, .36f}), ball, orange);
        put_prefab(prefabs[0], at((v3){1.5f, 0, -.7f}, -.4f, (v3)ONE)); for (int i = 0; i < 5; i++) put_prefab(prefabs[1], at((v3){-13 + 6.3f * i, 0, -10.5f - 2.f * (i % 2)}, 1.f * i, (v3)ONE)); }
    flat_world = ecs_api->world_create(), flat_scene = scene_api->create(flat_world); put_rect(0, -350, 1800, 200, (cog_color){44, 52, 66, 255}, 0); put_rect(0, -253, 1800, 6, (cog_color){92, 108, 120, 255}, 1); for (int i = 0; i < 12; i++) put_rect(-800 + 145.f * i, -175 + 20.f * (i % 3), 110, 150 + 40.f * (i % 3), (cog_color){28, 34, 52, 255}, -1); put_rect(-100, 180, 60, 14, (cog_color){150, 155, 165, 255}, 1);
    static v3 v[MOST_PARTICLES * 4]; static uint32_t x[MOST_PARTICLES * 6]; for (uint32_t i = 0; i < MOST_PARTICLES; i++) { for (uint32_t c = 0; c < 4; c++) v[i * 4 + c] = (v3){c & 1 ? 1 : -1, c >> 1 ? 1 : -1, (float)i}; const uint32_t q[6] = {0, 1, 2, 2, 1, 3}; for (uint32_t c = 0; c < 6; c++) x[i * 6 + c] = i * 4 + q[c]; }
    quads = scene_api->mesh_create(NEW, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, (cog_bytes){v, sizeof v}, (cog_bytes){x, sizeof x});
    const cog_gfx_shader shader = gfx_api->shader_create(NEW, fx_wgsl, nullptr, 0); const cog_transform none = at((v3){0}, 0, (v3)ONE); const cog_local_bounds bounds = {{{-900, -500, -900}, {900, 500, 900}}};
    for (int set = 0; set < 2; set++) { fx_buffers[set] = gfx_api->buffer_create(NEW, COG_GFX_BUFFER_STORAGE, (cog_bytes){gpu, sizeof gpu}); fx_materials[set] = scene_api->material_create(NEW, &(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_PREMULTIPLIED, .cull = COG_GFX_CULL_NONE, .no_depth_write = true}); scene_api->material_set_binding(fx_materials[set], "particles", (cog_gfx_bind){.buffer = fx_buffers[set]}); scene_api->material_set_binding(fx_materials[set], "images", (cog_gfx_bind){.texture = images}); scene_api->material_set_binding(fx_materials[set], "flames", (cog_gfx_bind){.texture = flames});
        for (int w = 0; w < 2; w++) put(w ? flat_world : world, (cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(), scene_api->local_bounds_component(), scene_api->visibility_component(), scene_api->draw_order_component()}, (const void *[]){&none, &quads, &fx_materials[set], &bounds, &(cog_visibility){true, 2u << set}, &(cog_draw_order){w ? 5 : 0}}, 6); }
}

// ---- the effects, run

static float now_, waits[9]; static double live_ms, fill_ms; static uint32_t shown;
static choice choose(int set) { const int *s = sets[set]; return (choice){s[SHAPES], s[FADE], s[LIT], s[NOISE], s[SOFT], s[LIGHT], !s[LAYERS], s[SPARKS], (const float[]){.5f, 1, 2}[s[AMOUNT]]}; }
static void forget(void) {   // everything begins again
    for (int w = 0; w < 2; w++) { const cog_world of = w ? flat_world : world; const cog_command_buffer b = ecs_api->world_get_command_buffer(of); for (uint32_t i = 0; i < trail_end; i++) if (trails[i].is_used && trails[i].world.id == of.id) trail_end_now(&trails[i], b);
        for (int set = 0; set < 2; set++) { pool *l = &pools[w][set]; for (int k = 0; k < MOST_EMITTERS; k++) if (l->emitters[k].light.generation) ecs_api->command_buffer_destroy_entities(b, &l->emitters[k].light, 1); memset(l->emitters, 0, sizeof l->emitters), l->count = 0, l->state = 77, l->set = set; } submit(of, b); }
    trail_end = 0; for (int i = 0; i < 9; i++) waits[i] = -1;
}
static void step_effects(float by, bool with_trails) {
    const int p = common[PLACE], w = p == FLAT_2D; now_ += by;
    for (int i = 0; i < 9 && items[p][i].scale; i++) { const item *m = &items[p][i]; bool is_due = false; if (waits[i] < 0) waits[i] = m->every ? m->late : 1e9f, is_due = !m->every; else if (m->every && (waits[i] -= by) <= 0) waits[i] += m->every, is_due = true; if (!is_due) continue;
        for (int set = 0; set < 2; set++) { const choice c = choose(set); emitter *e = emit(&pools[w][set], &c, m->effect != FIRE || sets[set][WHICH_FIRE] == 2 ? m->effect : sets[set][WHICH_FIRE] ? FIRE_PUFFS : FIRE_FIRST, m->p, cog_quat_from_euler(0, 0, m->lean), m->scale, m->tint); if (e) e->is_flat_world = w, e->is_recolored = m->is_recolored; } }
    for (int set = 0; set < 2; set++) { const choice c = choose(set); pool *l = &pools[w][set]; run_emitters(l, &c, by, now_);
        if (with_trails && c.sparks == WITH_TRAILS) for (uint32_t i = 0; i < l->count; i++) { particle *q = &l->particles[i]; if (!q->of->along || !q->of->burst) continue; const float s = q->scale; if (!q->trail) q->trail = trail_make(w ? flat_world : world, (look){.seconds = q->of->along * 1.2f, .width = q->size * 1.3f, .end_width = q->size * .2f, .least = .03f * s, .is_smoothed = true, .is_drawn_in = true, .is_rounded = true, .outlives = true, .image = LINE, .head = {1, .8f, .45f, 1}, .tail = {1, .3f, .05f, .2f}}, 2u << set, 6, 24); if (q->trail) trail_feed(q->trail, now_, q->p, (v3){0}); } }
}
static void bring_lights(void) {
    for (int set = 0; set < 2; set++) { const choice c = choose(set); pool *l = &pools[0][set]; cog_command_buffer b = ecs_api->world_get_command_buffer(world); bool is_changed = false;
        for (int k = 0; k < MOST_EMITTERS; k++) { emitter *e = &l->emitters[k]; const layer *y = nullptr; for (int i = 0; e->of && i < MOST_LAYERS; i++) if (e->of->layers[i].light_range) y = &e->of->layers[i]; const bool is_on = e->is_used && y && c.has_lights && (!y->duration || e->time < y->duration);
            if (!is_on) { if (e->light.generation) ecs_api->command_buffer_destroy_entities(b, &e->light, 1), e->light = (cog_entity){0}, is_changed = true; continue; }
            const float n = now_ * 7 + (float)k * 3, shakes = y->flicker * .28f * (sinf(n) * .5f + sinf(n * 2.3f + 1) * .3f + sinf(n * 4.1f) * .2f), fades = y->duration ? 1 - e->time / y->duration : 1, range = y->light_range * e->scale; const v3 color = e->is_recolored ? e->tint : y->light;
            const cog_transform t = at(add(add(e->p, mul(y->from, e->scale)), (v3){.05f * sinf(n * 1.3f), .04f * sinf(n * 1.9f), .05f * sinf(n * .9f)}), 0, (v3)ONE); const cog_light light = {.type = COG_LIGHT_POINT, .color = color, .intensity = range * range * .2f * (1 + shakes) * fades * fades, .range = range * 1.6f, .layers = 2u << set};
            if (!e->light.generation) ecs_api->command_buffer_create_entities(b, 1, (const cog_component[]){scene_api->transform_component(), scene_api->light_component()}, (const void *const[]){&t, &light}, 2, &e->light), is_changed = true; else *move(world, e->light) = t, *(cog_light *)ecs_api->entity_write(world, e->light, scene_api->light_component()) = light; }
        ecs_api->world_submit(world, b); if (is_changed) ecs_api->world_drain_buffers(world); }
}
static void upload(float by) {
    const int p = common[PLACE]; const bool w = p == FLAT_2D; static gpu_particle sorted[MOST_PARTICLES]; static uint32_t before[2];
    for (int set = 0; set < 2; set++) { const choice c = choose(set); uint32_t n = fill_gpu(&pools[w][set], &c, eye, w, 0); if (p == IN_RAIN || p == IN_SNOW) n = put_weather(n, p == IN_RAIN ? 1 : 2, eye, now_, by, c.amount, !set);
        for (uint32_t i = 0; i < n; i++) places_[i] = i; qsort(places_, n, sizeof *places_, compare_depths); for (uint32_t i = 0; i < n; i++) sorted[i] = gpu[places_[i]], sorted[i].flags |= (2u << set) << 8;
        uint32_t end = n > before[set] ? n : before[set]; memset(sorted + n, 0, (end - n) * sizeof *sorted); before[set] = n; shown = n; if (end) gfx_api->buffer_update(fx_buffers[set], 0, (cog_bytes){sorted, end * sizeof *sorted}); }
    // the ball that raises the dust: on the ground at each burst
    const int at_ = p == ALL ? 6 : p == AT_DUST ? 0 : -1; for (int set = 0; set < 2; set++) { cog_transform *t = move(world, balls[set]); if (at_ < 0) { t->position.y = -9; continue; } const item *m = &items[p][at_]; const float u = 1 - waits[at_] / m->every; t->position = add(m->p, (v3){0, .18f + 6 * u * (1 - u) * 1.1f, 0}); }
}
static void set_time(void) { const bool is_day = common[TIME] == DAY; scene_api->set_ambient_light(scene, is_day ? (v3){.34f, .40f, .50f} : (v3){.035f, .045f, .075f}); cog_light *l = ecs_api->entity_write(world, sun, scene_api->light_component()); l->color = is_day ? (v3){1, .93f, .8f} : (v3){.5f, .65f, 1}, l->intensity = is_day ? 2.6f : .22f; }

static cog_size target_size = {1600, 900};
// ---- drawing

static bool is_read_asked; static cog_gfx_readback read_back; 
static void render(void *, cog_gfx_texture target) {
    if (is_read_asked && !read_back.id) read_back = gfx_api->read_frame();
    const cog_size size = gfx_api->target_size(); if (!is_ready || size.h <= 0) return; target_size = size;
    scene_api->render_forward(common[PLACE] == FLAT_2D ? flat_scene : scene, target); scene_api->render_forward(ui_scene, target);
}
static void set_cameras(void) {   // each half of the screen, or one of them alone
    for (int w = 0; w < 2; w++) { const cog_world of = w ? flat_world : world; cog_entity *c = w ? flat_cameras : cameras; const cog_command_buffer b = ecs_api->world_get_command_buffer(of);
        for (int set = 0; set < 2; set++) { if (c[set].generation) ecs_api->command_buffer_destroy_entities(b, &c[set], 1), c[set] = (cog_entity){0}; if (common[SHOW] != SHOW_BOTH && common[SHOW] != set) continue; const cog_transform t = at(eye, 0, (v3){1, 1, 1});
            cog_camera camera = {.projection = w ? COG_CAMERA_ORTHOGRAPHIC : COG_CAMERA_PERSPECTIVE, .height = w ? 900 : 0, .fov_y = 1, .layers = 2u << set, .order = set, .clear_color = w ? (cog_color){12, 14, 26, 255} : (common[TIME] == DAY ? (cog_color){150, 178, 205, 255} : (cog_color){12, 15, 30, 255})}; if (common[SHOW] == SHOW_BOTH) camera.viewport = (cog_rect){set ? .501f : 0, 0, .499f, 1};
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
// Everything begins again, and what burns has burned for a while.
static void begin(void) { forget(), set_time(); for (int i = 0; i < 180; i++) step_effects(1 / 30.f, false); }
static void take_step(int to) {
    step_now = (to + (int)COUNT_OF(steps)) % (int)COUNT_OF(steps); const step *s = &steps[step_now]; common[PLACE] = s->place, common[SHOW] = s->show, common[SPEED] = s->speed, common[RATE] = 0, common[TIME] = s->time;
    for (int set = 0; set < 2; set++) { memcpy(sets[set], settled, sizeof settled); for (int i = 0; i < 4; i++) { const change c = set ? s->b[i] : s->a[i]; if (c.setting) sets[set][c.setting - 1] = c.value; } }
    enter_place(), begin(), set_cameras(); char text[400]; snprintf(text, sizeof text, "%d of %d. %s", step_now + 1, (int)COUNT_OF(steps), s->text); gfx_api->text_update(words, text, &large); for (int i = 0; i < button_count; i++) name_button(&buttons[i]);
}
static void changed(const int *value) { if (value == &common[PLACE]) enter_place(); if (value == &common[SHOW] || value == &common[TIME]) set_cameras(); if (value == &common[TIME]) set_time(); if (value == &common[PLACE] || value < common || value >= common + COMMON_SETTINGS) begin(); for (int i = 0; i < button_count; i++) name_button(&buttons[i]); }
static void set_common(int which, int value) { common[which] = value; changed(&common[which]); }
static void answer_controls(void) {
    uint32_t count; const cog_ui_interaction *told = ui_api->get_interactions(ui, &count); const auto pressed = platform_api->is_key_pressed; const bool is_back = platform_api->is_key_down(COG_KEY_LEFT_SHIFT) || platform_api->is_key_down(COG_KEY_RIGHT_SHIFT);
    for (uint32_t i = 0; i < count; i++) { if (told[i].kind != COG_UI_CLICK) continue;
        for (int k = 0; k < button_count; k++) if (cog_entity_equal(told[i].entity, buttons[k].entity)) { button *b = &buttons[k]; *b->value = (*b->value + (is_back ? -1 : 1) + b->of->count) % b->of->count; changed(b->value); break; }
        if (cog_entity_equal(told[i].entity, next_button)) { take_step(step_now + 1); break; } if (cog_entity_equal(told[i].entity, back_button)) { take_step(step_now - 1); break; } }
    if (pressed(COG_KEY_SPACE)) take_step(step_now + (is_back ? -1 : 1)); if (pressed(COG_KEY_BACKSPACE)) take_step(step_now - 1); if (pressed(COG_KEY_TAB)) set_common(SHOW, common[SHOW] == SHOW_A ? SHOW_B : SHOW_A); if (pressed(COG_KEY_V)) set_common(SHOW, SHOW_BOTH);
    if (pressed(COG_KEY_T)) set_common(SPEED, (common[SPEED] + 1) % 4); if (pressed(COG_KEY_P)) set_common(SPEED, common[SPEED] == 3 ? 0 : 3); if (pressed(COG_KEY_R)) set_common(RATE, (common[RATE] + 1) % 4); if (pressed(COG_KEY_L)) set_common(TIME, !common[TIME]); if (pressed(COG_KEY_M)) set_common(CAMERA, (common[CAMERA] + 1) % 3);
    if (pressed(COG_KEY_C)) { cog_visibility *v = ecs_api->entity_write(ui_world, columns, scene_api->visibility_component()); v->visible = !v->visible; }
    if (pressed(COG_KEY_H)) is_hidden = !is_hidden, ((cog_visibility *)ecs_api->entity_write(ui_world, ui_root, scene_api->visibility_component()))->visible = !is_hidden; if (pressed(COG_KEY_ESCAPE)) platform_api->quit();
}
static void move_camera(float by) {
    const auto down = platform_api->is_key_down; static bool is_held; const float ahead = (float)(down(COG_KEY_W) || down(COG_KEY_UP)) - (float)(down(COG_KEY_S) || down(COG_KEY_DOWN)), across = (float)(down(COG_KEY_D) || down(COG_KEY_RIGHT)) - (float)(down(COG_KEY_A) || down(COG_KEY_LEFT)), rise = (float)down(COG_KEY_E) - (float)down(COG_KEY_Q);
    if (!platform_api->is_mouse_button_down(COG_MOUSE_LEFT)) is_held = false; else if (!is_held) is_held = platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT) && !ui_api->is_pointer_taken(ui);
    const cog_vec2 moved = is_held ? platform_api->get_mouse_delta() : (cog_vec2){0}; if (common[PLACE] != FLAT_2D && (ahead || across || rise || moved.x || moved.y) && common[CAMERA] != FREE) set_common(CAMERA, FREE);
    if (common[CAMERA] == FREE) { const float turn = 2.f / (float)platform_api->get_window_size().h; yaw += moved.x * turn, pitch = cog_clamp(pitch + moved.y * turn, -1.55f, 1.5f); eye = add(eye, mul(add(cog_quat_rotate(cog_quat_from_euler(pitch, yaw, 0), (v3){across, 0, -ahead}), (v3){0, rise, 0}), (down(COG_KEY_LEFT_SHIFT) ? 18 : 5) * by)); }
    v3 from = eye; float turned = yaw; if (common[CAMERA] == SWAYS) { const float a = .16f * sinf((float)place_seconds * .5f), far = common[PLACE] == ALL ? 13 : 5; from = add(eye, cog_quat_rotate(cog_quat_from_euler(0, yaw, 0), (v3){far * sinf(a), 0, -far * (1 - cosf(a))})), turned += a; }
    for (int i = 0; i < 2; i++) if (cameras[i].generation) *move(world, cameras[i]) = (cog_transform){from, cog_quat_from_euler(pitch, turned, 0), {1, 1, 1}};
}

// ---- the frame

static void step_world(float by) { step_effects(by, true); }
static void update(void *) {
    static double last, smoothed, since; const double now = core_api->get_time(), by = last ? fmin(now - last, .1) : 0; last = now; smoothed += (by - smoothed) * .05, since += by; ui_api->input(ui);
    if (!is_ready) { if (ecs_api->prefab_get_state(prefabs[0], true) == COG_RESOURCE_READY && ecs_api->prefab_get_state(prefabs[1], true) == COG_RESOURCE_READY && gfx_api->texture_get_state(images) == COG_RESOURCE_READY && gfx_api->texture_get_state(flames) == COG_RESOURCE_READY) build(), is_ready = true, take_step(getenv("LOOK_STEP") ? atoi(getenv("LOOK_STEP")) - 1 : 0), core_api->log(COG_LOG_INFO, "loaded"); ui_api->update(ui), scene_api->update(ui_scene); return; }
    answer_controls(); place_seconds += by; static double owed; const float rate = rates[common[RATE]], speed = speeds[common[SPEED]]; const float was = now_; double start = core_api->get_time();
    if (!rate) { if (speed) step_world((float)by * speed); } else { owed += by * (double)speed; while (owed >= 1 / (double)rate) owed -= 1 / (double)rate, step_world(1 / rate); }
    live_ms = (core_api->get_time() - start) * 1e3; move_camera((float)by); start = core_api->get_time(); if (common[PLACE] != FLAT_2D) bring_lights(); upload(now_ - was); fill_ms = (core_api->get_time() - start) * 1e3;
    point_count = 0; trails_build(common[PLACE] == FLAT_2D ? flat_world : world, now_, BY_BUFFER, eye); gfx_api->buffer_update(point_buffer, 0, (cog_bytes){points, point_count * sizeof *points});
    ui_api->update(ui); scene_api->update(ui_scene); scene_api->update(common[PLACE] == FLAT_2D ? flat_scene : scene);
    if (since > .3) { since = 0; char text[96]; snprintf(text, sizeof text, "%.1f ms a frame, %u particles, %.2f + %.2f ms", smoothed * 1e3, shown, live_ms, fill_ms); gfx_api->text_update(info, text, &small); }
    // LOOK_LIST, a file of lines "<path>|s<step> t<seconds> h<words>": pictures with no person, the motion stopped at that time.
    static FILE *list; static char path[300]; static bool is_waiting; static int held; const char *name = getenv("LOOK_LIST"); if (!name) return; static int words_shown, step_; static float to;
    if (!list && !(list = fopen(name, "r"))) { platform_api->quit(); return; }
    if (!is_waiting) { char line[400]; if (!fgets(line, sizeof line, list)) { platform_api->quit(); return; } char *k = strchr(line, '|'); *k++ = 0; snprintf(path, sizeof path, "%s", line); sscanf(k, "s%d t%f h%d", &step_, &to, &words_shown); take_step(step_ - 1); common[CAMERA] = STILL; const float r = rates[common[RATE]] ? rates[common[RATE]] : 60; common[SPEED] = 3; for (float t = 0; t < to; t += 1 / r) step_world(1 / r); held = 0, is_waiting = true; ((cog_visibility *)ecs_api->entity_write(ui_world, ui_root, scene_api->visibility_component()))->visible = words_shown; }
    if (++held < 20) return; is_read_asked = true; if (!read_back.id || gfx_api->readback_poll(read_back) != COG_GFX_READBACK_READY) return;
    const cog_bytes data = gfx_api->readback_get_data(read_back); const cog_size size = gfx_api->readback_get_size(read_back); const bool is_bgra = gfx_api->get_screen_format() == COG_GFX_FORMAT_BGRA8_SRGB; FILE *f = fopen(path, "wb"); fprintf(f, "P6 %d %d 255\n", (int)size.w, (int)size.h);
    for (size_t i = 0; i < data.size; i += 4) { const uint8_t *q = (const uint8_t *)data.ptr + i; fwrite((uint8_t[]){q[is_bgra ? 2 : 0], q[1], q[is_bgra ? 0 : 2]}, 1, 3, f); } fclose(f); gfx_api->readback_close(read_back), read_back = (cog_gfx_readback){0}, is_read_asked = false, is_waiting = false;
}
int main(void) {
    cog_plugin_register_builtins(); cog_plugin_register_builtins_3d(); cog_decoder_register_builtins();
    core_api = cog_core_api_get(), platform_api = cog_platform_api_get(), fs_api = cog_fs_api_get(), gfx_api = cog_gfx_api_get(), ecs_api = cog_ecs_api_get(), scene_api = cog_scene_api_get(), ui_api = cog_ui_api_get();
    platform_api->set_window_title("cog: PROTOTYPE, effects"); platform_api->set_window_size((cog_size){1600, 900}); fs_api->mount_read_only(fs_api->create_pack("data.pack"), "", 10);
    ui_world = ecs_api->world_create(), ui_scene = scene_api->create(ui_world), ui = ui_api->create(ui_scene); prefabs[0] = ecs_api->prefab_get("figure.glb"), prefabs[1] = ecs_api->prefab_get("tree.glb"); ecs_api->prefabs_load(prefabs, 2, true); images = gfx_api->texture_get("effects.png"), flames = gfx_api->texture_get("flames.png");
    memcpy(sets[0], settled, sizeof settled), memcpy(sets[1], settled, sizeof settled); trails_start(); make_controls(); platform_api->on_update(update, nullptr); platform_api->on_render(render, nullptr); cog_run(); return 0;
}
