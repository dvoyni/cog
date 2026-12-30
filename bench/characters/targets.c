// What has morph targets in the benchmark, made in code (bench.h). A mesh of theirs has a few vertices alone: what is
// timed goes by its targets, and reads no vertex once they are packed.

#include "bench.h"

#include <math.h>
#include <stdio.h>

enum { CROWD_TARGET_COUNT = 20, KEYS_A_SECOND = 30, KEY_COUNT = 301 };

char target_names[FACE_TARGET_COUNT][32];
cog_mesh crowd_mesh, face_mesh;
cog_motion face_motions[FACE_COUNT];

static cog_mesh create_shape(uint32_t target_count) {
    static const cog_vec3 corners[] = {{-1, -1, -1}, {1, -1, -1}, {0, 1, 0}, {0, -1, 1}},
                          moves[] = {{-0.1f, -0.1f, 0.2f}, {0.1f, 0.3f, 0}, {0, 0, 0.1f}, {}};
    static const uint32_t faces[] = {0, 2, 1, 1, 2, 3, 3, 2, 0, 0, 1, 3};
    cog_morph_target targets[FACE_TARGET_COUNT] = {};
    for (uint32_t i = 0; i < target_count; i++)
        targets[i] = (cog_morph_target){.name = target_names[i], .positions = {moves, sizeof moves}};
    return mesh_anim_api->morph_mesh_create(core_api->new_resource_id(),
                                            (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                            (cog_bytes){corners, sizeof corners}, (cog_bytes){faces, sizeof faces},
                                            targets, target_count);
}

cog_motion create_face_motion(int seed) {
    static float times[KEY_COUNT], weights[FACE_TARGET_COUNT][KEY_COUNT];
    cog_motion_track tracks[FACE_TARGET_COUNT];
    for (int key = 0; key < KEY_COUNT; key++) times[key] = (float)key / KEYS_A_SECOND;
    for (int i = 0; i < FACE_TARGET_COUNT; i++) {
        for (int key = 0; key < KEY_COUNT; key++)
            weights[i][key] = fmaxf(0, 0.2f + 0.8f * sinf((float)key * 0.05f * (float)(i % 5 + 1) + (float)(i + seed)));
        tracks[i] = (cog_motion_track){.kind = COG_MOTION_TRACK_MORPH, .target = target_names[i],
                                       .key_count = KEY_COUNT, .times = times, .values = weights[i]};
    }
    return mesh_anim_api->motion_create(core_api->new_resource_id(),
                                        &(cog_motion_desc){hero_skeleton, tracks, FACE_TARGET_COUNT});
}

void create_targets(void) {
    for (int i = 0; i < FACE_TARGET_COUNT; i++)
        snprintf(target_names[i], sizeof target_names[i], "mouthSmileLeft_%02d", i);
    crowd_mesh = create_shape(CROWD_TARGET_COUNT);
    face_mesh = create_shape(FACE_TARGET_COUNT);
    for (int i = 0; i < FACE_COUNT; i++) face_motions[i] = create_face_motion(i);
}
