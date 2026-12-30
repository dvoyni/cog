// The faces and the bodies of the benchmark, made in code (bench.h).
//
// What a dispatch takes hangs on how many vertices a target moves and on how those lie among the mesh's, since it skips
// 32 at a time where a target moves none of them. The targets of a face are made after four real heads of 2694 to 11779
// vertices, whose targets each move 4 to 18% of the vertices and touch 10 to 37% of the blocks of 32 (README.md). Here
// each moves a round region, 17% of the vertices on average, and the vertices go row by row, so that is some 40 runs in
// 34% of the blocks.

#include "bench.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum { FACE_SIDE = 84, BODY_SIDE = 55, MOST_VERTICES = FACE_SIDE * FACE_SIDE, JOINT_COUNT = 50, RUN_LENGTH = 9 };

static const float pi = 3.14159265f;

model face, body;
cog_skeleton skeleton;
cog_skin skin;
cog_motion pose;
cog_material material;

static char target_names[FACE_TARGET_COUNT][16], joint_names[JOINT_COUNT][16];

// ---- a mesh

typedef struct vertex {
    cog_vec3 position, normal;
    cog_vec2 uv;
    cog_vec4 tangent;
    uint8_t joints[4];
    float weights[4];
} vertex;

static vertex vertices[MOST_VERTICES];
static uint32_t indices[(FACE_SIDE - 1) * (FACE_SIDE - 1) * 6];

// A ball of side rows of side vertices, drawn out to radii.
static void lay_out_ball(uint32_t side, cog_vec3 radii) {
    uint32_t next = 0;
    for (uint32_t row = 0; row < side; row++)
        for (uint32_t column = 0; column < side; column++) {
            const float along = (float)column / (float)(side - 1), down = (float)row / (float)(side - 1);
            const float turn = along * 2 * pi, tilt = down * pi;
            const cog_vec3 out = {sinf(tilt) * sinf(turn), cosf(tilt), -sinf(tilt) * cosf(turn)};
            const cog_vec3 normal = {out.x / radii.x, out.y / radii.y, out.z / radii.z};
            // The four joints nearest to the vertex's height.
            const float joint = (1 - down) * (JOINT_COUNT - 4);
            const uint8_t first = (uint8_t)joint;
            const float past = joint - (float)first;
            vertices[row * side + column] = (vertex){
                {out.x * radii.x, out.y * radii.y, out.z * radii.z}, cog_vec3_normalize(normal), {along, down},
                {cosf(turn), 0, sinf(turn), 1},
                {first, (uint8_t)(first + 1), (uint8_t)(first + 2), (uint8_t)(first + 3)},
                {(1 - past) / 3, 1 / 3.f, 1 / 3.f, past / 3}};
            if (row + 1 == side || column + 1 == side) continue;
            const uint32_t corner = row * side + column;
            const uint32_t square[] = {corner, corner + 1, corner + side, corner + 1, corner + side + 1, corner + side};
            memcpy(&indices[next], square, sizeof square);
            next += 6;
        }
}

// The mesh of what is laid out, with targets.
static cog_mesh create_mesh(uint32_t side, bool has_joints, const cog_morph_target *targets, uint32_t target_count) {
    cog_mesh_layout layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X2,
                               COG_GFX_VERTEX_FLOAT32X4, [5] = COG_GFX_VERTEX_UINT8X4,
                               [6] = COG_GFX_VERTEX_FLOAT32X4}};
    cog_bytes bytes = {vertices, side * side * sizeof *vertices};
    static float unbent[MOST_VERTICES][12]; // without joints
    if (!has_joints) {
        layout.formats[5] = layout.formats[6] = COG_GFX_VERTEX_NONE;
        for (uint32_t i = 0; i < side * side; i++) memcpy(unbent[i], &vertices[i], sizeof *unbent);
        bytes = (cog_bytes){unbent, side * side * sizeof *unbent};
    }
    return mesh_anim_api->morph_mesh_create(core_api->new_resource_id(), layout, bytes,
                                            (cog_bytes){indices, (side - 1) * (side - 1) * 6 * sizeof *indices},
                                            targets, target_count);
}

// ---- targets

static cog_vec3 moves[FACE_TARGET_COUNT][MOST_VERTICES], turns[FACE_TARGET_COUNT][MOST_VERTICES];

// Has target move vertex by a share of push, and its normal beside it.
static void move_vertex(uint32_t target, uint32_t vertex, cog_vec3 push, float share) {
    moves[target][vertex] = cog_vec3_scale(push, share);
    turns[target][vertex] = cog_vec3_scale((cog_vec3){push.y, push.z, push.x}, share * 3);
}

static cog_vec3 make_push(cog_rng *rng, float length) {
    const cog_vec3 push = {core_api->rng_float(rng) - .5f, core_api->rng_float(rng) - .5f,
                           core_api->rng_float(rng) - .5f};
    return cog_vec3_scale(cog_vec3_normalize(push), length);
}

// The mesh of what is laid out with target_count targets, as moves and turns have them, which are cleared after.
static cog_mesh create_targeted(uint32_t side, bool has_joints, uint32_t target_count) {
    cog_morph_target targets[FACE_TARGET_COUNT];
    for (uint32_t i = 0; i < target_count; i++)
        targets[i] = (cog_morph_target){.name = target_names[i],
                                        .positions = {moves[i], side * side * sizeof **moves},
                                        .normals = {turns[i], side * side * sizeof **turns}};
    const cog_mesh mesh = create_mesh(side, has_joints, targets, target_count);
    memset(moves, 0, sizeof moves);
    memset(turns, 0, sizeof turns);
    return mesh;
}

// Has each of the face's targets move a round region of its front, most in its middle.
static void move_regions(void) {
    cog_rng rng = core_api->rng_seed(2419);
    for (uint32_t target = 0; target < FACE_TARGET_COUNT; target++) {
        const float part = .05f + .25f * (float)(target * 23 % FACE_TARGET_COUNT) / (FACE_TARGET_COUNT - 1);
        const float radius = FACE_SIDE * sqrtf(part / pi), kept = FACE_SIDE - 2 * radius;
        const float column = radius + core_api->rng_float(&rng) * kept, row = radius + core_api->rng_float(&rng) * kept;
        const cog_vec3 push = make_push(&rng, .06f);
        for (uint32_t i = 0; i < FACE_SIDE * FACE_SIDE; i++) {
            const float away = hypotf((float)(i % FACE_SIDE) - column, (float)(i / FACE_SIDE) - row) / radius;
            if (away < 1) move_vertex(target, i, push, 1 - .9f * away);
        }
    }
}

// Has each of the face's targets move a sixth of its vertices, in runs of 9 from all over it.
static void move_scattered(void) {
    cog_rng rng = core_api->rng_seed(2419);
    for (uint32_t target = 0; target < FACE_TARGET_COUNT; target++) {
        const cog_vec3 push = make_push(&rng, .02f);
        for (uint32_t i = 0; i < FACE_SIDE * FACE_SIDE; i += RUN_LENGTH) {
            if (core_api->rng_float(&rng) >= 1 / 6.f) continue;
            for (uint32_t k = i; k < i + RUN_LENGTH && k < FACE_SIDE * FACE_SIDE; k++) move_vertex(target, k, push, 1);
        }
    }
}

// Has each of the body's targets move all of it, as an outfit's do: a build, fat or thin, along the normals.
static void move_builds(void) {
    for (uint32_t target = 0; target < BODY_TARGET_COUNT; target++)
        for (uint32_t i = 0; i < BODY_SIDE * BODY_SIDE; i++) {
            const float swell = 1 + sinf(vertices[i].position.y * (float)(target + 1) * 3);
            move_vertex(target, i, vertices[i].normal, .02f + .015f * swell);
        }
}

cog_morph_weights make_weights(uint32_t number, uint32_t target_count, uint32_t on_count) {
    cog_morph_weights made = {0};
    for (uint32_t i = 0; i < on_count; i++)
        made.weights[i] = (cog_morph_weight){target_names[(number * 7 + i) % target_count],
                                             .2f + .1f * (float)((number + i) % 7)};
    return made;
}

// ---- joints

// A spine of 50 joints from the body's feet to its head.
static void create_joints(void) {
    static cog_joint joints[JOINT_COUNT];
    static cog_skin_joint skin_joints[JOINT_COUNT];
    static cog_motion_track tracks[JOINT_COUNT];
    static const float start = 0;
    static float bends[JOINT_COUNT][4];
    const float step = 1.8f / JOINT_COUNT;
    for (int i = 0; i < JOINT_COUNT; i++) {
        snprintf(joint_names[i], sizeof joint_names[i], "joint/%d", i);
        const float height = i ? step : -.9f;
        joints[i] = (cog_joint){.name = joint_names[i], .parent = i ? joint_names[i - 1] : NULL,
                                .rest = {{0, height, 0}, {0, 0, 0, 1}, {1, 1, 1}}};
        skin_joints[i] = (cog_skin_joint){joint_names[i], cog_mat4_translate((cog_vec3){0, .9f - (float)i * step, 0}),
                                          {{-.4f, -.2f, -.4f}, {.4f, .2f, .4f}}};
        const cog_quat bend = cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, .03f * sinf((float)i * .25f));
        memcpy(bends[i], (float[]){bend.x, bend.y, bend.z, bend.w}, sizeof bends[i]);
        tracks[i] = (cog_motion_track){.joint = joint_names[i], .kind = COG_MOTION_TRACK_TURN, .key_count = 1,
                                       .times = &start, .values = bends[i]};
    }
    skeleton = mesh_anim_api->skeleton_create(core_api->new_resource_id(), &(cog_skeleton_desc){joints, JOINT_COUNT});
    skin = mesh_anim_api->skin_create(core_api->new_resource_id(),
                                      &(cog_skin_desc){skeleton, skin_joints, JOINT_COUNT});
    pose = mesh_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, tracks, JOINT_COUNT});
}

void create_models(void) {
    for (int i = 0; i < FACE_TARGET_COUNT; i++) snprintf(target_names[i], sizeof target_names[i], "shape/%d", i);
    lay_out_ball(FACE_SIDE, (cog_vec3){.75f, 1, .85f});
    face.plain = create_mesh(FACE_SIDE, false, NULL, 0);
    move_regions();
    face.targeted = create_targeted(FACE_SIDE, false, FACE_TARGET_COUNT);
    move_scattered();
    face.scattered = create_targeted(FACE_SIDE, false, FACE_TARGET_COUNT);
    lay_out_ball(BODY_SIDE, (cog_vec3){.25f, .9f, .2f});
    body.plain = create_mesh(BODY_SIDE, true, NULL, 0);
    move_builds();
    body.targeted = create_targeted(BODY_SIDE, true, BODY_TARGET_COUNT);
    create_joints();
    material = scene_api->material_create(core_api->new_resource_id(),
                                          &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/lit")});
}
