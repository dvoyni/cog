// PROTOTYPE, throwaway, for cog #2550: how tone mapping, bloom and smooth edges look, and which settings are the
// default. Two sets of settings, A and B, each drawn through its own picture, and seen one after the other in place, or
// side by side. This branch's lit.wgsl cuts and fades by samples, every choice a number (include/look.h).
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#include <cog.h>
#include <look.h>
#include "land.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cog_core_api *core_api;
static const cog_platform_api *platform_api;
static const cog_fs_api *fs_api;
static const cog_gfx_api *gfx_api;
static const cog_ecs_api *ecs_api;
static const cog_scene_api *scene_api;
static const cog_terrain_api *terrain_api;
static const cog_ui_api *ui_api;
static const cog_mesh_anim_api *mesh_anim_api;
#define NEW core_api->new_resource_id()
#define COUNT_OF(a) (sizeof(a) / sizeof *(a))
typedef cog_vec3 v3;
static v3 add(v3 a, v3 b) { return cog_vec3_add(a, b); }
static v3 mul(v3 a, float s) { return cog_vec3_scale(a, s); }
static constexpr float PI = 3.14159265f;


// ---- the settings

typedef struct setting { const char *name; int count; const char *const *names; } setting;
#define NAMES(...) COUNT_OF(((const char *const[]){__VA_ARGS__})), (const char *const[]){__VA_ARGS__}
enum { CURVE, COLOURS, EXPOSURE, BLOOM, STRENGTH, WIDTH, STEADY, SAMPLES, RESOLVE, CUTS, FADES, NOISE, SCALE, FORMAT, SET_SETTINGS };
enum { KEPT, AGX, CUT, NEUTRAL, ACES, BLENDER };
enum { BY_PLACE = 8 };
static const float stops[] = {-3, -2, -1, 0, 1, 2, 3, 4, 0}, strengths[] = {.02f, .05f, .1f, .2f, .4f, 1}, scales[] = {1, .85f, .7f, .5f};
static const setting set_settings[SET_SETTINGS] = {
    [CURVE] = {"Curve", NAMES("Neutral, darks kept", "AgX", "cut, as today", "PBR Neutral", "ACES", "Blender's AgX table")},
    [COLOURS] = {"Colours after it", NAMES("as they come", "20 % stronger", "40 % stronger")},
    [EXPOSURE] = {"Exposure", NAMES("-3 stops", "-2", "-1", "0", "+1", "+2", "+3", "+4 stops", "by place")},
    [BLOOM] = {"Bloom", NAMES("none", "a share of all", "what is over 1")},
    [STRENGTH] = {"Bloom's strength", NAMES("2 %", "5 %", "10 %", "20 %", "40 %", "100 %")},
    [WIDTH] = {"Bloom's width", NAMES("3 levels, narrow", "4", "5", "6, medium", "7", "8 levels, wide")},
    [STEADY] = {"Bloom, tiny lights", NAMES("as they are", "held steady")},
    [SAMPLES] = {"Samples", NAMES("1", "4")},
    [RESOLVE] = {"Bright edges", NAMES("the GPU's mean", "weighted")},
    [CUTS] = {"Cut-outs", NAMES("whole pixels", "by samples")},
    [FADES] = {"Fading levels", NAMES("whole pixels", "by samples")},
    [NOISE] = {"Noise on rings", NAMES("none", "on")},
    [SCALE] = {"Scale", NAMES("1", "0.85", "0.7", "0.5")},
    [FORMAT] = {"Format", NAMES("RGBA16F", "RG11B10", "8 bits, as today")},
};
static const int settled[SET_SETTINGS] = {[CURVE] = KEPT, [EXPOSURE] = 3, [BLOOM] = 1, [STRENGTH] = 1, [WIDTH] = 3, [SAMPLES] = 1, [RESOLVE] = 1, [CUTS] = 1, [FADES] = 1, [NOISE] = 1};
static int sets[2][SET_SETTINGS];
enum { SHOW, PLACE, MOTION, SUN, LENS, COMMON_SETTINGS };
enum { SHOW_A, SHOW_B, SHOW_BOTH, SHOW_TWICE };
enum { STREET, NIGHT, MOUNTAINS, WOOD, STUDIO, EDGES, ROOM, MODEL, DUSK, PLACE_COUNT };
enum { STILL, WALK, LOOK, FREE };
static const float suns[] = {3, 8, 20, 40};
static const setting common_settings[COMMON_SETTINGS] = {
    [SHOW] = {"Show", NAMES("A", "B", "A | B", "the same part twice")},
    [PLACE] = {"Place", NAMES("street", "street at night", "mountains", "wood", "studio", "bright edges", "room and yard", "Khronos' lights", "dusk")},
    [MOTION] = {"Camera", NAMES("still", "moves", "looks around", "yours")},
    [SUN] = {"Sun", NAMES("3 degrees", "8 degrees", "20 degrees", "40 degrees")},
    [LENS] = {"Lens", NAMES("off", "on")},
};
static int common[COMMON_SETTINGS] = {[SHOW] = SHOW_A, [SUN] = 2};

// ---- the tour: what to look at, one question a step.
typedef struct change { int setting, value; } change;
// The camera begins at eye and goes to and fro along way at speed metres a second. sun_at: where the sun is, from straight ahead to the right, radians. focus: what the lens shows, a part of the picture.
typedef struct step { const char *text; int place, motion, sun, show, lens; cog_vec2 focus; change a[14], b[14]; v3 eye; float yaw, pitch; v3 way; float speed, sun_at; } step;
#include "tour.h"
static int step_now;
static cog_vec2 focus = {.5f, .5f};

static constexpr cog_color WHITE = {255, 255, 255, 255};

// ---- places: a world each

enum { MOST_WALKERS = 24, MOST_LAMPS = 16 };
typedef struct walker { cog_entity entity; v3 middle; float radius, speed, phase; v3 to; } walker;
typedef struct lamp { v3 at, to; float range, angle, power; cog_entity entity; v3 swing; } lamp;
typedef struct place {
    cog_world world; cog_scene scene; cog_entity camera, sun, sky;
    walker walkers[MOST_WALKERS]; int walker_count;
    lamp lamps[MOST_LAMPS]; int lamp_count;
    v3 eye; float yaw, pitch; v3 way; float tall, sun_yaw;
    float base;      // the ground, where fog by height is full
    bool is_built;
} place;
static place places[PLACE_COUNT];
static cog_world ui_world; static cog_scene ui_scene; static cog_ui ui; static cog_entity ui_camera;
static v3 eye, stand, to_sun; static float yaw, pitch, sun_yaw; static double place_seconds;
static bool is_hidden;

static void submit(cog_world world, cog_command_buffer buffer) { ecs_api->world_submit(world, buffer); ecs_api->world_drain_buffers(world); }
static cog_entity put(place *p, const cog_component *components, const void *const *values, uint32_t count) {
    cog_entity entity; const cog_command_buffer buffer = ecs_api->world_get_command_buffer(p->world);
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &entity); submit(p->world, buffer); return entity;
}
static cog_transform at(v3 position, float yaw_, float scale) { return (cog_transform){position, cog_quat_from_euler(0, yaw_, 0), {scale, scale, scale}}; }
static cog_quat turn_to(v3 from, v3 to) { const v3 d = cog_vec3_normalize(cog_vec3_sub(to, from)); return cog_quat_from_euler(asinf(d.y), atan2f(-d.x, -d.z), 0); }
static cog_entity put_mesh(place *p, cog_transform t, cog_mesh mesh, cog_material material) {
    return put(p, (cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component()}, (const void *[]){&t, &mesh, &material}, 3);
}

// ---- pictures and materials, made here

enum { PAVING, PLASTER, WOODEN, GRASS, ROOF, WIRE, METAL, PAINT_COUNT };
static cog_material paints[PAINT_COUNT];
static float noise(int x, int y, int n) { uint32_t h = (uint32_t)((x % n + n) % n) * 374761393u + (uint32_t)((y % n + n) % n) * 668265263u; h = (h ^ h >> 13) * 1274126177u; return (float)((h ^ h >> 16) & 0xffff) / 65535; }
static float smooth_noise(float x, float y, int n) {
    const int i = (int)floorf(x), j = (int)floorf(y); float u = x - (float)i, v = y - (float)j; u *= u * (3 - 2 * u), v *= v * (3 - 2 * v);
    return cog_lerp(cog_lerp(noise(i, j, n), noise(i + 1, j, n), u), cog_lerp(noise(i, j + 1, n), noise(i + 1, j + 1, n), u), v);
}
static void make_paints(void) {
    enum { N = 256 };
    static uint8_t pixels[N * N * 4];
    const cog_gfx_sampler sampler = gfx_api->sampler_create(NEW, &(cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_LINEAR, .mip_filter = COG_GFX_FILTER_LINEAR, .address = COG_GFX_ADDRESS_REPEAT, .anisotropy = 8});
    static const float colors[PAINT_COUNT][3] = {{.60f, .57f, .52f}, {.74f, .68f, .58f}, {.46f, .33f, .22f}, {.27f, .36f, .16f}, {.52f, .27f, .19f}, {.5f, .52f, .54f}, {.32f, .34f, .36f}};
    for (int paint = 0; paint < PAINT_COUNT; paint++) {
        for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
            const float fine = smooth_noise(x / 2.f, y / 2.f, N / 2), wide = smooth_noise(x / 32.f, y / 32.f, N / 32); float v = .82f + .12f * fine + .12f * wide, a = 1;
            if (paint == PAVING) { const int row = y / 64, across = (x + (row & 1) * 64) % 128; if (y % 64 < 2 || across < 2) v *= .62f; else v *= .92f + .14f * noise((x + (row & 1) * 64) / 128 + row * 7, row, 64); }
            if (paint == WOODEN) { if (x % 64 < 2) v *= .5f; v *= .8f + .3f * smooth_noise(x / 3.f, y / 64.f, 64); }
            if (paint == ROOF) { if (y % 32 < 4) v *= .6f; if ((x + (y / 32 & 1) * 16) % 32 < 2) v *= .75f; }
            if (paint == WIRE) { const int d = (x + y) % 32, e = (x - y + N) % 32; a = d < 3 || e < 3 ? 1 : 0; }
            for (int c = 0; c < 3; c++) pixels[(y * N + x) * 4 + c] = (uint8_t)(255 * cog_clamp(powf(colors[paint][c], 1 / 2.2f) * sqrtf(v), 0, 1));
            pixels[(y * N + x) * 4 + 3] = (uint8_t)(255 * a);
        }
        const cog_gfx_texture picture = gfx_api->texture_create(NEW, &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {N, N}, .mips = paint == WIRE ? 4 : COG_GFX_ALL_MIPS, .data = {pixels, sizeof pixels}});
        gfx_api->texture_generate_mips(picture);
        cog_material_desc desc = {.shader = gfx_api->shader_get("cog:shaders/lit"), .cull = paint == WIRE ? COG_GFX_CULL_NONE : COG_GFX_CULL_BACK, .alpha_cutoff = paint == WIRE ? .4f : 0,
            .vars = (cog_material_var[]){{"roughness", (float[]){paint == METAL ? .5f : .95f}, 1}}, .var_count = 1, .textures = (cog_material_texture[]){{"base_color_texture", picture}}, .texture_count = 1,
            .samplers = (cog_material_sampler[]){{"material_sampler", sampler}}, .sampler_count = 1};
        paints[paint] = scene_api->material_create(NEW, &desc);
    }
}
static const cog_mesh_layout layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X2}};
// A box standing on its middle, its pattern a metre to a metre over by. Turned inside out where is_inside, without the faces left out in without.
static cog_mesh make_box(v3 size, float by, bool is_inside, unsigned without) {
    float v[24][8]; uint32_t x[36], n = 0, m = 0;
    for (int face = 0; face < 6; face++) {
        if (without >> face & 1) continue;
        const int axis = face / 2, u = (axis + 1) % 3, w = (axis + 2) % 3; const float sign = face & 1 ? 1 : -1; const float s[3] = {size.x, size.y, size.z};
        for (int k = 0; k < 4; k++) {
            float q[3] = {0}, normal[3] = {0}; const float a = k & 1 ? .5f : -.5f, b = k & 2 ? .5f : -.5f;
            q[axis] = sign * s[axis] / 2, q[u] = a * s[u], q[w] = b * s[w]; normal[axis] = is_inside ? -sign : sign; q[1] += size.y / 2;
            const float tu = (axis == 0 ? q[2] : q[0]) / by, tv = (axis == 1 ? q[2] : -q[1]) / by;
            memcpy(v[n + (uint32_t)k], (float[]){q[0], q[1], q[2], normal[0], normal[1], normal[2], tu, tv}, sizeof *v);
        }
        const bool flip = (sign < 0) != is_inside; static const int order[2][6] = {{0, 1, 2, 2, 1, 3}, {0, 2, 1, 1, 2, 3}};
        for (int k = 0; k < 6; k++) x[m++] = n + (uint32_t)order[flip][k];
        n += 4;
    }
    return scene_api->mesh_create(NEW, layout, (cog_bytes){v, n * sizeof *v}, (cog_bytes){x, m * sizeof *x});
}
static cog_entity box(place *p, v3 where, v3 size, int paint, float yaw_) { return put_mesh(p, at(where, yaw_, 1), make_box(size, 2, false, 0), paints[paint]); }
static cog_mesh make_quad(float w, float h, float by) {   // upright, its foot's middle at 0
    const float v[4][8] = {{-w / 2, 0, 0, 0, 0, 1, 0, h / by}, {w / 2, 0, 0, 0, 0, 1, w / by, h / by}, {-w / 2, h, 0, 0, 0, 1, 0, 0}, {w / 2, h, 0, 0, 0, 1, w / by, 0}}; const uint32_t x[6] = {0, 1, 2, 2, 1, 3};
    return scene_api->mesh_create(NEW, layout, COG_BYTES(v), COG_BYTES(x));
}
static cog_mesh make_ball(void) {
    enum { U = 48, V = 24 }; static float v[(U + 1) * (V + 1)][8]; static uint32_t x[U * V * 6]; uint32_t m = 0;
    for (int j = 0; j <= V; j++) for (int i = 0; i <= U; i++) { const float a = 2 * PI * i / U, b = PI * j / V; const v3 n = {sinf(b) * cosf(a), cosf(b), -sinf(b) * sinf(a)}; memcpy(v[j * (U + 1) + i], (float[]){n.x, n.y, n.z, n.x, n.y, n.z, 4.f * i / U, 2.f * j / V}, 32); }
    for (uint32_t j = 0; j < V; j++) for (uint32_t i = 0; i < U; i++) { const uint32_t a = j * (U + 1) + i, b = a + U + 1; const uint32_t q[] = {a, b, a + 1, a + 1, b, b + 1}; memcpy(&x[m], q, sizeof q), m += 6; }
    return scene_api->mesh_create(NEW, layout, COG_BYTES(v), COG_BYTES(x));
}
static void put_ground(place *p, int paint, float side) {
    const float s = side / 2, t = side / 2; const float v[4][8] = {{-s, 0, s, 0, 1, 0, 0, t}, {s, 0, s, 0, 1, 0, t, t}, {s, 0, -s, 0, 1, 0, t, 0}, {-s, 0, -s, 0, 1, 0, 0, 0}}; const uint32_t x[6] = {0, 1, 2, 0, 2, 3};
    put_mesh(p, at((v3){0}, 0, 1), scene_api->mesh_create(NEW, layout, COG_BYTES(v), COG_BYTES(x)), paints[paint]);
}

// ---- the models

enum { M_STATUE, M_ROCK, M_GNOME, M_TREE, M_WALKER, M_LODTREE, M_PINE, M_STONE, M_KHRONOS, MODEL_COUNT };
static const char *const model_names[MODEL_COUNT] = {"statue.glb", "rock.glb", "gnome.glb", "tree.glb", "walker.glb", "lodtree.glb", "pine.glb", "stone.glb", "EmissiveStrengthTest.glb"};
static cog_prefab prefabs[MODEL_COUNT]; static cog_motion walk_motion, idle_motion;
static void put_models(place *p, int model, const cog_transform *transforms, uint32_t count, cog_entity *roots) {
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(p->world);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){.prefab = prefabs[model], .count = count, .components = (const cog_component[]){scene_api->transform_component()}, .values = (const void *const[]){transforms}, .component_count = 1, .roots = roots});
    submit(p->world, buffer);
}
static void put_model(place *p, int model, v3 where, float yaw_, float scale) { const cog_transform t = at(where, yaw_, scale); put_models(p, model, &t, 1, nullptr); }
// Walks round middle by radius, or to and fro between middle and to.
static void put_walker(place *p, v3 middle, float radius, float speed, float phase, v3 to) {
    walker *w = &p->walkers[p->walker_count++]; *w = (walker){.middle = middle, .radius = radius, .speed = speed, .phase = phase, .to = to};
    const cog_transform t = at(middle, 0, 1); put_models(p, M_WALKER, &t, 1, &w->entity);
    mesh_anim_api->motion_play(p->scene, w->entity, nullptr, speed ? walk_motion : idle_motion, COG_MOTION_LOOP, 0);
}
static void put_lamp(place *p, v3 from, v3 to, float range, float degrees, float power) {
    lamp *l = &p->lamps[p->lamp_count++]; *l = (lamp){from, to, range, degrees * PI / 180, power};
    const cog_transform t = {from, turn_to(from, to), {1, 1, 1}}; const cog_light light = {.type = COG_LIGHT_SPOT, .color = {1, .86f, .62f}, .intensity = power, .range = range, .inner_angle = l->angle * .55f, .outer_angle = l->angle, .cast_shadows = true, .layers = 1 | (uint32_t)p->lamp_count << 24};
    l->entity = put(p, (cog_component[]){scene_api->transform_component(), scene_api->light_component()}, (const void *[]){&t, &light}, 2);
}

// ---- what each place holds

static void put_pines(place *p, const cog_transform *trees, uint32_t t) {
    static cog_entity crowns[9000], roots[9000]; static cog_tint tints[9000]; const cog_entity crown = ecs_api->prefab_find(prefabs[M_PINE], (cog_entity){0}, "Crown"); const cog_command_buffer buffer = ecs_api->world_get_command_buffer(p->world);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){.prefab = prefabs[M_PINE], .count = t, .components = (const cog_component[]){scene_api->transform_component()}, .values = (const void *const[]){trees}, .component_count = 1, .roots = roots, .parts = &crown, .part_count = 1, .part_ids = crowns});
    submit(p->world, buffer); const cog_command_buffer more = ecs_api->world_get_command_buffer(p->world); for (uint32_t i = 0; i < t; i++) tints[i].color = (cog_color){(uint8_t)(58 + i % 5 * 8), (uint8_t)(92 + i % 5 * 8), 52, 255};
    ecs_api->command_buffer_set_or_add(more, crowns, t, scene_api->tint_component(), tints); submit(p->world, more);
}
static void build_mountains(place *p) {
    const cog_terrain land = create_land(core_api, terrain_api); const cog_transform none = at((v3){0}, 0, 1); const cog_material look = scene_api->material_get("looks/summer.material.json");
    put(p, (cog_component[]){scene_api->transform_component(), terrain_api->component(), scene_api->material_component()}, (const void *[]){&none, &land, &look}, 3);
    static v3 tried[30000]; static cog_terrain_point points[30000]; static cog_transform trees[9000], stones[400]; uint32_t t = 0, s = 0;
    for (int i = 0; i < 30000; i++) tried[i] = (v3){fmodf(.7548777f * i, 1) * 4096, 0, fmodf(.5698403f * i, 1) * 4096};
    for (int i = 0; i < 30000; i += 10000) terrain_api->get_points(p->world, tried + i, points + i, 10000);
    for (int i = 0; i < 30000; i++) { const cog_terrain_point *q = &points[i]; if (!q->terrain.generation) continue; const float size = 1.5f + 1.1f * fmodf(.618034f * i, 1);
        if (q->ground == 0 && q->normal.y > .85f && t < 9000 && land_noise(q->position.x / 260, q->position.z / 260, 7) > -.12f) { trees[t] = at(q->position, i, size); trees[t++].position.y -= .4f; } else if (i % 40 == 0 && s < 400) { stones[s] = at(q->position, i, 5 * size); stones[s++].position.y -= .3f; } }
    if (getenv("LOOK_MAP")) { FILE *f = fopen(getenv("LOOK_MAP"), "wb"); for (int z = 0; z < 256; z++) { static v3 a[256]; static cog_terrain_point b[256]; float h[256]; for (int x = 0; x < 256; x++) a[x] = (v3){x * 16.f, 0, z * 16.f}; terrain_api->get_points(p->world, a, b, 256); for (int x = 0; x < 256; x++) h[x] = b[x].position.y; fwrite(h, 4, 256, f); } fclose(f); }
    put_pines(p, trees, t), put_models(p, M_STONE, stones, s, nullptr); p->base = 100;
    p->eye = (v3){700, 215, 900}, p->yaw = -2.356f, p->pitch = -.05f, p->way = (v3){60, 0, 60};
}
static void build_street(place *p, bool is_night) {
    put_ground(p, PAVING, 1600); const int blocks = 20;
    for (int i = 0; i < blocks; i++) for (int side = -1; side <= 1; side += 2) {
        const float z = -10 - 24 * i, h = 8 + 12 * noise(i, side + 5, 99), w = 16 + 5 * noise(i, side + 9, 99), x = side * 15;
        box(p, (v3){x, 0, z}, (v3){12, h, w}, PLASTER, 0); box(p, (v3){x, h, z}, (v3){12.6f, .4f, w + .6f}, ROOF, 0);
        box(p, (v3){x - side * 6.6f, 2.9f, z}, (v3){1.6f, .12f, w * .6f}, ROOF, 0);                                // an awning
        for (int k = 0; k < 2; k++) box(p, (v3){x - side * 7.3f, 0, z + (k - .5f) * w * .55f}, (v3){.08f, 2.95f, .08f}, METAL, 0);
        for (int f = 1; f * 3.2f + 1.5f < h; f++) for (int k = -1; k <= 1; k++) box(p, (v3){x - side * 6.15f, f * 3.2f, z + k * w * .3f}, (v3){.5f, .15f, 1.8f}, PAVING, 0);   // sills
    }
    cog_transform trees[18]; for (int i = 0; i < 18; i++) trees[i] = at((v3){(i & 1 ? 1 : -1) * 5.3f, 0, -22 - 24.f * i}, i, .75f); if (!is_night) put_models(p, M_TREE, trees, 18, nullptr);
    for (int i = 0; i < 16; i++) { const float side = i & 1 ? 1 : -1, z = -4 - 11.f * i; box(p, (v3){side * 5.8f, 0, z}, (v3){.12f, 5.2f, .12f}, METAL, 0); box(p, (v3){side * 5.2f, 5.1f, z}, (v3){1.4f, .08f, .1f}, METAL, 0); box(p, (v3){side * 4.7f, 4.98f, z}, (v3){.5f, .06f, .3f}, METAL, 0);
        if (is_night) put_lamp(p, (v3){side * 4.7f, 4.95f, z}, (v3){side * 3.4f, 0, z}, 14, 62, 90); }
    for (int i = 0; i < 12; i++) put_walker(p, (v3){-3.6f + 2.4f * (i % 4), 0, -3 - 11 * i}, 0, 1.3f, 5 * i, (v3){-3.6f + 2.4f * (i % 4), 0, -33 - 11 * i});
    if (is_night) { put_model(p, M_STATUE, (v3){-2.4f, 1.21f, -5}, .4f, 1); put_model(p, M_ROCK, (v3){2.6f, 0, -14}, .5f, 11); put_model(p, M_GNOME, (v3){-1.9f, 0, -2.8f}, -.3f, 1.3f); }
    p->eye = (v3){0, 1.7f, 4}, p->pitch = -.05f, p->way = (v3){0, 0, -120}, p->sun_yaw = .9f;
}
static void build_wood(place *p) {
    put_ground(p, GRASS, 1200);  static cog_transform trees[420]; uint32_t n = 0;
    for (int i = 0; n < 420; i++) { const v3 where = {(fmodf(.7548777f * i, 1) - .5f) * 170, 0, -4 - fmodf(.5698403f * i, 1) * 260}; if (fabsf(where.x) > 3.5f) trees[n++] = at(where, i, .8f + .5f * fmodf(.618034f * i, 1)); }
    put_models(p, M_LODTREE, trees, n, nullptr); put_walker(p, (v3){-1.5f, 0, -4}, 0, 1.4f, 0, (v3){-1.5f, 0, -60});
    p->eye = (v3){0, 1.9f, 2}, p->pitch = -.06f, p->way = (v3){0, 0, -130}, p->sun_yaw = .8f;
}
// What circles about its middle: a small bright ball, or the fan's hub, which turns in place.
typedef struct mover { cog_entity entity; v3 middle; float radius, speed, phase, scale; } mover;
static mover movers[PLACE_COUNT][12]; static int mover_counts[PLACE_COUNT];
static cog_material make_glow(float r, float g, float b, float power) {
    return scene_api->material_create(NEW, &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/lit"), .vars = (cog_material_var[]){{"emissive", (float[]){r * power, g * power, b * power}, 3}, {"base_color", (float[]){0, 0, 0, 1}, 4}, {"roughness", (float[]){1}, 1}}, .var_count = 3});
}
static cog_material make_plain(const char *shader, uint32_t hex, float times, float roughness) {
    float c[4] = {0, 0, 0, 1}; for (int i = 0; i < 3; i++) { const float s = (float)(hex >> (16 - 8 * i) & 255) / 255; c[i] = times * (s <= .04045f ? s / 12.92f : powf((s + .055f) / 1.055f, 2.4f)); }
    return scene_api->material_create(NEW, &(cog_material_desc){.shader = gfx_api->shader_get(shader), .cull = COG_GFX_CULL_NONE, .vars = (cog_material_var[]){{"base_color", c, 4}, {"roughness", (float[]){roughness}, 1}}, .var_count = strstr(shader, "unlit") ? 1 : 2});
}
static void put_glow_box(place *p, v3 where, v3 size, cog_material glow) { put_mesh(p, at(where, 0, 1), make_box(size, 2, false, 0), glow); }
static void put_mover(place *p, int which, v3 middle, float radius, float speed, float phase, float scale, cog_mesh mesh, cog_material material) {
    movers[which][mover_counts[which]++] = (mover){put_mesh(p, at(middle, 0, scale), mesh, material), middle, radius, speed, phase, scale};
}
static void light_street(place *p) {
    const cog_mesh ball = make_ball(); const cog_material bulb = make_glow(1, .82f, .55f, 60), warm = make_glow(1, .62f, .28f, 2.2f), cool = make_glow(.75f, .88f, 1, 1.6f), pink = make_glow(1, .05f, .35f, 14), cyan = make_glow(.03f, .75f, 1, 14), red = make_glow(1, .01f, .01f, 16), green = make_glow(.05f, 1, .12f, 12), spark = make_glow(1, .8f, .5f, 400);
    for (int i = 0; i < 16; i++) { const float side = i & 1 ? 1 : -1; put_mesh(p, at((v3){side * 4.7f, 4.94f, -4 - 11.f * i}, 0, .09f), ball, bulb); }
    for (int i = 0; i < 20; i++) for (int side = -1; side <= 1; side += 2) { const float z = -10 - 24 * i, h = 8 + 12 * noise(i, side + 5, 99), w = 16 + 5 * noise(i, side + 9, 99), x = side * 8.98f;
        for (int f = 1; f * 3.2f + 1.9f < h; f++) for (int k = -1; k <= 1; k++) if ((i || side > 0) && noise(f * 3 + k, i * 2 + side, 99) > .55f) put_glow_box(p, (v3){x, f * 3.2f + .2f, z + k * w * .3f}, (v3){.06f, 1.5f, 1.3f}, noise(k + 5, f + i, 99) > .7f ? cool : warm); }
    // BAR and an arrow in tubes, to the left and the right.
    static const float bar[][5] = {{0, 0, .07f, 1.4f, 0}, {.35f, 1.33f, .7f, .07f, 0}, {.35f, .68f, .7f, .07f, 0}, {.35f, 0, .7f, .07f, 0}, {.7f, 0, .07f, 1.4f, 0}, {1.1f, 0, .07f, 1.4f, 1}, {1.45f, 1.33f, .7f, .07f, 1}, {1.45f, .68f, .7f, .07f, 1}, {1.8f, 0, .07f, 1.4f, 1}, {2.2f, 0, .07f, 1.4f, 2}, {2.55f, 1.33f, .7f, .07f, 2}, {2.55f, .68f, .7f, .07f, 2}, {2.9f, .68f, .07f, .7f, 2}, {2.9f, 0, .07f, .55f, 2}};
    for (unsigned i = 0; i < COUNT_OF(bar); i++) put_glow_box(p, (v3){-8.3f, 3.4f + bar[i][1], -9 - bar[i][0]}, (v3){.07f, bar[i][3], bar[i][2]}, bar[i][4] == 0 ? pink : bar[i][4] == 1 ? cyan : red);
    for (int i = 0; i < 3; i++) put_glow_box(p, (v3){8.3f, 3.5f + .35f * i, -11}, (v3){.07f, .07f, 2.2f}, i == 1 ? green : i ? cyan : pink);
    for (int i = 0; i < 8; i++) put_mover(p, NIGHT, (v3){-3 + 2.f * (i % 4), 4 + .9f * (i % 3), -14 - 3.f * i}, 1.2f + .2f * i, .4f, i, .016f, ball, spark);
}
static void build_studio(place *p) {
    static const uint32_t brands[] = {0xe4002b, 0xff8200, 0xffc72c, 0x00a651, 0x00a3e0, 0x0033a0, 0x6d2077, 0xff5ca8, 0xe0ac8a, 0xffffff}; static const float glows[6][3] = {{1, .01f, .01f}, {1, .35f, .01f}, {.02f, 1, .05f}, {.02f, .8f, 1}, {.03f, .06f, 1}, {1, .03f, .9f}}; static const float powers[] = {1, 3, 10, 30};
    const cog_mesh ball = make_ball(), card = make_quad(.95f, .8f, 1); const cog_material wall = make_plain("cog:shaders/lit", 0x8a8a8a, 1, 1);
    put_mesh(p, at((v3){0, -.5f, 0}, 0, 1), make_box((v3){60, .5f, 60}, 2, false, 0), wall); box(p, (v3){0, 0, -4}, (v3){60, 12, .5f}, PLASTER, 0); put_mesh(p, at((v3){0, 0, -3.7f}, 0, 1), make_box((v3){24, 9, .1f}, 2, false, 0), wall);
    for (int i = 0; i < 10; i++) { const float x = -4.95f + 1.1f * i; put_mesh(p, at((v3){x, 4.5f, -3.6f}, 0, 1), card, make_plain("cog:shaders/unlit", brands[i], 1, 1)); put_mesh(p, at((v3){x, 3.85f, -3}, 0, .45f), ball, make_plain("cog:shaders/lit", brands[i], 1, .35f)); }
    for (int i = 0; i < 12; i++) put_mesh(p, at((v3){-5.05f + .92f * i, 5.5f, -3.6f}, 0, .9f), card, make_plain("cog:shaders/unlit", 0xffffff, .18f * powf(2, i - 5), 1));
    for (int i = 0; i < 6; i++) for (int k = 0; k < 4; k++) put_mesh(p, at((v3){-5.6f + .62f * i, .75f + .62f * k, -3.3f}, 0, .2f), ball, make_glow(glows[i][0], glows[i][1], glows[i][2], powers[k]));
    put_model(p, M_STATUE, (v3){.2f, 1.1f, -1.6f}, .3f, 1.1f); put_model(p, M_GNOME, (v3){4.6f, 0, -1.4f}, -.4f, 1.5f); put_model(p, M_ROCK, (v3){2.6f, 0, -1.8f}, .5f, 9); put_walker(p, (v3){-1.2f, 0, -1.2f}, 0, 0, 0, (v3){0});
    p->eye = (v3){0, 2.7f, 4}, p->pitch = .02f, p->way = (v3){0, 0, -2}, p->sun_yaw = .9f;
}
static void build_edges(place *p) {
    put_ground(p, PAVING, 1600); const cog_material dark = make_plain("cog:shaders/lit", 0x202226, 1, .8f), bright = make_glow(1, .9f, .75f, 30), red = make_glow(1, .03f, .05f, 25);
    for (int i = 0; i < 14; i++) { cog_transform t = at((v3){-9 + 1.35f * i, 0, -9 - (i % 3) * 3}, i, 1); t.rotation = cog_quat_from_euler(.02f * (i % 3), i, .05f * (i % 5 - 2)); put_mesh(p, t, make_box((v3){.03f + .02f * (i % 4), 7.5f, .03f + .02f * (i % 4)}, 2, false, 0), dark); }
    for (int i = 0; i < 5; i++) { cog_transform t = at((v3){0, 3 + .8f * i, -12}, 0, 1); t.rotation = cog_quat_from_euler(0, 0, .03f * (i - 2)); put_mesh(p, t, make_box((v3){26, .025f, .025f}, 2, false, 0), dark); }
    static float v[3 * 24][8]; static uint32_t x[3 * 36]; for (int b = 0; b < 3; b++) for (int f = 0; f < 2; f++) for (int k = 0; k < 4; k++) { const float a = 2 * PI * b / 3, along = k & 1 ? 1.9f : .15f, wide = (k & 2 ? .5f : -.5f) * (k & 1 ? .32f : .14f), q[2] = {along * cosf(a) - wide * sinf(a), along * sinf(a) + wide * cosf(a)}; memcpy(v[b * 8 + f * 4 + k], (float[]){q[0], q[1], f ? .03f : -.03f, 0, 0, f ? 1.f : -1.f, 0, 0}, 32); }
    for (uint32_t i = 0; i < 6; i++) { const uint32_t q = i * 4, o[2][6] = {{0, 2, 1, 1, 2, 3}, {0, 1, 2, 2, 1, 3}}; for (int k = 0; k < 6; k++) x[i * 6 + (uint32_t)k] = q + o[i & 1][k]; }
    put_mover(p, EDGES, (v3){2.6f, 3.6f, -6}, 0, .35f, 0, 1, scene_api->mesh_create(NEW, layout, (cog_bytes){v, 24 * 32}, (cog_bytes){x, 36 * 4}), dark); put_mesh(p, at((v3){2.6f, 0, -6.1f}, 0, 1), make_box((v3){.12f, 3.6f, .12f}, 2, false, 0), dark);
    put_mesh(p, at((v3){-3.6f, 0, -5}, .15f, 1), make_quad(3, 2, 1.3f), paints[WIRE]);
    for (int i = 0; i < 3; i++) put_glow_box(p, (v3){6.6f, 1.2f + .5f * i, -7.2f}, (v3){2.4f, .09f, .09f}, i == 1 ? red : bright); for (int i = 0; i < 9; i++) { cog_transform t = at((v3){5.5f + .28f * i, .8f, -6.9f}, 0, 1); t.rotation = cog_quat_from_euler(0, 0, .12f); put_mesh(p, t, make_box((v3){.04f, 2, .04f}, 2, false, 0), dark); } put_mesh(p, at((v3){6.6f, .6f, -7.6f}, 0, 1), make_box((v3){3.2f, 2.2f, .1f}, 2, false, 0), dark);
    put_model(p, M_TREE, (v3){-8.5f, 0, -12}, 1, 1); put_walker(p, (v3){0, 0, -6}, 0, .7f, 0, (v3){-5, 0, -7});
    p->eye = (v3){0, 1.9f, 1}, p->pitch = .1f, p->way = (v3){1.5f, 0, 0}, p->sun_yaw = 1;
}
static void build_room(place *p) {   // 8 m wide and 10 deep, its door to the yard at z = 0, a window behind
    put_ground(p, PAVING, 1600); const float h = 3.3f; box(p, (v3){0, -.48f, -5}, (v3){8, .5f, 10}, WOODEN, 0); box(p, (v3){0, h, -5}, (v3){8.8f, .3f, 10.8f}, ROOF, 0);
    box(p, (v3){-4.15f, 0, -5}, (v3){.3f, h, 10.6f}, PLASTER, 0), box(p, (v3){4.15f, 0, -5}, (v3){.3f, h, 10.6f}, PLASTER, 0); box(p, (v3){-2.55f, 0, 0}, (v3){3, h, .3f}, PLASTER, 0), box(p, (v3){2.55f, 0, 0}, (v3){3, h, .3f}, PLASTER, 0), box(p, (v3){0, 2.5f, 0}, (v3){2.2f, h - 2.5f, .3f}, PLASTER, 0);
    box(p, (v3){-2.9f, 0, -10.2f}, (v3){2.6f, h, .3f}, PLASTER, 0), box(p, (v3){2.9f, 0, -10.2f}, (v3){2.6f, h, .3f}, PLASTER, 0), box(p, (v3){0, 0, -10.2f}, (v3){3.2f, 1, .3f}, PLASTER, 0), box(p, (v3){0, 2.6f, -10.2f}, (v3){3.2f, .7f, .3f}, PLASTER, 0);
    put_model(p, M_STATUE, (v3){-2.2f, 1.1f, -6.5f}, .5f, 1); put_model(p, M_GNOME, (v3){1.9f, 0, -4.5f}, -.3f, 1.4f); box(p, (v3){2.4f, 0, -7.4f}, (v3){1.4f, .8f, .9f}, WOODEN, .2f); put_walker(p, (v3){.8f, 0, -8.4f}, 0, 0, 0, (v3){0});
    for (int i = 0; i < 12; i++) { const float z = i < 6 ? 16 : -24, x = -25 + 10.f * (i % 6); if (fabsf(x) > 1) put_model(p, M_TREE, (v3){x + 2 * (i & 1), 0, z + 3 * (i % 3)}, i, .9f); } for (int i = 0; i < 4; i++) box(p, (v3){-27 + 18.f * i, 0, -40}, (v3){13, 7 + 2.f * (i & 1), 9}, PLASTER, 0), box(p, (v3){-27 + 18.f * i, 7 + 2.f * (i & 1), -40}, (v3){13.6f, .4f, 9.6f}, ROOF, 0);
    p->eye = (v3){0, 1.7f, 9}, p->way = (v3){0, 0, -14}; p->sun_yaw = .8f;
}
static void build_model(place *p) { put_model(p, M_KHRONOS, (v3){0, 0, 0}, 0, 1); p->eye = (v3){-3, 5, 19}, p->yaw = -.16f, p->pitch = -.42f, p->way = (v3){2, 0, -3}; }
static void build_dusk(place *p) {
    put_ground(p, PAVING, 1600); for (int i = 0; i < 5; i++) put_model(p, M_TREE, (v3){-14 + 7.f * i, 0, -14 - 2 * (i % 2)}, i, 1); put_walker(p, (v3){-2, 0, -6}, 0, 1, 0, (v3){3, 0, -6});
    p->eye = (v3){0, 1.7f, 3}, p->pitch = .22f, p->way = (v3){0, 0, -4};
}
static cog_material sky_material;
static const char sky_wgsl[] =
"#include cog:wgsl/scene\n"
"@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
"struct F { @builtin(position) position: vec4f, @location(0) way: vec3f }\n"
"@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> F { let w = cog_world(i) * vec4f(p, 1.0); var o: F; o.position = scene.projection * scene.view * w; o.position.z = o.position.w * 0.99999; o.way = w.xyz - scene.camera_position; return o; }\n"
"fn h(p: vec2f) -> f32 { var q = vec2u(vec2i(p)) * vec2u(1597334673u, 3812015801u); let m = (q.x ^ q.y) * 1597334673u; return f32(m >> 8u) / 16777216.0; }\n"
"fn n(p: vec2f) -> f32 { let i = floor(p); let f = fract(p); let u = f * f * (3.0 - 2.0 * f); return mix(mix(h(i), h(i + vec2f(1.0, 0.0)), u.x), mix(h(i + vec2f(0.0, 1.0)), h(i + vec2f(1.0, 1.0)), u.x), u.y); }\n"
"fn day(d: vec3f) -> vec3f { let low = 1.0 - smoothstep(0.03, 0.35, scene.look_to_sun.y); let up = max(d.y, 0.0); let s = max(dot(d, scene.look_to_sun), 0.0);\n"
" var c = mix(mix(vec3f(0.50, 0.66, 0.86), vec3f(0.90, 0.50, 0.26), low), mix(vec3f(0.09, 0.24, 0.58), vec3f(0.10, 0.17, 0.36), low), 1.0 - pow(1.0 - up, 3.0)); let q = d.xz / (up + 0.12) * 1.4; let f = n(q) * 0.5 + n(q * 2.1) * 0.27 + n(q * 4.3) * 0.15 + n(q * 8.7) * 0.08;\n"
" c = mix(c, mix(vec3f(1.5), vec3f(1.5, 0.85, 0.55), low), smoothstep(0.5, 0.75, f) * 0.8 * smoothstep(0.02, 0.15, up)); c += mix(vec3f(1.0, 0.9, 0.7), vec3f(1.0, 0.45, 0.15), low) * (pow(s, 400.0) * 3.0 + pow(s, 30.0) * (0.3 + 0.9 * low));\n"
" return c * scene.look_brightness + mix(vec3f(400.0, 360.0, 300.0), vec3f(260.0, 110.0, 35.0), low) * smoothstep(0.99993, 0.99996, s); }\n"
"@fragment fn fs_color(in: F) -> @location(0) vec4f { let d = normalize(in.way); let up = max(d.y, 0.0); let b = scene.look_brightness;\n"
" switch scene.look_sky { case 0u: { return vec4f(day(d), 1.0); }\n"
"  case 1u: { return vec4f(b * (vec3f(0.006, 0.008, 0.018) * (1.0 + up) + vec3f(2.0) * step(0.9975, h(floor(d.xz / (up + 0.2) * 160.0))) * smoothstep(0.05, 0.3, up)), 1.0); }\n"
"  case 2u: { return vec4f(b * mix(vec3f(0.035, 0.022, 0.030), vec3f(0.002, 0.003, 0.009), smoothstep(0.0, 0.7, up)), 1.0); }\n"
"  case 3u: { return vec4f(b * mix(vec3f(1.0, 0.97, 0.92), vec3f(0.75, 0.88, 1.0), up), 1.0); }\n"
"  default: { return vec4f(vec3f(b), 1.0); } } }\n";
static void build(int which) {
    place *p = &places[which]; if (p->is_built) return;
    p->is_built = true; p->world = ecs_api->world_create(), p->scene = scene_api->create(p->world);
    const cog_transform none = at((v3){0}, 0, 1); const bool is_night = which == NIGHT || which == DUSK;
    const cog_camera camera = {.projection = COG_CAMERA_PERSPECTIVE, .fov_y = which == MODEL ? .7f : 1.0472f, .near_plane = .1f, .far_plane = 6000, .layers = 1};
    p->camera = put(p, (cog_component[]){scene_api->transform_component(), scene_api->camera_component()}, (const void *[]){&none, &camera}, 2);
    const cog_light sun = {.type = COG_LIGHT_DIRECTIONAL, .color = {1, 1, 1}, .intensity = which == DUSK ? .05f : is_night ? .06f : which == STUDIO ? PI : which == MODEL ? 1.6f : which == EDGES ? 3 : 4, .layers = 1, .cast_shadows = which != DUSK && which != MODEL};
    p->sun = put(p, (cog_component[]){scene_api->transform_component(), scene_api->light_component()}, (const void *[]){&none, &sun}, 2);
    p->sky = put_mesh(p, none, scene_api->mesh_get("cog:meshes/cube"), sky_material);
    static const v3 ambients[PLACE_COUNT] = {[STREET] = {.3f, .35f, .43f}, [NIGHT] = {.012f, .015f, .025f}, [MOUNTAINS] = {.25f, .3f, .4f}, [WOOD] = {.25f, .32f, .36f}, [STUDIO] = {.3f, .3f, .3f}, [EDGES] = {.4f, .45f, .5f}, [ROOM] = {.045f, .05f, .06f}, [MODEL] = {.12f, .12f, .14f}, [DUSK] = {.012f, .012f, .02f}};
    scene_api->set_ambient_light(p->scene, ambients[which]);
    switch (which) { case MOUNTAINS: build_mountains(p); break; case STREET: build_street(p, false); break; case NIGHT: build_street(p, true), light_street(p); break; case WOOD: build_wood(p); break; case STUDIO: build_studio(p); break; case EDGES: build_edges(p); break; case ROOM: build_room(p); break; case MODEL: build_model(p); break; default: build_dusk(p); }
}

// ---- drawing: each set's own picture, its steps, and the two brought to the window

enum { F8 = COG_GFX_FORMAT_RGBA8_SRGB, F16 = COG_GFX_FORMAT_RGBA16F, F11 = COG_GFX_FORMAT_RGB10A2 };   // RGB10A2 is RG11B10 in this branch
static struct { int format, samples, slot; cog_size size; cog_gfx_texture texture; } kept[160]; static uint32_t kept_count;
static cog_gfx_texture get_texture(int format, cog_size size, int samples, int slot) {
    for (uint32_t i = 0; i < kept_count; i++) if (kept[i].format == format && kept[i].samples == samples && kept[i].slot == slot && kept[i].size.w == size.w && kept[i].size.h == size.h) return kept[i].texture;
    kept[kept_count].format = format, kept[kept_count].samples = samples, kept[kept_count].slot = slot, kept[kept_count].size = size;
    return kept[kept_count++].texture = gfx_api->texture_create(NEW, &(cog_gfx_texture_desc){.format = (cog_gfx_format)format, .size = size, .samples = (uint32_t)samples, .render_target = true});
}
static const char vertex[] = "struct V { @builtin(position) position: vec4f, @location(0) uv: vec2f }\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> V { let p = vec2f(f32(i32(i & 1u) * 4 - 1), f32(i32(i >> 1u) * 4 - 1)); return V(vec4f(p, 0.0, 1.0), vec2f(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5)); }\n";
typedef struct given { float exposure, strength, share; uint32_t curve, has_noise, is_threshold, is_steady; float saturation; } given;
static const char given_wgsl[] = "struct Given { exposure: f32, strength: f32, share: f32, curve: u32, has_noise: u32, is_threshold: u32, is_steady: u32, saturation: f32 }\n"
    "@group(0) @binding(0) var<uniform> given: Given; @group(0) @binding(1) var smooth_sampler: sampler;\n";
static const char one[] = "@group(0) @binding(2) var picture: texture_2d<f32>;\nfn read(uv: vec2f) -> vec3f { return textureSampleLevel(picture, smooth_sampler, uv, 0.0).rgb; }\n";
static const char many[] = "@group(0) @binding(2) var picture: texture_multisampled_2d<f32>;\n";
#define FS "@fragment fn fs(in: V) -> @location(0) vec4f { "
enum { WEIGHTED, FIRST_DOWN, DOWN, UP, LAST, STEP_COUNT };
static const char last_wgsl[] = "@group(0) @binding(3) var bloom: texture_2d<f32>; @group(0) @binding(4) var table: texture_3d<f32>;\n"
// Godot's AgX (MIT), its contrast 1.25 and its white 16.29.
"fn agx(c: vec3f) -> vec3f { let m = 0.18; let h = 16.29; let e = 1.25; let a = (1.0 / m - 1.0) * pow(m, e); let d = pow(m, e) + a; let k = e * pow(m, e - 1.0) * a / (d * d); let w = (h - m) * (h - m) / (1.0 - m) * k;\n"
" let x = max(mat3x3f(0.544814746488245, 0.140416948464053, 0.0888104196149096, 0.373787398372697, 0.754137554567394, 0.178871756420858, 0.0813978551390581, 0.105445496968552, 0.732317823964232) * c, vec3f(0.0));\n"
" let p = pow(x, vec3f(e)); let low = p / (p + a); let q = x - m; let s = k * q; let high = m + s * (1.0 + q / w) / (1.0 + s / (1.0 - m));\n"
" return mat3x3f(1.96488741169489, -0.299313364904742, -0.164352742528393, -0.855988495690215, 1.32639796461980, -0.238183969428088, -0.108898916004672, -0.0270845997150571, 1.40253671195648) * min(select(low, high, x > vec3f(m)), vec3f(1.0)); }\n"
"fn neutral(c0: vec3f) -> vec3f { let x = min(c0.r, min(c0.g, c0.b)); let f = select(0.04, x - 6.25 * x * x, x < 0.08); let c = c0 - f; let p = max(c.r, max(c.g, c.b)); if p < 0.76 { return c; } let n = 1.0 - 0.0576 / (p + 0.24 - 0.76); let g = 1.0 - 1.0 / (0.15 * (p - n) + 1.0); return mix(c * n / p, vec3f(n), g); }\n"
"fn kept(c: vec3f) -> vec3f { let p = max(c.r, max(c.g, c.b)); if p < 0.8 { return c; } let n = 1.0 - 0.04 / (p - 0.6); let g = 1.0 - 1.0 / (0.15 * (p - n) + 1.0); return mix(c * n / p, vec3f(n), g); }\n"
"fn aces(c: vec3f) -> vec3f { let v = mat3x3f(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777) * (c / 0.6); let r = (v * (v + 0.0245786) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + 0.238081); return mat3x3f(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602) * r; }\n"
"fn blender(c: vec3f) -> vec3f { let e = mat3x3f(0.5593711, 0.0762207, 0.0655267, 0.3047833, 0.7879718, 0.1645467, 0.1358455, 0.1358075, 0.7699265) * c; let l = saturate((log2(max(e, vec3f(1e-10))) + 12.47393) / 25.0); return pow(textureSampleLevel(table, smooth_sampler, (l * 56.0 + 0.5) / 57.0, 0.0).rgb, vec3f(2.4)); }\n"
"fn encode(c: vec3f) -> vec3f { return select(1.055 * pow(c, vec3f(1.0 / 2.4)) - 0.055, c * 12.92, c <= vec3f(0.0031308)); }\n"
"fn decode(c: vec3f) -> vec3f { return select(pow((c + 0.055) / 1.055, vec3f(2.4)), c / 12.92, c <= vec3f(0.04045)); }\n"
"fn hash(p: vec2u) -> vec3f { var v = vec3u(p, p.x ^ 0x9e3779b9u) * 1664525u + 1013904223u; v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y; v ^= v >> vec3u(16u); v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y; return vec3f(v >> vec3u(8u)) / 16777216.0; }\n"
FS "var c = min(max(read(in.uv), vec3f(0.0)), vec3f(65000.0)) * given.exposure;\n"
" if given.strength > 0.0 { let b = textureSampleLevel(bloom, smooth_sampler, in.uv, 0.0).rgb * given.share; c = select(mix(c, b, given.strength), c + b * given.strength, given.is_threshold != 0u); }\n"
" switch given.curve { case 0u: { c = kept(c); } case 1u: { c = agx(c); } case 3u: { c = neutral(c); } case 4u: { c = aces(c); } case 5u: { c = blender(c); } default: {} } c = saturate(c); c = saturate(mix(vec3f(dot(c, vec3f(0.2126, 0.7152, 0.0722))), c, given.saturation));\n"
" if given.has_noise != 0u { let p = vec2u(in.position.xy); c = decode(saturate(encode(c) + (hash(p) + hash(p + vec2u(917u, 331u)) - 1.0) / 255.0)); } return vec4f(c, 1.0); }\n";
static const struct { const char *reads, *text; } steps_wgsl[STEP_COUNT] = {
    [WEIGHTED] = {many, FS "var sum = vec4f(0.0); for (var i = 0; i < 4; i++) { let c = max(textureLoad(picture, vec2i(in.position.xy), i).rgb, vec3f(0.0)) ; let e = c * given.exposure; sum += vec4f(c, 1.0) / (1.0 + max(e.r, max(e.g, e.b))); } return vec4f(sum.rgb / sum.w, 1.0); }"},
    [FIRST_DOWN] = {one, "fn take(uv: vec2f) -> vec4f { var c = min(max(read(uv), vec3f(0.0)) * given.exposure, vec3f(60000.0)); let m = max(c.r, max(c.g, c.b)); if given.is_threshold != 0u { let s = clamp(m - 0.5, 0.0, 1.0); c *= max(s * s * 0.5, m - 1.0) / max(m, 0.0001); } return vec4f(c, 1.0) * select(1.0, 1.0 / (1.0 + m), given.is_steady != 0u); }\n"
        FS "let s = 1.0 / vec2f(textureDimensions(picture)); let u = in.uv; let x = vec2f(s.x, 0.0); let y = vec2f(0.0, s.y);\n"
        "  var c = take(u) * 0.125; c += (take(u - x - y) + take(u + x - y) + take(u - x + y) + take(u + x + y)) * 0.125; c += (take(u - 2.0 * x) + take(u + 2.0 * x) + take(u - 2.0 * y) + take(u + 2.0 * y)) * 0.0625; c += (take(u - 2.0 * (x + y)) + take(u + 2.0 * (x + y)) + take(u + 2.0 * (x - y)) + take(u - 2.0 * (x - y))) * 0.03125; return vec4f(c.rgb / c.w, 1.0); }"},
    [DOWN] = {one, FS "let s = 1.0 / vec2f(textureDimensions(picture)); let u = in.uv; let x = vec2f(s.x, 0.0); let y = vec2f(0.0, s.y);\n"
        "  var c = read(u) * 0.125; c += (read(u - x - y) + read(u + x - y) + read(u - x + y) + read(u + x + y)) * 0.125; c += (read(u - 2.0 * x) + read(u + 2.0 * x) + read(u - 2.0 * y) + read(u + 2.0 * y)) * 0.0625; c += (read(u - 2.0 * (x + y)) + read(u + 2.0 * (x + y)) + read(u + 2.0 * (x - y)) + read(u - 2.0 * (x - y))) * 0.03125; return vec4f(c, 1.0); }"},
    [UP] = {one, FS "let s = 1.0 / vec2f(textureDimensions(picture)); let u = in.uv; var c = read(u) * 4.0; c += 2.0 * (read(u + vec2f(s.x, 0.0)) + read(u - vec2f(s.x, 0.0)) + read(u + vec2f(0.0, s.y)) + read(u - vec2f(0.0, s.y))); c += read(u + s) + read(u - s) + read(u + vec2f(s.x, -s.y)) + read(u - vec2f(s.x, -s.y)); return vec4f(c / 16.0, 1.0); }"},
    [LAST] = {one, last_wgsl},
};
static cog_gfx_sampler edge_sampler; static cog_gfx_texture blender_table, khronos_picture; static bool is_step_waiting;
static void draw_step(int which, const given *numbers, cog_gfx_texture from, cog_gfx_texture second, cog_gfx_texture into, bool is_added) {
    static struct { int step; cog_gfx_format format; bool is_added; cog_gfx_pipeline pipeline; } made[64]; static uint32_t count; static cog_gfx_shader shaders[STEP_COUNT];
    const cog_gfx_format format = gfx_api->texture_get_format(into); uint32_t i = 0; while (i < count && (made[i].step != which || made[i].format != format || made[i].is_added != is_added)) i++;
    if (i == count) {
        static char text[24000]; if (!shaders[which].id) { snprintf(text, sizeof text, "%s%s%s%s\n", vertex, given_wgsl, steps_wgsl[which].reads, steps_wgsl[which].text); shaders[which] = gfx_api->shader_create(NEW, text, nullptr, 0); }
        made[count].step = which, made[count].format = format, made[count].is_added = is_added, made[count++].pipeline = gfx_api->pipeline_create(NEW, &(cog_gfx_pipeline_desc){.shader = shaders[which], .vertex = "vs", .fragment = "fs", .color = {format}, .blend = {is_added ? COG_GFX_BLEND_ADD : COG_GFX_BLEND_NONE}});
    }
    const bool is_made = gfx_api->pipeline_get_state(made[i].pipeline) == COG_RESOURCE_READY; if (!is_made) is_step_waiting = true;
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = into, .keep = is_added}});
    if (is_made) { gfx_api->set_pipeline(made[i].pipeline); const cog_gfx_bind binds[5] = {{.data = {numbers, sizeof *numbers}}, {.sampler = edge_sampler}, {.texture = from}, {.texture = second}, {.texture = blender_table}}; gfx_api->set_group(0, binds, which == LAST ? 5 : 3); gfx_api->draw(0, 3, 0, 1); }
    gfx_api->pass_end();
}
static cog_size target_size; static float room_stops;
static float get_sky_brightness(void) { static const float all[PLACE_COUNT] = {1.5f, 1, 1.3f, 1.4f, .3f, 14, 2, .05f, 1}; return all[common[PLACE]] * (common[SUN] < 2 && common[PLACE] == MOUNTAINS ? .5f : 1); }
static cog_gfx_texture draw_set(const place *p, int which, cog_scene_pass *shadows) {
    static const int kinds[PLACE_COUNT] = {0, 1, 0, 0, 4, 3, 0, 4, 2}; const int *s = sets[which], format = (const int[]){F16, F11, F8}[s[FORMAT]], samples = s[SAMPLES] ? 4 : 1; const float scale = scales[s[SCALE]];
    const cog_size size = {(int)((float)target_size.w * scale + .5f), (int)((float)target_size.h * scale + .5f)}; const bool is_weighted = samples == 4 && s[RESOLVE]; const cog_gfx_texture seen = get_texture(format, size, 1, 0);
    cog_scene_pass pass = {.name = "color", .camera = p->camera, .targets.depth = {.texture = get_texture(COG_GFX_FORMAT_DEPTH32F, size, samples, 0), .clear = {1}}};
    pass.targets.color[0] = samples == 1 ? (cog_gfx_attachment){.texture = seen} : (cog_gfx_attachment){.texture = get_texture(format, size, 4, 0), .resolve = is_weighted ? (cog_gfx_texture){0} : seen};
    look_now = (look_numbers){0}; if (!shadows->camera.generation) { scene_api->draw_shadows(p->scene, p->camera, size, &pass); *shadows = pass; } else memcpy(pass.bindings, shadows->bindings, sizeof pass.bindings), pass.binding_count = shadows->binding_count, pass.is_shadowed = shadows->is_shadowed;
    look_now = (look_numbers){.cuts = samples == 4 && s[CUTS], .fades = samples == 4 && s[FADES], .sky = (uint32_t)kinds[common[PLACE]], .brightness = get_sky_brightness(), .to_sun = to_sun};
    scene_api->draw(p->scene, &pass); look_now = (look_numbers){0};
    const float up = s[EXPOSURE] == BY_PLACE ? room_stops : stops[s[EXPOSURE]]; int levels = s[WIDTH] + 3; given g = {.exposure = powf(2, up), .strength = s[BLOOM] ? strengths[s[STRENGTH]] : 0, .curve = (uint32_t)s[CURVE], .has_noise = (uint32_t)s[NOISE], .is_threshold = s[BLOOM] == 2, .is_steady = (uint32_t)s[STEADY], .saturation = 1 + .2f * (float)s[COLOURS]};
    if (is_weighted) draw_step(WEIGHTED, &g, pass.targets.color[0].texture, (cog_gfx_texture){0}, seen, false);
    cog_gfx_texture chain[12] = {seen}; cog_size at_ = size; const int bloom_format = format == F11 ? F11 : F16; if (s[BLOOM]) { int made = 0; for (; made < levels && at_.h > 4; made++) { at_ = (cog_size){at_.w > 1 ? at_.w / 2 : 1, at_.h > 1 ? at_.h / 2 : 1}; chain[made + 1] = get_texture(bloom_format, at_, 1, 1); draw_step(made ? DOWN : FIRST_DOWN, &g, chain[made], (cog_gfx_texture){0}, chain[made + 1], false); }
        for (int i = made - 1; i >= 1; i--) draw_step(UP, &g, chain[i + 1], (cog_gfx_texture){0}, chain[i], true); g.share = 1 / (float)made; }
    const cog_gfx_texture shown = get_texture(F8, target_size, 1, 100 + which); draw_step(LAST, &g, seen, s[BLOOM] ? chain[1] : seen, shown, false); return shown;
}
static const char window_wgsl[] = "struct Given { focus: vec2f, size: vec2f, show: u32, lens: u32, has_reference: u32, middle: f32, reference: vec4f, lens_at: vec2f, lens_side: f32, zoom: f32 }\n"
    "@group(0) @binding(0) var<uniform> given: Given; @group(0) @binding(1) var smooth_sampler: sampler; @group(0) @binding(2) var a: texture_2d<f32>; @group(0) @binding(3) var b: texture_2d<f32>; @group(0) @binding(4) var reference: texture_2d<f32>;\n"
    "fn pick(t: bool, at: vec2f) -> vec3f { let p = clamp(vec2i(at), vec2i(0), vec2i(given.size) - 1); if t { return textureLoad(b, p, 0).rgb; } return textureLoad(a, p, 0).rgb; }\n"
    FS "let p = in.position.xy; let half = floor(given.size.x * 0.5); let right = p.x >= half;\n"
    " if given.has_reference != 0u { let q = (p - given.reference.xy) / given.reference.zw; if all(q >= vec2f(0.0)) && all(q < vec2f(1.0)) { return vec4f(textureSampleLevel(reference, smooth_sampler, q, 0.0).rgb, 1.0); } }\n"
    " if given.lens != 0u { for (var i = 0; i < 2; i++) { let c = p - given.lens_at - vec2f(f32(i) * (given.lens_side + 8.0), 0.0); if all(c >= vec2f(-3.0)) && all(c < vec2f(given.lens_side + 3.0)) { if any(c < vec2f(0.0)) || any(c >= vec2f(given.lens_side)) { return vec4f(select(vec3f(0.05, 0.25, 0.9), vec3f(0.9, 0.25, 0.02), i == 1), 1.0); } return vec4f(pick(i == 1, given.focus * given.size + floor((c - given.lens_side * 0.5) / given.zoom)), 1.0); } } }\n"
    " if given.show >= 2u && abs(p.x - half) < 1.0 { return vec4f(1.0); }\n"
    " if given.show == 3u { return vec4f(pick(right, vec2f(p.x + select(1.0, -1.0, right) * half * 0.5 + (given.middle - 0.5) * given.size.x, p.y)), 1.0); } return vec4f(pick(given.show == 1u || given.show == 2u && right, p), 1.0); }\n";
static void draw_window(cog_gfx_texture target, cog_gfx_texture a, cog_gfx_texture b) {
    static cog_gfx_pipeline pipeline; if (!pipeline.id) { static char text[8000]; snprintf(text, sizeof text, "%s%s", vertex, window_wgsl); pipeline = gfx_api->pipeline_create(NEW, &(cog_gfx_pipeline_desc){.shader = gfx_api->shader_create(NEW, text, nullptr, 0), .vertex = "vs", .fragment = "fs", .color = {gfx_api->texture_get_format(target)}}); }
    const float w = (float)target_size.w, h = (float)target_size.h, side = floorf(h * .3f), wide = h * .46f;
    struct { cog_vec2 focus, size; uint32_t show, lens, has_reference; float middle; cog_rect reference; cog_vec2 lens_at; float lens_side, zoom; } g = {focus, {w, h}, (uint32_t)common[SHOW], (uint32_t)common[LENS], common[PLACE] == MODEL, .5f, {floorf((w - wide) / 2), floorf(h * .58f), wide, wide * .7325f}, {floorf(w / 2 - side - 4), floorf(h * .54f)}, side, 6};
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
    if (gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_READY && gfx_api->texture_get_size(khronos_picture).w) { gfx_api->set_pipeline(pipeline); gfx_api->set_group(0, (cog_gfx_bind[]){{.data = {&g, sizeof g}}, {.sampler = edge_sampler}, {.texture = a}, {.texture = b}, {.texture = khronos_picture}}, 5); gfx_api->draw(0, 3, 0, 1); }
    gfx_api->pass_end();
}

static bool is_ready, is_read_asked; static cog_gfx_readback read_back;
static void render(void *, cog_gfx_texture target) {
    if (is_read_asked && !read_back.id) read_back = gfx_api->read_frame();
    const cog_size size = gfx_api->target_size(); if (!is_ready || size.h <= 0) return;
    if (size.w != target_size.w || size.h != target_size.h || kept_count > 130) { for (uint32_t i = 0; i < kept_count; i++) gfx_api->texture_destroy(kept[i].texture); kept_count = 0, target_size = size; }
    const place *p = &places[common[PLACE]]; if (!p->is_built) return;
    cog_scene_pass shadows = {0}; cog_gfx_texture shown[2] = {0}; const bool both = common[SHOW] >= SHOW_BOTH || common[LENS];
    for (int set = 0; set < 2; set++) if (both || common[SHOW] == set) shown[set] = draw_set(p, set, &shadows);
    draw_window(target, shown[0].id ? shown[0] : shown[1], shown[1].id ? shown[1] : shown[0]);
    scene_api->draw(ui_scene, &(cog_scene_pass){.name = "color", .camera = ui_camera, .targets.color[0] = {.texture = target, .keep = true}});
}

// ---- the controls

static constexpr cog_color PANEL = {20, 25, 38, 205}, BUTTON = {52, 74, 112, 235}, CHANGED = {186, 104, 34, 245}, NEXT = {52, 128, 84, 245};
static constexpr cog_gfx_text_style small = {.size = 13}, large = {.size = 17};
typedef struct button { cog_entity entity; cog_gfx_text text; const setting *of; int *value; int set; } button;
static button buttons[2 * SET_SETTINGS + COMMON_SETTINGS]; static int button_count; static cog_entity next_button, back_button, ui_root; static cog_gfx_text words, info;

static cog_entity element(cog_command_buffer buffer, cog_entity parent, cog_ui_element e) {
    cog_entity entity; ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->node_component(), ui_api->element_component(), scene_api->visibility_component()}, (const void *const[]){&(cog_node){.parent = parent}, &e, &(cog_visibility){true, 1}}, 3, &entity); return entity;
}
static cog_gfx_text label(cog_command_buffer buffer, cog_entity parent, const char *string, const cog_gfx_text_style *style, unsigned flags, float width) {
    const cog_gfx_text text = gfx_api->text_create(NEW, gfx_api->font_get("cog:fonts/default"), string, style); element(buffer, parent, (cog_ui_element){.text = text, .color = WHITE, .flags = flags, .width = width}); return text;
}
static cog_ui_element button_look(cog_color color) { return (cog_ui_element){.color = color, .flags = COG_UI_AUTO_SIZE | COG_UI_TARGET, .padding = {8, 4, 8, 4}}; }
static void name_button(button *b) {
    char text[96]; snprintf(text, sizeof text, "%s: %s", b->of->name, b->of->names[*b->value]); gfx_api->text_update(b->text, text, &small);
    const int i = (int)(b->value - sets[b->set < 0 ? 0 : b->set]); *(cog_ui_element *)ecs_api->entity_write(ui_world, b->entity, ui_api->element_component()) = button_look(b->set >= 0 && *b->value != settled[i] ? CHANGED : BUTTON);
}
static void record_button(cog_command_buffer buffer, cog_entity parent, const setting *of, int *value, int set) { button *b = &buttons[button_count++]; *b = (button){.of = of, .value = value, .set = set}; b->entity = element(buffer, parent, button_look(BUTTON)); b->text = label(buffer, b->entity, "", &small, COG_UI_AUTO_SIZE, 0); }
static void make_controls(void) {
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(ui_world); const cog_transform none = at((v3){0}, 0, 1);
    ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->node_component(), scene_api->transform_component(), scene_api->camera_component()}, (const void *const[]){&(cog_node){}, &none, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 900, .layers = 1, .keep_color = true}}, 3, &ui_camera);
    ui_root = element(buffer, ui_camera, (cog_ui_element){.flags = COG_UI_FILL, .layout = COG_UI_VERTICAL, .align_y = COG_UI_SPACE_BETWEEN, .align_x = COG_UI_CENTER, .padding = {8, 8, 8, 8}});
    const cog_entity top = element(buffer, ui_root, (cog_ui_element){.color = PANEL, .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .gap_x = 6, .padding = {8, 6, 8, 6}, .align_y = COG_UI_CENTER});
    for (int i = 0; i < COMMON_SETTINGS; i++) record_button(buffer, top, &common_settings[i], &common[i], -1);
    info = label(buffer, top, "", &small, COG_UI_AUTO_SIZE, 0);
    const cog_entity middle = element(buffer, ui_root, (cog_ui_element){.flags = COG_UI_AUTO_HEIGHT, .width_share = 1, .layout = COG_UI_HORIZONTAL, .align_x = COG_UI_SPACE_BETWEEN});
    for (int set = 0; set < 2; set++) { const cog_entity column = element(buffer, middle, (cog_ui_element){.color = PANEL, .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL, .gap_y = 4, .padding = {8, 6, 8, 6}}); label(buffer, column, set ? "B, right" : "A, left", &large, COG_UI_AUTO_SIZE, 0); for (int i = 0; i < SET_SETTINGS; i++) record_button(buffer, column, &set_settings[i], &sets[set][i], set); }
    const cog_entity low = element(buffer, ui_root, (cog_ui_element){.color = PANEL, .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .gap_x = 10, .align_y = COG_UI_CENTER, .padding = {12, 8, 12, 8}});
    back_button = element(buffer, low, button_look(NEXT)); label(buffer, back_button, "Back", &large, COG_UI_AUTO_SIZE, 0);
    words = label(buffer, low, "Loading", &large, COG_UI_AUTO_HEIGHT | COG_UI_WRAP, 1000);
    next_button = element(buffer, low, button_look(NEXT)); label(buffer, next_button, "Next", &large, COG_UI_AUTO_SIZE, 0);
    submit(ui_world, buffer); for (int i = 0; i < button_count; i++) name_button(&buttons[i]);
}
static void enter_place(void) {
    build(common[PLACE]); const place *p = &places[common[PLACE]]; eye = stand = p->eye, yaw = p->yaw, pitch = p->pitch, place_seconds = 0, sun_yaw = yaw + PI - 2.3f;
}
static v3 step_eye; static bool has_step_eye;
static void take_step(int to) {
    step_now = (to + (int)COUNT_OF(steps)) % (int)COUNT_OF(steps); const step *s = &steps[step_now];
    common[PLACE] = s->place, common[MOTION] = s->motion, common[SUN] = s->sun, common[SHOW] = s->show, common[LENS] = s->lens; focus = s->focus.x || s->focus.y ? s->focus : (cog_vec2){.5f, .5f};
    for (int set = 0; set < 2; set++) { memcpy(sets[set], settled, sizeof settled); for (int i = 0; i < 14; i++) { const change c = set ? s->b[i] : s->a[i]; if (c.value || c.setting) sets[set][c.setting] = c.value; } }
    enter_place(); has_step_eye = s->eye.x || s->eye.y || s->eye.z; if (has_step_eye) stand = step_eye = s->eye, yaw = s->yaw, pitch = s->pitch; sun_yaw = yaw + PI - s->sun_at;
    char text[700]; snprintf(text, sizeof text, "%d of %d. %s", step_now + 1, (int)COUNT_OF(steps), s->text); gfx_api->text_update(words, text, &large);
    for (int i = 0; i < button_count; i++) name_button(&buttons[i]);
}
static void press(button *b, int by) { *b->value = (*b->value + by + b->of->count) % b->of->count; name_button(b); if (b->value == &common[PLACE]) has_step_eye = false, enter_place(); }
static void set_common(int which, int value) { common[which] = value; for (int i = 0; i < button_count; i++) if (buttons[i].value == &common[which]) name_button(&buttons[i]); }
static void answer_controls(void) {
    uint32_t count; const cog_ui_interaction *told = ui_api->get_interactions(ui, &count); const auto down = platform_api->is_key_down; const auto pressed = platform_api->is_key_pressed;
    const bool is_back = down(COG_KEY_LEFT_SHIFT) || down(COG_KEY_RIGHT_SHIFT);
    for (uint32_t i = 0; i < count; i++) { if (told[i].kind != COG_UI_CLICK) continue;
        for (int k = 0; k < button_count; k++) if (cog_entity_equal(told[i].entity, buttons[k].entity)) { press(&buttons[k], is_back ? -1 : 1); break; }
        if (cog_entity_equal(told[i].entity, next_button)) { take_step(step_now + 1); break; } if (cog_entity_equal(told[i].entity, back_button)) { take_step(step_now - 1); break; } }
    if (pressed(COG_KEY_SPACE)) take_step(step_now + (is_back ? -1 : 1)); if (pressed(COG_KEY_BACKSPACE)) take_step(step_now - 1);
    if (pressed(COG_KEY_TAB)) set_common(SHOW, common[SHOW] == SHOW_A ? SHOW_B : SHOW_A); if (pressed(COG_KEY_V)) set_common(SHOW, SHOW_BOTH); if (pressed(COG_KEY_B)) set_common(SHOW, SHOW_TWICE); if (pressed(COG_KEY_L)) set_common(LENS, !common[LENS]);
    if (down(COG_KEY_F)) { const cog_vec2 m = platform_api->get_mouse_position(); focus = (cog_vec2){m.x / (float)target_size.w, m.y / (float)target_size.h}; }
    if (pressed(COG_KEY_M)) set_common(MOTION, (common[MOTION] + 1) % 3);
    if (pressed(COG_KEY_H)) is_hidden = !is_hidden, ((cog_visibility *)ecs_api->entity_write(ui_world, ui_root, scene_api->visibility_component()))->visible = !is_hidden;
    if (pressed(COG_KEY_ESCAPE)) platform_api->quit();
}

// ---- what moves

static void move_camera(float by) {
    place *p = &places[common[PLACE]]; const auto down = platform_api->is_key_down; static bool is_held;
    const float ahead = (float)(down(COG_KEY_W) || down(COG_KEY_UP)) - (float)(down(COG_KEY_S) || down(COG_KEY_DOWN)), across = (float)(down(COG_KEY_D) || down(COG_KEY_RIGHT)) - (float)(down(COG_KEY_A) || down(COG_KEY_LEFT)), rise = (float)down(COG_KEY_E) - (float)down(COG_KEY_Q);
    if (!platform_api->is_mouse_button_down(COG_MOUSE_LEFT)) is_held = false; else if (!is_held) is_held = platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT) && !ui_api->is_pointer_taken(ui);
    const cog_vec2 moved = is_held ? platform_api->get_mouse_delta() : (cog_vec2){0}; if ((ahead || across || rise || moved.x || moved.y) && common[MOTION] != FREE) set_common(MOTION, FREE);
    const step *s = &steps[step_now]; const bool own = has_step_eye && s->speed; const v3 start = has_step_eye ? step_eye : p->eye, way_ = own ? s->way : p->way; const float start_yaw = has_step_eye ? s->yaw : p->yaw, long_ = cog_vec3_length(way_), speed = own ? s->speed : common[PLACE] == MOUNTAINS ? 6 : 2.2f;
    if (common[MOTION] == WALK) { const float way = fmodf((float)place_seconds * speed, 2 * long_); stand = add(start, mul(way_, (way < long_ ? way : 2 * long_ - way) / long_)); }
    if (common[MOTION] == LOOK) yaw = start_yaw + .7f * sinf((float)place_seconds * .6f);
    if (common[MOTION] == FREE) { const float turn = 2.f / (float)platform_api->get_window_size().h, fast = (down(COG_KEY_LEFT_SHIFT) ? 6 : 1) * (common[PLACE] == MOUNTAINS ? 30.f : 3.5f); yaw += moved.x * turn, pitch = cog_clamp(pitch + moved.y * turn, -1.55f, 1.5f);
        const cog_quat q = cog_quat_from_euler(pitch, yaw, 0); stand = add(stand, mul(add(cog_quat_rotate(q, (v3){across, 0, -ahead}), (v3){0, rise, 0}), fast * by)); }
    eye = stand;
    *(cog_transform *)ecs_api->entity_write(p->world, p->camera, scene_api->transform_component()) = (cog_transform){eye, cog_quat_from_euler(pitch, yaw, 0), {1, 1, 1}};
    if (p->sky.generation) *(cog_transform *)ecs_api->entity_write(p->world, p->sky, scene_api->transform_component()) = (cog_transform){eye, cog_quat_identity(), {4000, 4000, 4000}};
}
static bool load_table(void) {   // Blender's own curve, 57 a side
    static cog_file file; if (blender_table.id) return true; if (!file.id) file = fs_api->read("blender_agx.bin"); if (fs_api->poll(file) != COG_FILE_READY) return false;
    blender_table = gfx_api->texture_create(NEW, &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_3D, .format = COG_GFX_FORMAT_RGBA16F, .size = {57, 57}, .layers = 57, .data = fs_api->get_data(file)}); return true;
}
static void update(void *) {
    static double last, smoothed, since, started; const double now = core_api->get_time(), by = last ? fmin(now - last, .1) : 0; last = now; smoothed += (by - smoothed) * .05, since += by;
    ui_api->input(ui);
    if (!is_ready) { bool all = true; for (int i = 0; i < MODEL_COUNT; i++) all &= ecs_api->prefab_get_state(prefabs[i], true) == COG_RESOURCE_READY; all &= load_table(); if (all) { is_ready = true, started = now; take_step(0); core_api->log(COG_LOG_INFO, "loaded"); } }
    if (is_ready) {
        answer_controls(); place_seconds += by; place *p = &places[common[PLACE]];
        move_camera((float)by);
        const cog_quat sun = cog_quat_from_euler(-(suns[common[SUN]]) * PI / 180, sun_yaw, 0); to_sun = cog_quat_rotate(sun, (v3){0, 0, 1}); ((cog_light *)ecs_api->entity_write(p->world, p->sun, scene_api->light_component()))->color = common[PLACE] == NIGHT || common[PLACE] == DUSK ? (v3){.5f, .6f, 1} : common[PLACE] == STUDIO ? (v3){1, 1, 1} : common[SUN] < 2 ? (v3){1, .72f, .46f} : (v3){1, .95f, .86f};
        ((cog_transform *)ecs_api->entity_write(p->world, p->sun, scene_api->transform_component()))->rotation = sun;
        for (int i = 0; i < p->walker_count; i++) { const walker *w = &p->walkers[i]; if (!w->speed) continue; cog_transform t; const float gone = (float)place_seconds * w->speed + w->phase;
            if (w->radius) { const float a = gone / w->radius; t = at(add(w->middle, (v3){w->radius * cosf(a), 0, -w->radius * sinf(a)}), a + PI, 1); }
            else { const v3 d = cog_vec3_sub(w->to, w->middle); const float long_ = cog_vec3_length(d), g = fmodf(gone, 2 * long_); const bool is_back = g > long_; t = at(add(w->middle, mul(d, (is_back ? 2 * long_ - g : g) / long_)), atan2f(d.x, d.z) + (is_back ? PI : 0), 1); }
            *(cog_transform *)ecs_api->entity_write(p->world, w->entity, scene_api->transform_component()) = t; }
        for (int i = 0; i < mover_counts[common[PLACE]]; i++) { const mover *m = &movers[common[PLACE]][i]; const float a = (float)place_seconds * m->speed + m->phase; cog_transform t = at(add(m->middle, (v3){m->radius * cosf(a), m->radius * .3f * sinf(1.7f * a), m->radius * sinf(a)}), 0, m->scale); if (!m->radius) t.rotation = cog_quat_from_euler(0, 0, a); *(cog_transform *)ecs_api->entity_write(p->world, m->entity, scene_api->transform_component()) = t; }
        if (common[PLACE] == ROOM) { const float t = cog_clamp((.8f - eye.z) / 2.4f, 0, 1), wanted = (eye.z < -10 || fabsf(eye.x) > 4) ? 0 : 3.2f * t * t * (3 - 2 * t); room_stops += (wanted - room_stops) * (float)(1 - exp(-by * 3)); } else room_stops = 0;
        ui_api->update(ui); scene_api->update(ui_scene); scene_api->update(p->scene);
        if (since > .3) { since = 0; char text[64]; snprintf(text, sizeof text, "%.1f ms a frame", smoothed * 1e3); gfx_api->text_update(info, text, &small); }
        // For pictures without a person: LOOK_LIST, a file of lines "<path>|<set><setting>=<value> ...|<seconds>", a set a, b or c for the common ones, s for the step, h to hide the words, e a place to look from.
        static FILE *list; static double since_told; static char line[600], path[300]; static double wait; static bool is_waiting; const char *name = getenv("LOOK_LIST"); if (!name) return;
        if (!list && !(list = fopen(name, "r"))) { platform_api->quit(); return; }
        if (!is_waiting) { do { if (!fgets(line, sizeof line, list)) { platform_api->quit(); return; } } while (!strchr(line, '|')); char *k = strchr(line, '|'); *k++ = 0; snprintf(path, sizeof path, "%s", line); char *end = strchr(k, '|'); wait = end ? atof(end + 1) : 2; if (end) *end = 0; is_waiting = true, since_told = now;
            while (*k) { char set; int which, value, used; if (sscanf(k, " %c%d=%d%n", &set, &which, &value, &used) != 3) break; k += used;
                if (set == 's') take_step(which - 1); if (set == 'a' || set == 'b') sets[set - 'a'][which] = value; if (set == 'c') { common[which] = value; if (which == PLACE) has_step_eye = false, enter_place(); } if (set == 'h') ((cog_visibility *)ecs_api->entity_write(ui_world, ui_root, scene_api->visibility_component()))->visible = value; if (set == 'e') { float e[5]; sscanf(k, " %f %f %f %f %f%n", &e[0], &e[1], &e[2], &e[3], &e[4], &used); k += used; stand = step_eye = (v3){e[0], e[1], e[2]}, sun_yaw += e[3] - yaw, yaw = e[3], pitch = e[4], has_step_eye = true, common[MOTION] = FREE; } }
            for (int i = 0; i < button_count; i++) name_button(&buttons[i]); }
        if (now - since_told < wait) return; is_read_asked = true; if (!read_back.id || gfx_api->readback_poll(read_back) != COG_GFX_READBACK_READY) return;
        const cog_bytes data = gfx_api->readback_get_data(read_back); const cog_size size = gfx_api->readback_get_size(read_back); const bool is_bgra = gfx_api->get_screen_format() == COG_GFX_FORMAT_BGRA8_SRGB; FILE *f = fopen(path, "wb"); fprintf(f, "P6 %d %d 255\n", (int)size.w, (int)size.h);
        for (size_t i = 0; i < data.size; i += 4) { const uint8_t *q = (const uint8_t *)data.ptr + i; fwrite((uint8_t[]){q[is_bgra ? 2 : 0], q[1], q[is_bgra ? 0 : 2]}, 1, 3, f); } fclose(f); gfx_api->readback_close(read_back), read_back = (cog_gfx_readback){0}, is_read_asked = false, is_waiting = false;
    } else { ui_api->update(ui); scene_api->update(ui_scene); }
}

int main(void) {
    cog_plugin_register_builtins(); cog_plugin_register_builtins_3d(); cog_terrain_builtin_register(); cog_decoder_register_builtins();
    core_api = cog_core_api_get(), platform_api = cog_platform_api_get(), fs_api = cog_fs_api_get(), gfx_api = cog_gfx_api_get(), ecs_api = cog_ecs_api_get(), scene_api = cog_scene_api_get(), terrain_api = cog_terrain_api_get(), ui_api = cog_ui_api_get(), mesh_anim_api = cog_mesh_anim_api_get();
    platform_api->set_window_title("cog: PROTOTYPE, tone mapping, bloom and smooth edges"); platform_api->set_window_size((cog_size){1600, 900});
    fs_api->mount_read_only(fs_api->create_pack("data.pack"), "", 10);
    ui_world = ecs_api->world_create(), ui_scene = scene_api->create(ui_world), ui = ui_api->create(ui_scene);
    for (int i = 0; i < MODEL_COUNT; i++) prefabs[i] = ecs_api->prefab_get(model_names[i]); ecs_api->prefabs_load(prefabs, MODEL_COUNT, true); walk_motion = mesh_anim_api->motion_get("walker.glb#motion/Walk_Loop"), idle_motion = mesh_anim_api->motion_get("walker.glb#motion/Idle_Loop");
    memcpy(sets[0], settled, sizeof settled), memcpy(sets[1], settled, sizeof settled); make_paints(); edge_sampler = gfx_api->sampler_create(NEW, &(cog_gfx_sampler_desc){.address = COG_GFX_ADDRESS_CLAMP}); khronos_picture = gfx_api->texture_get("khronos.png");
    sky_material = scene_api->material_create(NEW, &(cog_material_desc){.shader = gfx_api->shader_create(NEW, sky_wgsl, nullptr, 0), .cull = COG_GFX_CULL_NONE, .no_depth_write = true}); make_controls();
    platform_api->on_update(update, nullptr); platform_api->on_render(render, nullptr); cog_run(); return 0;
}
