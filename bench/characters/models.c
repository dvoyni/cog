// The skeletons, the skin, the motions and the meshes of the benchmark, made in code (bench.h).

#include "bench.h"

#include <math.h>
#include <stdio.h>

enum { JOINT_COUNT = 50, KEYS_A_SECOND = 30, KEY_COUNT = 43 };

cog_skeleton hero_skeleton, hinge_skeleton;
cog_skin hero_skin;
cog_motion hero_motions[HERO_MOTION_COUNT], hinge_motion;
cog_mesh mesh;
cog_material material;

// ---- the hero

static char names[JOINT_COUNT][16];
static cog_joint joints[JOINT_COUNT];
static cog_mat4 places[JOINT_COUNT]; // at rest, in the hero's space
static int joint_count;

// Adds a joint at an offset from parent's, -1 for none, and gives its number.
static int add_joint(const char *name, const char *side, int parent, float x, float y, float z) {
    const int number = joint_count++;
    snprintf(names[number], sizeof names[number], "%s%s", name, side);
    joints[number] = (cog_joint){.name = names[number], .parent = parent < 0 ? NULL : names[parent],
                                 .rest = {{x, y, z}, {0, 0, 0, 1}, {1, 1, 1}}};
    const cog_mat4 place = cog_mat4_translate(joints[number].rest.position);
    places[number] = parent < 0 ? place : cog_mat4_mul(places[parent], place);
    return number;
}

static void add_arm(const char *side, int chest, float out) {
    int hand = add_joint("shoulder", side, chest, out * 0.05f, 0.15f, 0);
    hand = add_joint("upper_arm", side, hand, out * 0.12f, 0, 0);
    hand = add_joint("lower_arm", side, hand, out * 0.28f, 0, 0);
    hand = add_joint("hand", side, hand, out * 0.25f, 0, 0);
    for (int finger = 0; finger < 5; finger++) {
        int above = hand;
        for (int bone = 0; bone < 3; bone++) {
            char name[8];
            snprintf(name, sizeof name, "f%d%d", finger, bone);
            const float along = bone ? 0.03f : 0.08f, across = bone ? 0 : 0.02f * (float)(finger - 2);
            above = add_joint(name, side, above, out * along, 0, across);
        }
    }
}

static void add_leg(const char *side, int hips, float out) {
    int foot = add_joint("thigh", side, hips, out * 0.1f, -0.05f, 0);
    foot = add_joint("shin", side, foot, 0, -0.42f, 0);
    foot = add_joint("foot", side, foot, 0, -0.42f, 0);
    add_joint("toes", side, foot, 0, -0.08f, 0.12f);
}

static void create_hero(void) {
    const int hips = add_joint("hips", "", -1, 0, 1, 0);
    const int chest = add_joint("chest", "", add_joint("spine", "", hips, 0, 0.12f, 0), 0, 0.18f, 0);
    add_joint("head", "", chest, 0, 0.3f, 0);
    add_arm(".l", chest, 1);
    add_arm(".r", chest, -1);
    add_leg(".l", hips, 1);
    add_leg(".r", hips, -1);
    hero_skeleton = skeletal_anim_api->skeleton_create(core_api->new_resource_id(),
                                                       &(cog_skeleton_desc){joints, (uint32_t)joint_count});
    cog_skin_joint skin_joints[JOINT_COUNT];
    for (int i = 0; i < joint_count; i++)
        skin_joints[i] = (cog_skin_joint){names[i], cog_mat4_invert(places[i]),
                                          {{-0.08f, -0.08f, -0.08f}, {0.08f, 0.08f, 0.08f}}};
    hero_skin = skeletal_anim_api->skin_create(core_api->new_resource_id(),
                                               &(cog_skin_desc){hero_skeleton, skin_joints, (uint32_t)joint_count});
}

cog_motion create_hero_motion(int seed) {
    static float times[KEY_COUNT], turns[JOINT_COUNT][KEY_COUNT][4], moves[KEY_COUNT][3];
    cog_motion_track tracks[JOINT_COUNT + 1];
    for (int key = 0; key < KEY_COUNT; key++) {
        const float cycle = 6.2831853f * (float)key / (KEY_COUNT - 1);
        times[key] = (float)key / KEYS_A_SECOND;
        moves[key][0] = 0;
        moves[key][1] = 1 + 0.03f * sinf(2 * cycle);
        moves[key][2] = 0.02f * cosf(cycle);
        for (int i = 0; i < joint_count; i++) {
            const cog_vec3 axis = {cosf((float)(i + seed)), 0.3f, sinf((float)(i * 2 + seed))};
            const cog_quat turn = cog_quat_from_axis_angle(axis, 0.4f * sinf(cycle + (float)i));
            turns[i][key][0] = turn.x, turns[i][key][1] = turn.y, turns[i][key][2] = turn.z, turns[i][key][3] = turn.w;
        }
    }
    for (int i = 0; i < joint_count; i++)
        tracks[i] = (cog_motion_track){.joint = names[i], .kind = COG_MOTION_TRACK_TURN, .key_count = KEY_COUNT,
                                       .times = times, .values = turns[i][0]};
    tracks[joint_count] = (cog_motion_track){.joint = "hips", .kind = COG_MOTION_TRACK_MOVE, .key_count = KEY_COUNT,
                                             .times = times, .values = moves[0]};
    return skeletal_anim_api->motion_create(core_api->new_resource_id(),
                                            &(cog_motion_desc){hero_skeleton, tracks, (uint32_t)joint_count + 1});
}

// ---- the things

static void create_hinge(void) {
    const cog_joint joint = {.name = "hinge", .rest = {{0, 0.5f, 0}, {0, 0, 0, 1}, {1, 1, 1}}};
    hinge_skeleton = skeletal_anim_api->skeleton_create(core_api->new_resource_id(), &(cog_skeleton_desc){&joint, 1});
    const float times[] = {0, 0.333f, 0.667f, 1};
    const float turns[] = {0, 0, 0, 1, 0, 0, 0.8660254f, 0.5f, 0, 0, 0.8660254f, -0.5f, 0, 0, 0, -1}; // a whole turn
    const cog_motion_track track = {.joint = "hinge", .kind = COG_MOTION_TRACK_TURN, .key_count = 4, .times = times,
                                    .values = turns};
    hinge_motion = skeletal_anim_api->motion_create(core_api->new_resource_id(),
                                                    &(cog_motion_desc){hinge_skeleton, &track, 1});
}

typedef struct vertex {
    float position[3];
    uint8_t joints[4];
    float weights[4];
} vertex;

static cog_mesh create_mesh(void) {
    static const vertex corners[] = {
        {{-1, -1, -1}, {0}, {1}}, {{1, -1, -1}, {0}, {1}}, {{0, 1, 0}, {0}, {1}}, {{0, -1, 1}, {0}, {1}}};
    static const uint32_t faces[] = {0, 2, 1, 1, 2, 3, 3, 2, 0, 0, 1, 3};
    return scene_api->mesh_create(core_api->new_resource_id(),
                                  (cog_mesh_layout){{[0] = COG_GFX_VERTEX_FLOAT32X3, [5] = COG_GFX_VERTEX_UINT8X4,
                                                     [6] = COG_GFX_VERTEX_FLOAT32X4}},
                                  (cog_bytes){corners, sizeof corners}, (cog_bytes){faces, sizeof faces});
}

void create_models(void) {
    create_hero();
    for (int i = 0; i < HERO_MOTION_COUNT; i++) hero_motions[i] = create_hero_motion(i);
    create_hinge();
    mesh = create_mesh();
    material = scene_api->material_create(core_api->new_resource_id(),
                                          &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
}
