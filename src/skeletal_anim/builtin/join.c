// Several poses joined into one by their weights (architecture.md, Skeletal animation, What plays): each joint in its
// parent's space, 4 joints at a time, as pose.c works. It knows no skeleton, motion or character, and keeps nothing.

#include "skeletal_anim/builtin/skeletal_anim.h"

#include <string.h>

typedef skeletal_anim_vector vector;
typedef uint32_t bits __attribute__((vector_size(16)));

// weight in each lane, below 0 where a and b are more than half a turn apart as they are written: q and -q are one
// rotation, and the nearer is the shorter way round.
static vector get_signed_weight(const vector a[4], const vector b[4], float weight) {
    const vector dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    const vector weights = {weight, weight, weight, weight};
    return (vector)((bits)weights | ((bits)dot & 0x80000000u));
}

void skeletal_anim_join_places(const skeletal_anim_places *const *given, const float *weights, uint32_t count,
                               uint32_t joint_count, skeletal_anim_places *joined) {
    for (uint32_t i = 0; i < (joint_count + 3) / 4; i++) {
        skeletal_anim_places sum;
        memset(&sum, 0, sizeof sum);
        for (uint32_t j = 0; j < count; j++) {
            const skeletal_anim_places *group = &given[j][i];
            const vector turn_weight = get_signed_weight(sum.rotation, group->rotation, weights[j]);
            for (int k = 0; k < 4; k++) sum.rotation[k] += turn_weight * group->rotation[k];
            for (int k = 0; k < 3; k++) sum.position[k] += weights[j] * group->position[k];
            for (int k = 0; k < 3; k++) sum.scale[k] += weights[j] * group->scale[k];
        }
        // Never 0: each rotation added was at most a right angle, as 4 numbers, from the sum before it.
        const vector length = __builtin_elementwise_sqrt(
            sum.rotation[0] * sum.rotation[0] + sum.rotation[1] * sum.rotation[1] +
            sum.rotation[2] * sum.rotation[2] + sum.rotation[3] * sum.rotation[3]);
        for (int k = 0; k < 4; k++) sum.rotation[k] /= length;
        joined[i] = sum;
    }
}
