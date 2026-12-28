// A pose worked out (architecture.md, Skeletal animation, When a pose is made): from each joint's place in its parent's
// space to its matrix in the character's, 4 joints at a time, and from there to what bends a mesh, by the compiler's
// vectors of 4 floats, so one source serves every processor. It knows no skeleton, scene or character, and keeps
// nothing.

#include "skeletal_anim/builtin/skeletal_anim.h"

#include <string.h>

typedef skeletal_anim_vector vector;

// Lanes picked out of two vectors: 0 to 3 are a's, 4 to 7 b's.
#define PICK(a, b, ...) __builtin_shufflevector(a, b, __VA_ARGS__)

// a after b: what b gives moved on by a.
static skeletal_anim_matrix multiply(const skeletal_anim_matrix *a, const skeletal_anim_matrix *b) {
    static const vector last_row = {0, 0, 0, 1};
    skeletal_anim_matrix product;
    for (int i = 0; i < 3; i++) {
        const vector row = a->rows[i];
        product.rows[i] = PICK(row, row, 0, 0, 0, 0) * b->rows[0] + PICK(row, row, 1, 1, 1, 1) * b->rows[1] +
                          PICK(row, row, 2, 2, 2, 2) * b->rows[2] + PICK(row, row, 3, 3, 3, 3) * last_row;
    }
    return product;
}

// The matrices of a group's 4 joints, each to its parent's space.
static void make_matrices(const skeletal_anim_places *group, skeletal_anim_matrix matrices[4]) {
    const vector x = group->rotation[0], y = group->rotation[1], z = group->rotation[2], w = group->rotation[3];
    const vector xx = 2 * x * x, yy = 2 * y * y, zz = 2 * z * z;
    const vector xy = 2 * x * y, xz = 2 * x * z, yz = 2 * y * z;
    const vector xw = 2 * x * w, yw = 2 * y * w, zw = 2 * z * w;
    const vector *scale = group->scale, *position = group->position;
    // By row and column, a joint a lane.
    const vector numbers[3][4] = {
        {(1 - (yy + zz)) * scale[0], (xy - zw) * scale[1], (xz + yw) * scale[2], position[0]},
        {(xy + zw) * scale[0], (1 - (xx + zz)) * scale[1], (yz - xw) * scale[2], position[1]},
        {(xz - yw) * scale[0], (yz + xw) * scale[1], (1 - (xx + yy)) * scale[2], position[2]},
    };
    for (int i = 0; i < 3; i++) {
        const vector *row = numbers[i];
        const vector low_left = PICK(row[0], row[1], 0, 4, 1, 5), low_right = PICK(row[2], row[3], 0, 4, 1, 5);
        const vector high_left = PICK(row[0], row[1], 2, 6, 3, 7), high_right = PICK(row[2], row[3], 2, 6, 3, 7);
        matrices[0].rows[i] = PICK(low_left, low_right, 0, 1, 4, 5);
        matrices[1].rows[i] = PICK(low_left, low_right, 2, 3, 6, 7);
        matrices[2].rows[i] = PICK(high_left, high_right, 0, 1, 4, 5);
        matrices[3].rows[i] = PICK(high_left, high_right, 2, 3, 6, 7);
    }
}

void skeletal_anim_work_out_matrices(const uint32_t *parents, uint32_t joint_count, const skeletal_anim_places *places,
                                     skeletal_anim_matrix *matrices) {
    for (uint32_t first = 0; first < joint_count; first += 4) {
        skeletal_anim_matrix in_parents[4];
        make_matrices(&places[first / 4], in_parents);
        for (uint32_t lane = 0; lane < 4 && first + lane < joint_count; lane++) {
            const uint32_t joint = first + lane, parent = parents[joint];
            matrices[joint] = parent == skeletal_anim_no_joint ? in_parents[lane]
                                                               : multiply(&matrices[parent], &in_parents[lane]);
        }
    }
}

void skeletal_anim_fit_matrices(const skeletal_anim_matrix *matrices, const uint32_t *joints, const uint32_t *parents,
                                const skeletal_anim_places *rest, uint32_t count, skeletal_anim_matrix *fitted) {
    for (uint32_t i = 0; i < count; i++) {
        if (joints[i] != skeletal_anim_no_joint) {
            fitted[i] = matrices[joints[i]];
            continue;
        }
        skeletal_anim_matrix in_parents[4];
        make_matrices(&rest[i / 4], in_parents);
        const skeletal_anim_matrix *in_parent = &in_parents[i % 4];
        fitted[i] = parents[i] == skeletal_anim_no_joint ? *in_parent : multiply(&fitted[parents[i]], in_parent);
    }
}

void skeletal_anim_work_out_skin(const skeletal_anim_matrix *matrices, const uint32_t *joints,
                                 const skeletal_anim_matrix *inverse_binds, uint32_t count,
                                 cog_joint_matrix *joint_matrices) {
    static_assert(sizeof(skeletal_anim_matrix) == sizeof *joint_matrices, "both are the 3 rows of a matrix");
    for (uint32_t i = 0; i < count; i++) {
        const skeletal_anim_matrix product = multiply(&matrices[joints[i]], &inverse_binds[i]);
        memcpy(&joint_matrices[i], &product, sizeof product);
    }
}
