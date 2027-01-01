// The props and the characters of the benchmark, made in code (bench.h).
//
// What levels save hangs on how many triangles models have and on how well they simplify, so these are made after real
// ones: each prop has as many triangles as one of 1382 files of free packs, every thirteenth of those under 5000, and
// of 24 with more, and each character as many as one of four. A pack's is put together from a few hard-edged boxes,
// posts, cones and balls. A dense one is round and bumpy. README.md has what cog's levels keep of both, and of the
// files.

#include "bench.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const float pi = 3.14159265f;

model props[PROP_MODEL_COUNT];
model characters[CHARACTER_MODEL_COUNT];
cog_material material;
cog_skeleton skeleton;
cog_skin skin;
cog_motion poses[POSE_COUNT];

static const uint16_t triangle_counts[PROP_MODEL_COUNT] = {
    12, 20, 24, 32, 36, 38, 40, 44, 44, 48, 52, 52, 56, 62, 64, 68, 72, 72, 74, 78, 80, 84, 88, 96, 98, 102, 106, 116,
    118, 122, 124, 128, 136, 140, 144, 146, 152, 156, 160, 166, 172, 176, 178, 184, 192, 196, 200, 208, 223, 232, 240,
    254, 256, 262, 268, 275, 280, 286, 292, 308, 320, 328, 336, 348, 364, 380, 392, 412, 420, 430, 448, 464, 486, 508,
    528, 568, 594, 624, 668, 722, 780, 830, 877, 960, 1028, 1080, 1136, 1301, 1476, 1572, 1772, 2006, 2088, 2278, 2488,
    2726, 2906, 3376, 4016, 4570,
    // The dense.
    5022, 5776, 6112, 6194, 6208, 6500, 7052, 7346, 7366, 7520, 8032, 8140, 8612, 8728, 9172, 10252, 10488, 10688,
    10880, 11287, 12864, 13744, 15060, 15232};

static const uint16_t character_triangle_counts[CHARACTER_MODEL_COUNT] = {836, 5288, 8900, 14318};

// ---- a shape

static uint32_t add_vertex(shape *to, vertex added) {
    if (to->vertex_count == to->vertex_capacity) {
        to->vertex_capacity = to->vertex_capacity ? to->vertex_capacity * 2 : 256;
        to->vertices = realloc(to->vertices, to->vertex_capacity * sizeof *to->vertices);
    }
    to->vertices[to->vertex_count] = added;
    return to->vertex_count++;
}

static void add_triangle(shape *to, uint32_t a, uint32_t b, uint32_t c) {
    if (to->index_count + 3 > to->index_capacity) {
        to->index_capacity = to->index_capacity ? to->index_capacity * 2 : 1024;
        to->indices = realloc(to->indices, to->index_capacity * sizeof *to->indices);
    }
    memcpy(&to->indices[to->index_count], (uint32_t[]){a, b, c}, 3 * sizeof a);
    to->index_count += 3;
}

void free_shape(shape *freed) {
    free(freed->vertices);
    free(freed->indices);
    *freed = (shape){0};
}

static float get_random(cog_rng *rng, float least, float most) {
    return least + (most - least) * core_api->rng_float(rng);
}

typedef enum profile { PROFILE_POST, PROFILE_CONE, PROFILE_BALL } profile;

// Something turned about an axis: sides around and rings along, closed at both ends, so 2 x sides x (rings - 1)
// triangles, sized to half, turned and put at place.
typedef struct turned {
    profile profile;
    uint32_t sides, rings;
    cog_vec3 half;
    cog_transform place;
    float bump;     // how far bumps of every size push its surface out and in, as a part of its size
    bool is_smooth; // or each face is flat, with vertices of its own
} turned;

static cog_vec2 get_profile_point(const turned *made, uint32_t ring) {
    const float along = (float)ring / (float)made->rings;
    if (made->profile == PROFILE_BALL) return (cog_vec2){sinf(along * pi), -cosf(along * pi)};
    if (ring == 0 || ring == made->rings) return (cog_vec2){0, ring ? 1 : -1};
    const float up = made->rings > 2 ? (float)(ring - 1) / (float)(made->rings - 2) : 0;
    return (cog_vec2){made->profile == PROFILE_CONE ? 1 - .75f * up : 1, up * 2 - 1};
}

// Smooth noise, -1 to 1 or so, of bumps from as large as the thing to a thirtieth of it.
static float get_bump(cog_vec3 at, float seed) {
    float sum = 0, height = .5f, often = 2.3f;
    for (int i = 0; i < 4; i++, height *= .6f, often *= 2.1f)
        sum += height * (sinf(at.x * often + seed * (float)(i + 1)) * sinf(at.y * often * 1.1f + seed * 1.7f) +
                         sinf(at.z * often * .9f - seed) * sinf(at.x * often * 1.3f + at.y * often));
    return sum;
}

static vertex get_turned_vertex(const turned *made, uint32_t side, uint32_t ring, float seed) {
    const float around = (float)(side % made->sides) / (float)made->sides * 2 * pi + pi / 4;
    const cog_vec2 along = get_profile_point(made, ring);
    cog_vec3 at = {along.x * cosf(around), along.y, along.x * sinf(around)};
    if (made->bump) at = cog_vec3_scale(at, 1 + made->bump * get_bump(at, seed));
    const cog_vec3 sized = {at.x * made->half.x, at.y * made->half.y, at.z * made->half.z};
    const cog_mat4 place = cog_mat4_trs(made->place.position, made->place.rotation, made->place.scale);
    return (vertex){.position = cog_mat4_transform_point(place, sized),
                    .uv = {(float)side / (float)made->sides, (float)ring / (float)made->rings}};
}

static cog_vec3 get_face_normal(const vertex *a, const vertex *b, const vertex *c) {
    return cog_vec3_cross(cog_vec3_sub(b->position, a->position), cog_vec3_sub(c->position, a->position));
}

// A face with the vertices of its own: corners are two of a ring and the two above them, and one triangle is enough at
// the bottom, where the first two are one place, and at the top, where the last two are.
static void add_flat_face(shape *to, const vertex corners[4], bool is_bottom, bool is_top) {
    const cog_vec3 normal = cog_vec3_normalize(is_bottom ? get_face_normal(&corners[0], &corners[2], &corners[3])
                                                         : get_face_normal(&corners[0], &corners[2], &corners[1]));
    uint32_t places[4];
    for (int i = 0; i < 4; i++) {
        if ((is_bottom && i == 1) || (is_top && i == 3)) continue;
        vertex own = corners[i];
        own.normal = normal;
        places[i] = add_vertex(to, own);
    }
    if (!is_bottom) add_triangle(to, places[0], places[2], places[1]);
    if (!is_top) add_triangle(to, is_bottom ? places[0] : places[1], places[2], places[3]);
}

static void add_turned(shape *to, const turned *made, cog_rng *rng) {
    const float seed = get_random(rng, 0, 100);
    const uint32_t columns = made->sides + 1, first = to->vertex_count, first_index = to->index_count;
    if (!made->is_smooth) {
        for (uint32_t ring = 0; ring < made->rings; ring++)
            for (uint32_t side = 0; side < made->sides; side++) {
                const vertex corners[4] = {get_turned_vertex(made, side, ring, seed),
                                           get_turned_vertex(made, side + 1, ring, seed),
                                           get_turned_vertex(made, side, ring + 1, seed),
                                           get_turned_vertex(made, side + 1, ring + 1, seed)};
                add_flat_face(to, corners, ring == 0, ring + 1 == made->rings);
            }
        return;
    }
    for (uint32_t ring = 0; ring <= made->rings; ring++)
        for (uint32_t side = 0; side < columns; side++) add_vertex(to, get_turned_vertex(made, side, ring, seed));
    for (uint32_t ring = 0; ring < made->rings; ring++)
        for (uint32_t side = 0; side < made->sides; side++) {
            const uint32_t corner = first + ring * columns + side, above = corner + columns;
            if (ring) add_triangle(to, corner, above, corner + 1);
            if (ring + 1 < made->rings) add_triangle(to, corner + 1, above, above + 1);
        }
    // Each vertex's normal is the sum of its faces', and the two at a seam have one.
    vertex *own = &to->vertices[first];
    for (uint32_t i = first_index; i < to->index_count; i += 3) {
        vertex *corners[3];
        for (int k = 0; k < 3; k++) corners[k] = &to->vertices[to->indices[i + (uint32_t)k]];
        const cog_vec3 normal = get_face_normal(corners[0], corners[1], corners[2]);
        for (int k = 0; k < 3; k++) corners[k]->normal = cog_vec3_add(corners[k]->normal, normal);
    }
    for (uint32_t ring = 0; ring <= made->rings; ring++) {
        vertex *start = &own[ring * columns], *end = start + made->sides;
        start->normal = end->normal = cog_vec3_add(start->normal, end->normal);
        cog_vec3 whole = {0};
        for (uint32_t side = 0; side < columns; side++) whole = cog_vec3_add(whole, start[side].normal);
        for (uint32_t side = 0; side < columns; side++) {
            const bool is_end = ring == 0 || ring == made->rings;
            start[side].normal = cog_vec3_normalize(is_end ? whole : start[side].normal);
        }
    }
}

// A bumpy ball of some triangles, turned and sized to place and half.
static turned make_ball(float triangles, cog_vec3 half, cog_transform place, float bump) {
    const uint32_t sides = (uint32_t)lroundf(sqrtf(triangles * .7f));
    return (turned){.profile = PROFILE_BALL, .sides = sides,
                    .rings = (uint32_t)lroundf(triangles / (float)(2 * sides)) + 1, .half = half, .place = place,
                    .bump = bump, .is_smooth = true};
}

// ---- props

// A part of a pack's prop, by what it takes at most.
static turned choose_part(uint32_t most_triangles, cog_rng *rng) {
    static const struct {
        profile profile;
        uint32_t sides, rings;
        bool is_smooth;
    } kinds[] = {{PROFILE_POST, 3, 3, false},  {PROFILE_POST, 4, 3, false},  {PROFILE_CONE, 4, 3, false},
                 {PROFILE_CONE, 6, 3, false},  {PROFILE_POST, 8, 3, false},  {PROFILE_BALL, 6, 4, false},
                 {PROFILE_POST, 12, 3, false}, {PROFILE_BALL, 8, 5, true},   {PROFILE_CONE, 16, 3, true},
                 {PROFILE_BALL, 10, 8, true},  {PROFILE_BALL, 16, 9, true}};
    uint32_t count = 1;
    while (count < sizeof kinds / sizeof *kinds && 2 * kinds[count].sides * (kinds[count].rings - 1) <= most_triangles)
        count++;
    const uint32_t kind = (uint32_t)(get_random(rng, 0, 1) * (float)count);
    return (turned){.profile = kinds[kind].profile, .sides = kinds[kind].sides, .rings = kinds[kind].rings,
                    .is_smooth = kinds[kind].is_smooth};
}

static shape create_pack_shape(uint32_t triangle_count, cog_rng *rng) {
    shape made = {0};
    while (made.index_count / 3 + 6 < triangle_count) {
        turned part = choose_part(triangle_count - made.index_count / 3, rng);
        // The first is the body, and the rest stand about it, smaller the more there are.
        const float size = made.index_count ? get_random(rng, .08f, .4f) : .6f;
        part.half = (cog_vec3){size * get_random(rng, .4f, 1), size * get_random(rng, .4f, 1.6f),
                               size * get_random(rng, .4f, 1)};
        part.place = (cog_transform){{0}, cog_quat_from_euler(0, get_random(rng, 0, 6), 0), {1, 1, 1}};
        if (made.index_count)
            part.place.position = (cog_vec3){get_random(rng, -.7f, .7f), get_random(rng, -.8f, 1),
                                             get_random(rng, -.7f, .7f)};
        add_turned(&made, &part, rng);
    }
    return made;
}

shape create_dense_shape(uint32_t triangle_count, uint64_t seed) {
    cog_rng rng = core_api->rng_seed(seed);
    shape made = {0};
    const uint32_t part_count = (uint32_t)get_random(&rng, 8, 32);
    for (uint32_t i = 0; i < part_count; i++) {
        const float triangles = (float)triangle_count / (float)part_count, size = i ? .4f : 1;
        const cog_vec3 half = {size * get_random(&rng, .5f, 1), size * get_random(&rng, .6f, 1.4f),
                               size * get_random(&rng, .5f, 1)};
        cog_transform place = {{0}, {0, 0, 0, 1}, {1, 1, 1}};
        if (i)
            place.position = (cog_vec3){get_random(&rng, -.6f, .6f), get_random(&rng, -.8f, .8f),
                                        get_random(&rng, -.6f, .6f)};
        const turned part = make_ball(triangles, half, place, .3f);
        add_turned(&made, &part, &rng);
    }
    return made;
}

static const cog_mesh_layout prop_layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3,
                                             COG_GFX_VERTEX_FLOAT32X2}};
static const cog_mesh_layout character_layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3,
                                                  COG_GFX_VERTEX_FLOAT32X2, [5] = COG_GFX_VERTEX_UINT8X4,
                                                  [6] = COG_GFX_VERTEX_UNORM8X4}};

// A shape's vertices as its layout has them, the caller's to free: a prop's without joints.
static cog_bytes pack_vertices(const shape *packed, bool has_joints) {
    const size_t size = has_joints ? sizeof(vertex) : offsetof(vertex, joints);
    unsigned char *bytes = malloc(packed->vertex_count * size);
    for (uint32_t i = 0; i < packed->vertex_count; i++) memcpy(bytes + i * size, &packed->vertices[i], size);
    return (cog_bytes){bytes, packed->vertex_count * size};
}

static model create_model(const shape *made, bool has_joints) {
    const cog_mesh_layout layout = has_joints ? character_layout : prop_layout;
    const cog_bytes vertices = pack_vertices(made, has_joints),
                    indices = {made->indices, made->index_count * sizeof *made->indices};
    model created = {.whole = scene_api->mesh_create(core_api->new_resource_id(), layout, vertices, indices),
                     .lods = cog_mesh_lods_make(core_api->new_resource_id(), layout, vertices, indices)};
    cog_mesh_lod alike[COG_MESH_MAX_LODS] = {{created.whole, 0}};
    const uint32_t count = scene_api->mesh_lods_get_count(created.lods);
    for (uint32_t i = 1; i < count; i++) alike[i] = (cog_mesh_lod){created.whole, 400.f / (float)(1u << i)};
    created.alike = scene_api->mesh_lods_create(core_api->new_resource_id(), alike, count);
    // Its bounds, which scene tells only once the mesh is ready.
    cog_vec3 least = made->vertices[0].position, most = least;
    for (uint32_t i = 1; i < made->vertex_count; i++) {
        const cog_vec3 at = made->vertices[i].position;
        least = (cog_vec3){fminf(least.x, at.x), fminf(least.y, at.y), fminf(least.z, at.z)};
        most = (cog_vec3){fmaxf(most.x, at.x), fmaxf(most.y, at.y), fmaxf(most.z, at.z)};
    }
    created.diagonal = cog_vec3_length(cog_vec3_sub(most, least));
    created.bottom = least.y;
    free((void *)vertices.ptr);
    return created;
}

static shape create_prop_shape(uint32_t number) {
    if (number >= PACK_MODEL_COUNT) return create_dense_shape(triangle_counts[number], number);
    cog_rng rng = core_api->rng_seed(number);
    return create_pack_shape(triangle_counts[number], &rng);
}

void create_props(void) {
    if (props[0].whole.id) return;
    for (uint32_t i = 0; i < PROP_MODEL_COUNT; i++) {
        shape made = create_prop_shape(i);
        props[i] = create_model(&made, false);
        free_shape(&made);
    }
}

void create_separate_levels(void) {
    create_props(); // which fills in the rest of each
    for (uint32_t i = 0; i < PROP_MODEL_COUNT; i++) {
        shape made = create_prop_shape(i);
        const cog_bytes vertices = pack_vertices(&made, false);
        props[i].separate = create_separate_lods(
            prop_layout, offsetof(vertex, joints), vertices,
            (cog_bytes){made.indices, made.index_count * sizeof *made.indices});
        free((void *)vertices.ptr);
        free_shape(&made);
    }
}

cog_material create_shaded_material(cog_gfx_texture texture, float alpha_cutoff) {
    static cog_gfx_shader shader;
    if (!shader.id) shader = create_shader();
    const cog_gfx_texture white = gfx_api->texture_get("cog:textures/white");
    const float color[] = {.62f, .58f, .5f, 1}, roughness = .8f;
    const cog_material_var vars[] = {{"base_color", color, 4}, {"roughness", &roughness, 1}};
    const cog_material_texture textures[] = {{"base_color_texture", texture.id ? texture : white}};
    return scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader, .cull = COG_GFX_CULL_BACK, .alpha_cutoff = alpha_cutoff, .vars = vars,
                             .var_count = 2, .textures = textures, .texture_count = 1});
}

void create_material(void) {
    enum { SIDE = 64 };
    static uint8_t pixels[SIDE * SIDE][4];
    for (uint32_t i = 0; i < SIDE * SIDE; i++) {
        const uint8_t gray = (uint8_t)(190 + (i * 2654435761u >> 26));
        memcpy(pixels[i], (uint8_t[]){gray, gray, gray, 255}, sizeof pixels[i]);
    }
    const cog_gfx_texture texture = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {SIDE, SIDE}});
    gfx_api->texture_update(texture, &(cog_gfx_texture_region){.size = {SIDE, SIDE}}, COG_BYTES(pixels));
    material = create_shaded_material(texture, 0);
}

// ---- characters

enum { JOINT_COUNT = 50 };

static char joint_names[JOINT_COUNT][16];
static cog_vec3 joint_places[JOINT_COUNT];

// A standing body of 50 joints: 6 up its trunk, and 11 down each limb, the arms' out to the sides.
static void create_joints(void) {
    static cog_joint joints[JOINT_COUNT];
    static cog_skin_joint bound[JOINT_COUNT];
    for (int i = 0; i < JOINT_COUNT; i++) {
        const bool is_trunk = i < 6;
        const int limb = (i - 6) / 11, along = is_trunk ? i : (i - 6) % 11;
        const int parent = i == 0 ? -1 : is_trunk || along ? i - 1 : limb < 2 ? 4 : 0;
        const float side = limb % 2 ? -1 : 1, far = (float)along;
        joint_places[i] = is_trunk   ? (cog_vec3){0, 1 + .15f * far, 0}
                          : limb < 2 ? (cog_vec3){side * (.15f + .06f * far), 1.45f, 0}
                                     : (cog_vec3){side * .1f, .9f - .085f * far, 0};
        snprintf(joint_names[i], sizeof joint_names[i], "joint/%d", i);
        joints[i] = (cog_joint){.name = joint_names[i], .parent = parent < 0 ? NULL : joint_names[parent],
                                .rest = {parent < 0 ? joint_places[i]
                                                    : cog_vec3_sub(joint_places[i], joint_places[parent]),
                                         {0, 0, 0, 1}, {1, 1, 1}}};
        bound[i] = (cog_skin_joint){joint_names[i], cog_mat4_translate(cog_vec3_scale(joint_places[i], -1)),
                                    {{-.3f, -.3f, -.3f}, {.3f, .3f, .3f}}};
    }
    skeleton = mesh_anim_api->skeleton_create(core_api->new_resource_id(), &(cog_skeleton_desc){joints, JOINT_COUNT});
    skin = mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, bound, JOINT_COUNT});
    for (int pose = 0; pose < POSE_COUNT; pose++) {
        static const float start = 0;
        static float bends[JOINT_COUNT][4];
        cog_motion_track tracks[JOINT_COUNT];
        for (int i = 0; i < JOINT_COUNT; i++) {
            const cog_quat bend = cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, .12f * sinf((float)(i + pose)));
            memcpy(bends[i], &bend, sizeof bends[i]);
            tracks[i] = (cog_motion_track){.joint = joint_names[i], .kind = COG_MOTION_TRACK_TURN, .key_count = 1,
                                           .times = &start, .values = bends[i]};
        }
        poses[pose] = mesh_anim_api->motion_create(core_api->new_resource_id(),
                                                   &(cog_motion_desc){skeleton, tracks, JOINT_COUNT});
    }
}

// Binds a vertex to the four joints nearest to it, the more the nearer.
static void bind_vertex(vertex *bound) {
    float nearest[4] = {1e9f, 1e9f, 1e9f, 1e9f};
    for (int joint = 0; joint < JOINT_COUNT; joint++) {
        const cog_vec3 away = cog_vec3_sub(bound->position, joint_places[joint]);
        const float distance = cog_vec3_dot(away, away);
        for (int i = 0; i < 4; i++) {
            if (distance >= nearest[i]) continue;
            for (int k = 3; k > i; k--) nearest[k] = nearest[k - 1], bound->joints[k] = bound->joints[k - 1];
            nearest[i] = distance, bound->joints[i] = (uint8_t)joint;
            break;
        }
    }
    float sum = 0, weights[4];
    for (int i = 0; i < 4; i++) sum += weights[i] = 1 / (nearest[i] + .001f);
    int left = 255;
    for (int i = 3; i > 0; i--) left -= bound->weights[i] = (uint8_t)(weights[i] / sum * 255);
    bound->weights[0] = (uint8_t)left;
}

static shape create_character_shape(uint32_t triangle_count, uint64_t seed) {
    // The trunk, the head, the arms and the legs, as parts of a body 1.8 m high, and each one's share of the triangles.
    static const struct {
        cog_vec3 half, middle;
        float turn, share;
    } parts[] = {{{.19f, .32f, .13f}, {0, 1.2f, 0}, 0, .24f},        {{.12f, .15f, .13f}, {0, 1.68f, 0}, 0, .2f},
                 {{.06f, .35f, .06f}, {.45f, 1.45f, 0}, 1.57f, .14f},
                 {{.06f, .35f, .06f}, {-.45f, 1.45f, 0}, 1.57f, .14f},
                 {{.09f, .48f, .1f}, {.1f, .48f, 0}, 0, .14f},       {{.09f, .48f, .1f}, {-.1f, .48f, 0}, 0, .14f}};
    cog_rng rng = core_api->rng_seed(seed);
    shape made = {0};
    for (size_t i = 0; i < sizeof parts / sizeof *parts; i++) {
        const float triangles = (float)triangle_count * parts[i].share;
        const turned part = make_ball(
            triangles, parts[i].half,
            (cog_transform){parts[i].middle, cog_quat_from_euler(0, 0, parts[i].turn), {1, 1, 1}}, .1f);
        add_turned(&made, &part, &rng);
    }
    for (uint32_t i = 0; i < made.vertex_count; i++) bind_vertex(&made.vertices[i]);
    return made;
}

void create_characters(void) {
    create_joints();
    for (uint32_t i = 0; i < CHARACTER_MODEL_COUNT; i++) {
        shape made = create_character_shape(character_triangle_counts[i], i);
        characters[i] = create_model(&made, true);
        free_shape(&made);
    }
}
