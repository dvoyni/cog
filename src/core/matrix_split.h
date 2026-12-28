// A matrix split into a position, a rotation and a scale (architecture.md, Models, The tree, and Skeletal animation,
// Joints asked for, hung on and turned): what the loader of models does with a node's and skeletal animation with a
// joint's. It is outside every implementation, over cog's math alone, since cogtool reads a model by the same code.

#ifndef COG_MATRIX_SPLIT_H
#define COG_MATRIX_SPLIT_H

#include "cog/math.h"

typedef struct cog_matrix_parts {
    cog_vec3 position;
    cog_quat rotation;
    cog_vec3 scale;
    bool is_skewed; // no position, rotation and scale make the matrix, and these are the nearest
} cog_matrix_parts;

static inline double cog_matrix_get_dot(const double a[3], const double b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// Splits a matrix, its columns one after another. A skewed one, whose axes are not at right angles, gets the rotation
// nearest to its axes' directions and the scale that fits it best.
//
// That rotation is the quaternion which a symmetric matrix made of the directions stretches the most (Horn, 1987), and
// a matrix multiplied by itself over and over keeps that alone. So an axis scaled to 0 leaves the others theirs. Of
// directions at right angles the matrix is nothing but that already, and is not multiplied.
static inline cog_matrix_parts cog_matrix_split(const float matrix[16]) {
    constexpr int squarings = 20;
    constexpr double right_angle = 1e-3; // the cosine that still counts as one, about a 20th of a degree off
    constexpr double rounding = 1e-6;    // and what a float's rounding leaves of one
    double axes[3][3], lengths[3];
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) axes[i][j] = matrix[i * 4 + j];
        lengths[i] = sqrt(cog_matrix_get_dot(axes[i], axes[i]));
        for (int j = 0; j < 3 && lengths[i] > 0; j++) axes[i][j] /= lengths[i];
    }
    const double *x = axes[0], *y = axes[1], *z = axes[2];
    const double across[3] = {y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0]};
    if (cog_matrix_get_dot(x, across) < 0) { // mirrored, which no rotation is: along x, as good as along any
        lengths[0] = -lengths[0];
        for (int j = 0; j < 3; j++) axes[0][j] = -axes[0][j];
    }
    const double skew = fmax(fabs(cog_matrix_get_dot(x, y)),
                             fmax(fabs(cog_matrix_get_dot(y, z)), fabs(cog_matrix_get_dot(z, x))));

    // By x, y, z and w, with 1 added along the diagonal, so that none is turned round and stretched more.
    double stretch[4][4] = {
        {1 + x[0] - y[1] - z[2], x[1] + y[0], x[2] + z[0], y[2] - z[1]},
        {x[1] + y[0], 1 - x[0] + y[1] - z[2], y[2] + z[1], z[0] - x[2]},
        {x[2] + z[0], y[2] + z[1], 1 - x[0] - y[1] + z[2], x[1] - y[0]},
        {y[2] - z[1], z[0] - x[2], x[1] - y[0], 1 + x[0] + y[1] + z[2]},
    };
    const bool is_rotation = skew < rounding && lengths[0] != 0 && lengths[1] != 0 && lengths[2] != 0;
    for (int n = 0; n < squarings && !is_rotation; n++) {
        double squared[4][4] = {}, trace = 0;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                for (int k = 0; k < 4; k++) squared[i][j] += stretch[i][k] * stretch[k][j];
        for (int i = 0; i < 4; i++) trace += squared[i][i];
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++) stretch[i][j] = squared[i][j] / trace;
    }
    int longest = 3;
    for (int i = 0; i < 3; i++)
        if (stretch[i][i] > stretch[longest][longest]) longest = i;
    const double *q = stretch[longest];
    const double length = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    cog_matrix_parts parts = {
        .position = {matrix[12], matrix[13], matrix[14]},
        .rotation = {(float)(q[0] / length), (float)(q[1] / length), (float)(q[2] / length), (float)(q[3] / length)},
        .is_skewed = skew > right_angle,
    };

    const cog_mat4 rotated = cog_mat4_from_quat(parts.rotation);
    float scale[3];
    for (int i = 0; i < 3; i++) {
        const double turned[3] = {rotated.m[i * 4], rotated.m[i * 4 + 1], rotated.m[i * 4 + 2]};
        scale[i] = (float)(lengths[i] * cog_matrix_get_dot(axes[i], turned));
    }
    parts.scale = (cog_vec3){scale[0], scale[1], scale[2]};
    return parts;
}

#endif // COG_MATRIX_SPLIT_H
