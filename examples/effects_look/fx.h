// PROTOTYPE, throwaway: the effects, each a few layers, each layer an emitter with the numbers of the few functions that
// particlefx would have: one spawn function, fx_cone, and the life functions fx_forces, fx_over_life and fx_along; and
// rain and snow by fx_weather, which fills a box about the camera. main.c has the stage and what is asked.

enum { I_SMOKE = 0, I_FLAME = 4, I_DOT = 8, I_HARD, I_RING, I_STAR, I_FLAKE, I_BURST, I_BURNING = 100 };
enum { MOST_PARTICLES = 6000, MOST_LAYERS = 8, MOST_EMITTERS = 64 };
typedef struct key { float at, r, g, b, a; } key;       // a colour over life, linear
typedef struct layer {
    const char *name;
    // cog_particle_emitter
    float rate; int burst; float delay, duration; bool loops, prewarm; float lifetime[2];
    // fx_cone, the spawn function: where, which way, how fast, how large, how turned
    v3 from, box; float angle; bool is_outward; float speed[2], size[2], spin[2]; bool is_turned;
    // fx_forces
    v3 gravity; float drag, swirl, noise, noise_size;
    // fx_over_life
    float grows[2], grow_ease; key keys[4];
    // fx_along
    float along; float trail;                            // seconds of flight that it is long by; seconds of a cog_trail in its place
    // its image and material
    int image, images; int frames; float fps; float cover; bool is_lit; float dissolves; bool is_flat;
    // a cog_light
    v3 light; float light_range; float flicker;
} layer;
typedef struct effect { const char *name; layer layers[MOST_LAYERS]; } effect;

#define UP {0, 1, 0}
enum { FIRE, SMOKE_COLUMN, SPARKS_BURST, EXPLOSION, DUST, MAGIC, PICKUP, MUZZLE, FIRE_FIRST, FIRE_PUFFS, EFFECT_COUNT };
static const effect effects[EFFECT_COUNT] = {
    [FIRE] = {"fire", {
        {"flames", .rate = 5.5f, .prewarm = true, .lifetime = {.7f, 1.2f}, .from = {0, .68f, 0}, .box = {.16f, .03f, .16f}, .angle = .1f, .speed = {.05f, .25f}, .size = {1.15f, 2.0f}, .spin = {-.08f, .08f}, .grows = {.85f, 1.05f},
         .keys = {{0, 1, 1, 1, 0}, {.25f, 1, 1, 1, .85f}, {.7f, 1, 1, 1, .8f}, {1, 1, .8f, .7f, 0}}, .image = I_BURNING, .images = 32, .frames = 32, .fps = 26, .cover = .45f},
        {"glow", .rate = 3, .prewarm = true, .lifetime = {.5f, .8f}, .from = {0, .45f, 0}, .box = {.08f, .05f, .08f}, .size = {1.5f, 2.1f}, .grows = {1, 1}, .keys = {{0, 1, .3f, .05f, 0}, {.5f, 1, .32f, .06f, .16f}, {1, 1, .25f, .04f, 0}}, .image = I_DOT, .images = 1},
        {"smoke", .rate = 6, .prewarm = true, .lifetime = {2.4f, 3.8f}, .from = {0, 1.25f, 0}, .box = {.15f, .1f, .15f}, .angle = .2f, .speed = {.7f, 1.1f}, .size = {.5f, .8f}, .spin = {-.5f, .5f}, .is_turned = true, .gravity = {.12f, .25f, 0}, .drag = .25f, .noise = .5f, .noise_size = 1.4f,
         .grows = {.7f, 2.8f}, .keys = {{0, .06f, .055f, .05f, 0}, {.2f, .07f, .065f, .06f, .34f}, {1, .14f, .14f, .14f, 0}}, .image = I_SMOKE, .images = 4, .cover = 1, .is_lit = true, .dissolves = .7f},
        {"embers", .rate = 16, .prewarm = true, .lifetime = {.8f, 1.9f}, .from = {0, .3f, 0}, .box = {.2f, .05f, .2f}, .angle = .5f, .speed = {.9f, 2.6f}, .size = {.018f, .036f}, .gravity = {.1f, .6f, 0}, .drag = .8f, .noise = 3.2f, .noise_size = .6f,
         .grows = {1, .3f}, .keys = {{0, 1, .6f, .2f, 1}, {.6f, 1, .3f, .05f, 1}, {1, .6f, .05f, .01f, 0}}, .along = .02f, .image = I_DOT, .images = 1},
        {"light", .light = {1, .48f, .16f}, .light_range = 7, .flicker = 1, .from = {0, .95f, 0}}}},
    [FIRE_PUFFS] = {"fire of puffs", {
        {"flames", .rate = 110, .prewarm = true, .lifetime = {.45f, 1.0f}, .from = {0, .12f, 0}, .box = {.24f, .04f, .24f}, .angle = .12f, .speed = {.7f, 1.5f}, .size = {.34f, .6f}, .spin = {-2, 2}, .is_turned = true, .gravity = {0, 1.2f, 0}, .drag = .5f, .noise = 1.8f, .noise_size = .6f,
         .grows = {1, .25f}, .keys = {{0, 1, .36f, .07f, 0}, {.1f, 1, .40f, .08f, .5f}, {.5f, 1, .22f, .03f, .42f}, {1, .7f, .08f, .01f, 0}}, .image = I_SMOKE, .images = 4, .dissolves = .6f},
        {"smoke", .rate = 6, .prewarm = true, .lifetime = {2.4f, 3.8f}, .from = {0, 1.25f, 0}, .box = {.15f, .1f, .15f}, .angle = .2f, .speed = {.7f, 1.1f}, .size = {.5f, .8f}, .spin = {-.5f, .5f}, .is_turned = true, .gravity = {.12f, .25f, 0}, .drag = .25f, .noise = .5f, .noise_size = 1.4f,
         .grows = {.7f, 2.8f}, .keys = {{0, .06f, .055f, .05f, 0}, {.2f, .07f, .065f, .06f, .34f}, {1, .14f, .14f, .14f, 0}}, .image = I_SMOKE, .images = 4, .cover = 1, .is_lit = true, .dissolves = .7f},
        {"embers", .rate = 16, .prewarm = true, .lifetime = {.8f, 1.9f}, .from = {0, .3f, 0}, .box = {.2f, .05f, .2f}, .angle = .5f, .speed = {.9f, 2.6f}, .size = {.018f, .036f}, .gravity = {.1f, .6f, 0}, .drag = .8f, .noise = 3.2f, .noise_size = .6f,
         .grows = {1, .3f}, .keys = {{0, 1, .6f, .2f, 1}, {.6f, 1, .3f, .05f, 1}, {1, .6f, .05f, .01f, 0}}, .along = .02f, .image = I_DOT, .images = 1},
        {"light", .light = {1, .48f, .16f}, .light_range = 7, .flicker = 1, .from = {0, .95f, 0}}}},
    [FIRE_FIRST] = {"fire", {
        {"flames", .rate = 34, .prewarm = true, .lifetime = {.55f, 1.05f}, .from = {0, .22f, 0}, .box = {.26f, .05f, .26f}, .angle = .22f, .speed = {.5f, 1.1f}, .size = {.55f, .85f}, .spin = {-.5f, .5f}, .gravity = {0, 1.5f, 0}, .drag = .6f, .noise = 1.1f, .noise_size = .8f,
         .grows = {1, .35f}, .grow_ease = 1, .keys = {{0, 1, .30f, .05f, 0}, {.12f, 1, .50f, .12f, .55f}, {.5f, 1, .22f, .03f, .5f}, {1, .5f, .04f, .01f, 0}}, .image = I_FLAME, .images = 4, .dissolves = .5f},
        {"heart", .rate = 12, .prewarm = true, .lifetime = {.35f, .6f}, .from = {0, .2f, 0}, .box = {.14f, .03f, .14f}, .angle = .1f, .speed = {.3f, .6f}, .size = {.5f, .7f}, .grows = {1, .5f}, .grow_ease = 1, .keys = {{0, 1, .62f, .25f, 0}, {.3f, 1, .66f, .28f, .5f}, {1, 1, .3f, .06f, 0}}, .image = I_DOT, .images = 1},
        {"smoke", .rate = 7, .prewarm = true, .lifetime = {2.4f, 3.8f}, .from = {0, 1.0f, 0}, .box = {.15f, .1f, .15f}, .angle = .2f, .speed = {.7f, 1.1f}, .size = {.5f, .8f}, .spin = {-.5f, .5f}, .is_turned = true, .gravity = {.12f, .25f, 0}, .drag = .25f, .noise = .5f, .noise_size = 1.4f,
         .grows = {.7f, 2.8f}, .keys = {{0, .06f, .055f, .05f, 0}, {.2f, .07f, .065f, .06f, .42f}, {1, .14f, .14f, .14f, 0}}, .image = I_SMOKE, .images = 4, .cover = 1, .is_lit = true, .dissolves = .7f},
        {"embers", .rate = 9, .prewarm = true, .lifetime = {.8f, 1.9f}, .from = {0, .3f, 0}, .box = {.2f, .05f, .2f}, .angle = .5f, .speed = {.9f, 2.2f}, .size = {.022f, .04f}, .gravity = {.1f, .6f, 0}, .drag = .8f, .noise = 3.2f, .noise_size = .6f,
         .grows = {1, .3f}, .keys = {{0, 1, .6f, .2f, 1}, {.6f, 1, .3f, .05f, 1}, {1, .6f, .05f, .01f, 0}}, .along = .02f, .image = I_DOT, .images = 1},
        {"light", .light = {1, .48f, .16f}, .light_range = 7, .flicker = 1, .from = {0, .95f, 0}}}},
    [SMOKE_COLUMN] = {"smoke", {
        {"smoke", .rate = 11, .prewarm = true, .lifetime = {4, 6}, .box = {.2f, .05f, .2f}, .angle = .15f, .speed = {1, 1.5f}, .size = {.8f, 1.1f}, .spin = {-.35f, .35f}, .is_turned = true, .gravity = {.22f, .12f, .05f}, .drag = .18f, .noise = .55f, .noise_size = 2,
         .grows = {.8f, 3.6f}, .keys = {{0, .2f, .2f, .21f, 0}, {.1f, .2f, .2f, .21f, .6f}, {.5f, .3f, .3f, .31f, .38f}, {1, .42f, .42f, .44f, 0}}, .image = I_SMOKE, .images = 4, .cover = 1, .is_lit = true, .dissolves = .7f}}},
    [SPARKS_BURST] = {"sparks", {
        {"sparks", .burst = 46, .lifetime = {.35f, .95f}, .box = {.04f, .04f, .04f}, .angle = 1.25f, .speed = {2, 7.5f}, .size = {.026f, .045f}, .gravity = {0, -9.8f, 0}, .drag = .9f, .grows = {1, .4f}, .keys = {{0, 1, .92f, .7f, 1}, {.4f, 1, .6f, .2f, 1}, {1, .9f, .15f, .02f, 0}}, .along = .06f, .image = I_DOT, .images = 1},
        {"glint", .burst = 1, .lifetime = {.09f, .11f}, .size = {.55f, .7f}, .is_turned = true, .grows = {1, .4f}, .keys = {{0, 1, .85f, .6f, 1}, {1, 1, .5f, .1f, 0}}, .image = I_BURST, .images = 1},
        {"light", .light = {1, .7f, .35f}, .light_range = 4, .duration = .16f}}},
    [EXPLOSION] = {"explosion", {
        {"flash", .burst = 1, .lifetime = {.12f, .12f}, .size = {5.5f, 5.5f}, .grows = {.7f, 1.15f}, .keys = {{0, 1, .9f, .7f, 1}, {1, 1, .5f, .15f, 0}}, .image = I_DOT, .images = 1},
        {"ring", .burst = 1, .lifetime = {.38f, .38f}, .from = {0, .05f, 0}, .size = {7, 7}, .grows = {.1f, 1}, .grow_ease = -1, .keys = {{0, 1, .8f, .55f, .55f}, {1, .8f, .6f, .5f, 0}}, .image = I_RING, .images = 1, .is_flat = true},
        {"fireball", .burst = 26, .lifetime = {.45f, .95f}, .box = {.35f, .25f, .35f}, .angle = 1.5f, .is_outward = true, .speed = {1.5f, 5.5f}, .size = {.9f, 1.6f}, .spin = {-1.6f, 1.6f}, .is_turned = true, .gravity = {0, 1.8f, 0}, .drag = 3.6f, .noise = 1.5f, .noise_size = 1,
         .grows = {.5f, 1.5f}, .grow_ease = -1, .keys = {{0, 1, .82f, .45f, 1}, {.25f, 1, .42f, .08f, .95f}, {.6f, .55f, .09f, .015f, .8f}, {1, .06f, .04f, .035f, 0}}, .image = I_SMOKE, .images = 4, .cover = .45f, .dissolves = .8f},
        {"smoke", .burst = 22, .delay = .08f, .lifetime = {1.6f, 3.4f}, .box = {.6f, .4f, .6f}, .angle = 1.5f, .is_outward = true, .speed = {.8f, 3.4f}, .size = {1.1f, 1.9f}, .spin = {-.6f, .6f}, .is_turned = true, .gravity = {.15f, .55f, 0}, .drag = 2.2f, .noise = .6f, .noise_size = 1.5f,
         .grows = {.6f, 2}, .grow_ease = -1, .keys = {{0, .07f, .06f, .055f, 0}, {.1f, .08f, .07f, .065f, .75f}, {.5f, .13f, .125f, .12f, .5f}, {1, .2f, .2f, .2f, 0}}, .image = I_SMOKE, .images = 4, .cover = 1, .is_lit = true, .dissolves = .7f},
        {"sparks", .burst = 50, .lifetime = {.5f, 1.3f}, .box = {.1f, .1f, .1f}, .angle = 1.3f, .speed = {4, 13}, .size = {.04f, .075f}, .gravity = {0, -9.8f, 0}, .drag = 1.1f, .grows = {1, .3f}, .keys = {{0, 1, .9f, .6f, 1}, {.5f, 1, .5f, .12f, 1}, {1, .8f, .1f, .01f, 0}}, .along = .06f, .image = I_DOT, .images = 1},
        {"light", .light = {1, .6f, .25f}, .light_range = 16, .duration = .5f}}},
    [DUST] = {"dust", {
        {"dust", .burst = 16, .lifetime = {.5f, 1.1f}, .from = {0, .08f, 0}, .box = {.18f, .02f, .18f}, .angle = 1.45f, .is_outward = true, .speed = {.8f, 2.2f}, .size = {.28f, .5f}, .spin = {-.9f, .9f}, .is_turned = true, .gravity = {0, .25f, 0}, .drag = 3.4f, .grows = {.6f, 1.9f}, .grow_ease = -1,
         .keys = {{0, .48f, .42f, .33f, .5f}, {.3f, .48f, .42f, .33f, .38f}, {1, .5f, .45f, .36f, 0}}, .image = I_SMOKE, .images = 4, .cover = 1, .is_lit = true, .dissolves = .7f}}},
    [MAGIC] = {"magic", {
        {"motes", .rate = 42, .prewarm = true, .lifetime = {1.1f, 2.3f}, .box = {.75f, .03f, .75f}, .angle = .1f, .speed = {.35f, 1.1f}, .size = {.05f, .12f}, .gravity = {0, .35f, 0}, .drag = .3f, .swirl = 2.1f, .noise = .5f, .noise_size = .7f, .grows = {1, .2f}, .keys = {{0, .35f, .75f, 1, 0}, {.2f, .35f, .8f, 1, 1}, {.6f, .55f, .35f, 1, 1}, {1, .6f, .15f, 1, 0}}, .image = I_DOT, .images = 1},
        {"glints", .rate = 7, .prewarm = true, .lifetime = {.35f, .7f}, .from = {0, .7f, 0}, .box = {.6f, .7f, .6f}, .size = {.16f, .34f}, .spin = {-1, 1}, .grows = {.2f, 1}, .keys = {{0, .8f, .95f, 1, 0}, {.4f, .9f, .97f, 1, 1}, {1, .6f, .5f, 1, 0}}, .image = I_STAR, .images = 1},
        {"ring", .rate = 1.1f, .prewarm = true, .lifetime = {1.4f, 1.4f}, .from = {0, .03f, 0}, .size = {2.1f, 2.1f}, .grows = {.35f, 1}, .grow_ease = -1, .keys = {{0, .3f, .7f, 1, 0}, {.25f, .35f, .6f, 1, .5f}, {1, .5f, .2f, 1, 0}}, .image = I_RING, .images = 1, .is_flat = true},
        {"light", .light = {.35f, .5f, 1}, .light_range = 4, .from = {0, .6f, 0}, .flicker = .25f}}},
    [PICKUP] = {"pickup", {
        {"stars", .burst = 14, .lifetime = {.45f, .8f}, .angle = 3.14f, .is_outward = true, .speed = {1.6f, 3.2f}, .size = {.14f, .3f}, .spin = {-4, 4}, .is_turned = true, .gravity = {0, -2.5f, 0}, .drag = 2.6f, .grows = {1, .2f}, .keys = {{0, 1, .95f, .6f, 1}, {.6f, 1, .75f, .2f, 1}, {1, 1, .4f, .05f, 0}}, .image = I_STAR, .images = 1},
        {"ring", .burst = 1, .lifetime = {.35f, .35f}, .size = {1.5f, 1.5f}, .grows = {.2f, 1}, .grow_ease = -1, .keys = {{0, 1, .9f, .5f, .8f}, {1, 1, .6f, .1f, 0}}, .image = I_RING, .images = 1}}},
    [MUZZLE] = {"muzzle flash", {
        {"flash", .burst = 2, .lifetime = {.045f, .07f}, .size = {.35f, .6f}, .is_turned = true, .grows = {.7f, 1}, .keys = {{0, 1, .85f, .5f, 1}, {1, 1, .45f, .1f, .2f}}, .image = I_BURST, .images = 1},
        {"smoke", .burst = 4, .lifetime = {.4f, .9f}, .angle = .3f, .speed = {.5f, 1.8f}, .size = {.12f, .2f}, .spin = {-1, 1}, .is_turned = true, .gravity = {0, .3f, 0}, .drag = 3, .grows = {.7f, 2.4f}, .keys = {{0, .5f, .5f, .5f, .35f}, {1, .6f, .6f, .6f, 0}}, .image = I_SMOKE, .images = 4, .cover = 1, .is_lit = true, .dissolves = .7f},
        {"sparks", .burst = 5, .lifetime = {.12f, .25f}, .angle = .35f, .speed = {5, 11}, .size = {.02f, .03f}, .gravity = {0, -9.8f, 0}, .grows = {1, 1}, .keys = {{0, 1, .85f, .5f, 1}, {1, 1, .4f, .05f, 0}}, .along = .03f, .image = I_DOT, .images = 1},
        {"light", .light = {1, .75f, .4f}, .light_range = 5, .duration = .07f}}},
};

// What A and B may differ by.
typedef struct choice { bool has_shapes, is_dissolved, is_lit, has_noise, is_soft, has_lights, is_simple; int sparks; float amount; } choice;
enum { AS_DOTS, STRETCHED_SPRITES, WITH_TRAILS };

typedef struct particle { const layer *of; v3 p, v, middle; float age, lifetime, size, turn, spin, seed, scale; int image; v3 tint; trail *trail; uint8_t emitter; bool is_recolored, is_mirrored; } particle;
typedef struct emitter { const effect *of; v3 p; cog_quat q; float scale; v3 tint; float time, owed[MOST_LAYERS]; bool is_used, is_ending, is_flat_world, is_recolored; cog_entity light; } emitter;
typedef struct pool { particle particles[MOST_PARTICLES]; uint32_t count; emitter emitters[MOST_EMITTERS]; uint32_t state; int set; } pool;
static pool pools[2][2];                                 // the yard's and the 2D place's, for A and for B
typedef struct gpu_particle { v3 p; float size; float color[4]; v3 along; float turn; uint32_t image, flags; float cover, dissolve, z_soft, pad[3]; } gpu_particle;
static_assert(sizeof(gpu_particle) == 80);
enum { F_LIT = 1, F_SOFT = 2, F_FLAT = 4, F_NEAR = 8, F_MIRRORED = 16 };
static gpu_particle gpu[MOST_PARTICLES]; static float depths[MOST_PARTICLES]; static uint32_t places_[MOST_PARTICLES];

static float pick(pool *l, float a, float b) { l->state ^= l->state << 13; l->state ^= l->state >> 17; l->state ^= l->state << 5; return a + (b - a) * (float)(l->state >> 8) / (float)(1u << 24); }

// fx_cone: a box, a cone about the emitter's up, or outward from its middle, and ranges. An emitter scaled is scaled whole.
static void spawn(pool *l, const choice *c, emitter *e, int index, int which, float age) {
    const layer *y = &e->of->layers[which]; if (l->count == MOST_PARTICLES) return; particle *p = &l->particles[l->count++]; const float s = e->scale;
    const v3 in = {pick(l, -1, 1) * y->box.x, pick(l, -1, 1) * y->box.y, pick(l, -1, 1) * y->box.z}; const float around = pick(l, 0, 2 * PI), off = y->angle * sqrtf(pick(l, 0, 1));
    v3 way = {cosf(around) * sinf(off), cosf(off), sinf(around) * sinf(off)}; if (y->is_outward && !e->is_flat_world) way = cog_vec3_normalize(add(way, mul(in, .5f)));
    if (e->is_flat_world) { const float a = pick(l, -1, 1) * y->angle; way = (v3){sinf(a), cosf(a), 0}; }
    *p = (particle){.of = y, .p = add(e->p, mul(cog_quat_rotate(e->q, add(y->from, e->is_flat_world ? (v3){in.x, in.y, 0} : in)), s)), .v = mul(cog_quat_rotate(e->q, way), s * pick(l, y->speed[0], y->speed[1])), .middle = e->p, .age = age, .lifetime = pick(l, y->lifetime[0], y->lifetime[1]), .size = s * pick(l, y->size[0], y->size[1]),
        .turn = y->is_turned ? pick(l, 0, 2 * PI) : 0, .spin = pick(l, y->spin[0], y->spin[1]), .seed = pick(l, 0, 100), .scale = s, .image = y->image + (c->has_shapes ? (int)pick(l, 0, (float)y->images - .001f) : 0), .tint = e->tint, .emitter = (uint8_t)index, .is_recolored = e->is_recolored};
    if (!c->has_shapes && y->images > 1) p->image = I_DOT;
    p->is_mirrored = y->frames && pick(l, 0, 1) > .5f;
}
static v3 get_noise(v3 p, float t) {                     // a field that flows: sines of several lengths, no texture
    return (v3){sinf(p.y * 1.7f + t) + .6f * sinf(p.z * 2.9f - 1.3f * t + 1) + .4f * sinf(p.y * 5.1f + 2.1f * t), sinf(p.z * 1.9f + .8f * t) * .7f + .5f * sinf(p.x * 3.3f + 1.7f * t), sinf(p.x * 2.1f - t + 2) + .6f * sinf(p.y * 3.1f + 1.1f * t)};
}
static float ease_by(float u, float e) { return e > 0 ? u * u : e < 0 ? 1 - (1 - u) * (1 - u) * (1 - u) : u; }
static void live(pool *l, const choice *c, float by, float now) {
    for (uint32_t i = 0; i < l->count;) {
        particle *p = &l->particles[i]; const layer *y = p->of; p->age += by; if (p->age >= p->lifetime) { if (p->trail) p->trail->has_thing = false; *p = l->particles[--l->count]; continue; } i++;
        v3 a = mul(y->gravity, p->scale); if (y->noise && c->has_noise) a = add(a, mul(get_noise(add(mul(p->p, 1 / (y->noise_size * p->scale)), (v3){p->seed * .03f, 0, 0}), now * 1.2f), y->noise * p->scale));
        if (y->swirl) { const v3 d = cog_vec3_sub(p->p, p->middle); const float w = y->swirl; p->p.x += -d.z * w * by, p->p.z += d.x * w * by; }
        p->v = add(p->v, mul(a, by)); p->v = mul(p->v, expf(-y->drag * by)); p->p = add(p->p, mul(p->v, by)); p->turn += p->spin * by;
    }
}
static void run_emitters(pool *l, const choice *c, float by, float now) {
    for (int k = 0; k < MOST_EMITTERS; k++) {
        emitter *e = &l->emitters[k]; if (!e->is_used) continue; const float before = e->time; e->time += by; bool is_over = true;
        for (int i = 0; i < MOST_LAYERS && e->of->layers[i].name; i++) {
            const layer *y = &e->of->layers[i]; if (c->is_simple && i > 0 && strcmp(y->name, "smoke") && strcmp(y->name, "fireball")) continue;
            if (y->light_range) { if (e->time < y->duration) is_over = false; continue; }
            if (y->burst) { if (e->time <= y->delay) is_over = false; if (before <= y->delay && e->time > y->delay) for (int n = y->burst > 1 ? (int)((float)y->burst * c->amount) : 1; n > 0; n--) spawn(l, c, e, k, i, 0); continue; }
            if (e->is_ending) continue; is_over = false; e->owed[i] += by * y->rate * c->amount; while (e->owed[i] >= 1) e->owed[i] -= 1, spawn(l, c, e, k, i, by * pick(l, 0, 1));
        }
        if (is_over) e->is_used = false;
    }
    live(l, c, by, now);
}
static emitter *emit(pool *l, const choice *c, int effect_, v3 p, cog_quat q, float scale, v3 tint) {
    for (int k = 0; k < MOST_EMITTERS; k++) { emitter *e = &l->emitters[k]; if (e->is_used || e->light.generation) continue; *e = (emitter){.of = &effects[effect_], .p = p, .q = q, .scale = scale, .tint = tint, .is_used = true, .time = -1e-4f}; (void)c; return e; } return nullptr;
}
static void color_at(const layer *y, float u, float out[4]) {
    const key *k = y->keys; int i = 0; while (i < 3 && k[i + 1].at > 0 && u > k[i + 1].at) i++;
    const key *a = &k[i], *b = i < 3 && k[i + 1].at > 0 ? &k[i + 1] : a; const float t = b == a ? 0 : cog_clamp((u - a->at) / (b->at - a->at), 0, 1); out[0] = cog_lerp(a->r, b->r, t), out[1] = cog_lerp(a->g, b->g, t), out[2] = cog_lerp(a->b, b->b, t), out[3] = cog_lerp(a->a, b->a, t);
}
static int compare_depths(const void *a, const void *b) { const float x = depths[*(const uint32_t *)a], y = depths[*(const uint32_t *)b]; return (x < y) - (x > y); }

// rain and snow: a box about the camera in which nothing is born or dies; what leaves it comes in on the other side.
typedef struct drop { v3 p; float seed; } drop; static drop drops[3000]; static constexpr float BOX = 7.5f;
static uint32_t put_weather(uint32_t n, int kind, v3 eye, float now, float by, float amount, bool is_moved) {
    const int count = (int)((float)(kind == 1 ? 2600 : 3000) * amount); static bool is_made; if (!is_made) { is_made = true; for (int i = 0; i < 3000; i++) { uint32_t h = (uint32_t)i * 2654435761u; drops[i] = (drop){{(float)(h % 2200) / 100, (float)(h / 2200 % 2200) / 100, (float)((h * 7919u) >> 8) / 16777216 * 22}, (float)(i % 97)}; } }
    for (int i = 0; i < count && i < 3000 && n < MOST_PARTICLES; i++) { drop *d = &drops[i]; const float s = .8f + .4f * (float)(i % 11) / 10;
        const v3 v = kind == 1 ? (v3){.9f, -9.5f * s, .4f} : (v3){.45f + .5f * sinf(now * .9f + d->seed), -1.05f * s, .5f * cosf(now * .7f + d->seed * 1.3f)}; if (is_moved) d->p = add(d->p, mul(v, by));
        v3 p; p.x = eye.x + fmodf(fmodf(d->p.x - eye.x, 2 * BOX) + 2 * BOX, 2 * BOX) - BOX, p.y = eye.y + fmodf(fmodf(d->p.y - eye.y, 2 * BOX) + 2 * BOX, 2 * BOX) - BOX, p.z = eye.z + fmodf(fmodf(d->p.z - eye.z, 2 * BOX) + 2 * BOX, 2 * BOX) - BOX; if (p.y < .02f) continue;
        const v3 o = cog_vec3_sub(p, eye); const float far = cog_vec3_length(o), fade = cog_clamp((BOX - far) / 2.5f, 0, 1); if (fade <= 0) continue;
        gpu[n] = (gpu_particle){.p = p, .size = kind == 1 ? .016f : .062f * s, .color = {.75f, .82f, .95f, (kind == 1 ? .5f : .95f) * fade}, .along = kind == 1 ? mul(v, .06f) : (v3){0}, .turn = d->seed + now * .6f, .image = kind == 1 || !(i % 3) ? I_DOT : i % 2 ? I_FLAKE : I_DOT, .flags = F_LIT | F_NEAR, .cover = .55f}; depths[n] = far * far; n++; }
    // the rain's splashes: rings that open on the ground, each place anew every third of a second
    for (int i = 0; kind == 1 && i < (int)(260 * amount) && n < MOST_PARTICLES; i++) { const float t = now / .33f + (float)i * .137f, u = t - floorf(t); uint32_t h = ((uint32_t)floorf(t) * 7919u + (uint32_t)i) * 2654435761u; h ^= h >> 15, h *= 2246822519u, h ^= h >> 13; const v3 p = {floorf(eye.x) + (float)(h % 1600) / 100 - 8, .012f, floorf(eye.z) + (float)(h / 1600 % 1600) / 100 - 13}; const v3 o = cog_vec3_sub(p, eye);
        gpu[n] = (gpu_particle){.p = p, .size = .04f + .16f * u, .color = {.8f, .87f, 1, .55f * (1 - u)}, .image = I_RING, .flags = F_LIT | F_FLAT | F_NEAR, .cover = .4f}; depths[n] = cog_vec3_dot(o, o); n++; }
    return n;
}
static uint32_t fill_gpu(pool *l, const choice *c, v3 eye, bool is_flat, uint32_t n) {
    for (uint32_t i = 0; i < l->count && n < MOST_PARTICLES; i++) {
        const particle *p = &l->particles[i]; const layer *y = p->of; const float u = p->age / p->lifetime; const bool is_spark = y->along > 0; if (is_spark && c->sparks == WITH_TRAILS && y->burst) continue; gpu_particle *g = &gpu[n]; float k[4]; color_at(y, u, k);
        const bool is_gone = c->is_dissolved && y->dissolves > 0; if (is_gone) k[3] = k[3] * .35f + .65f * fmaxf(k[3], (u > .15f ? y->keys[1].a : k[3]) * (1 - u * u));   // what goes by being eaten away fades less
        const float size = p->size * cog_lerp(y->grows[0], y->grows[1], ease_by(u, y->grow_ease)); const v3 o = cog_vec3_sub(p->p, eye);
        *g = (gpu_particle){.p = p->p, .size = size, .color = {k[0] * p->tint.x, k[1] * p->tint.y, k[2] * p->tint.z, k[3]}, .along = is_spark && c->sparks == STRETCHED_SPRITES ? mul(p->v, y->along) : (v3){0}, .turn = p->turn, .image = y->frames && p->image >= I_BURNING ? (uint32_t)(I_BURNING + (p->image - I_BURNING + (int)(p->age * y->fps)) % y->frames) : (uint32_t)p->image, .flags = (p->is_mirrored ? F_MIRRORED : 0u) | (y->is_lit && c->is_lit && !is_flat ? F_LIT : 0u) | (c->is_soft && !is_flat && !y->is_flat ? F_SOFT : 0u) | (y->is_flat && !is_flat ? F_FLAT : 0u) | (is_flat ? 0u : F_NEAR),
            .cover = y->cover, .dissolve = is_gone ? y->dissolves * u : 0, .z_soft = fminf(.5f, size * .5f)};
        if (!c->is_lit && y->is_lit && !is_flat) for (int j = 0; j < 3; j++) g->color[j] *= .55f;                 // a middling brightness, as a game would pick where nothing is lit
        if (p->is_recolored && y->frames) g->flags |= 32; else if (p->is_recolored && !y->cover) { const float most = fmaxf(k[0], fmaxf(k[1], k[2])), hot = k[1] / fmaxf(k[0], .01f) * .6f; g->color[0] = most * cog_lerp(p->tint.x, 1, hot), g->color[1] = most * cog_lerp(p->tint.y, 1, hot), g->color[2] = most * cog_lerp(p->tint.z, 1, hot); } else if (p->is_recolored) for (int j = 0; j < 3; j++) g->color[j] = k[j];
        depths[n] = is_flat ? y->cover * 1000 + p->age : cog_vec3_dot(o, o); n++;
    }
    return n;
}

static const char fx_wgsl[] =
"#include cog:wgsl/scene\n#include cog:wgsl/lighting\n"
"struct Particle { p: vec3f, size: f32, color: vec4f, along: vec3f, turn: f32, image: u32, flags: u32, cover: f32, dissolve: f32, z_soft: f32, pad0: f32, pad1: f32, pad2: f32 }\n"
"@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
"@group(1) @binding(0) var<storage> particles: array<Particle>; @group(1) @binding(1) var images: texture_2d<f32>; @group(1) @binding(2) var images_sampler: sampler; @group(1) @binding(3) var flames: texture_2d<f32>;\n"
"struct F { @builtin(position) position: vec4f, @location(0) uv: vec2f, @location(1) color: vec4f, @location(2) height: f32, @location(3) @interpolate(flat) i: u32 }\n"
"fn to_viewer(p: vec3f) -> vec3f { if scene.projection[3][3] == 1.0 { return normalize(vec3f(scene.view[0][2], scene.view[1][2], scene.view[2][2])); } return normalize(scene.camera_position - p); }\n"
"fn light_from_all_sides(p: vec3f, layers: u32) -> vec3f { var sum = scene.ambient_light; for (var i = 0u; i < scene.light_count; i++) { if (lights[i].layers & layers) == 0u { continue; } let l = cog_light_sample(lights[i], p); if all(l.radiance <= vec3f(0.0)) { continue; } sum += l.radiance / COG_PI * cog_shadow(i, p, l.direction); } return sum; }\n"
"@vertex fn vs_color(@location(0) corner: vec3f) -> F { var o: F; o.position = vec4f(0.0, 0.0, 2.0, 1.0); let k = u32(corner.z); let q = particles[k]; if q.size <= 0.0 { return o; }\n"
" let v = to_viewer(q.p); let top = vec3f(scene.view[0][1], scene.view[1][1], scene.view[2][1]); var right = normalize(cross(top, v)); var up = cross(v, right); var size = vec2f(q.size);\n"
" if (q.flags & 4u) != 0u { right = vec3f(1.0, 0.0, 0.0); up = vec3f(0.0, 0.0, -1.0); }\n"
" else if dot(q.along, q.along) > 0.0 { let a = q.along - v * dot(q.along, v); let l = length(a); if l > 1e-5 { up = a / l; } right = cross(up, v); size.y = max(size.x, l + size.x); }\n"
" else { let c = cos(q.turn); let s = sin(q.turn); let r = right * c + up * s; up = up * c - right * s; right = r; }\n"
" let p = q.p + (right * corner.x * size.x + up * corner.y * size.y) * 0.5; o.position = scene.projection * scene.view * vec4f(p, 1.0); o.height = p.y; o.i = k;\n"
" o.uv = (vec2f(f32(q.image % 4u), f32(q.image / 4u)) + vec2f(corner.x * 0.49 + 0.5, 0.5 - corner.y * 0.49)) / 4.0; if q.image >= 100u { let m = q.image - 100u; let side = select(1.0, -1.0, (q.flags & 16u) != 0u); o.uv = (vec2f(f32(m % 8u), f32(m / 8u)) + vec2f(corner.x * side * 0.49 + 0.5, 0.5 - corner.y * 0.49)) / vec2f(8.0, 4.0); } o.color = q.color; if (q.flags & 1u) != 0u { o.color = vec4f(o.color.rgb * light_from_all_sides(p, q.flags >> 8u), o.color.a); }\n"
" if (q.flags & 8u) != 0u { o.color.a *= smoothstep(0.15, 1.1, length(scene.camera_position - q.p)); } return o; }\n"
"@fragment fn fs_color(in: F) -> @location(0) vec4f { let q = particles[in.i]; var a = textureSample(images, images_sampler, in.uv).a; let burning = textureSample(flames, images_sampler, in.uv); var fire = vec3f(1.0); if q.image >= 100u { a = burning.a; fire = select(burning.rgb, burning.bgr + vec3f(0.0, 0.1, 0.0), (q.flags & 32u) != 0u); } if q.dissolve > 0.0 { a = smoothstep(q.dissolve, q.dissolve + 0.35, a) * mix(a, 1.0, 0.35); } a *= in.color.a;\n"
" if (q.flags & 2u) != 0u { a *= smoothstep(0.0, 1.0, in.height / max(q.z_soft, 1e-4)); } a = saturate(a); return vec4f(in.color.rgb * fire * a, a * q.cover); }\n";
