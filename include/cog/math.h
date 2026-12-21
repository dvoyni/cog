// cog/math.h: cog's vectors, quaternions and matrices, which cog.h includes. It compiles alone.
// Transcribed from docs/api.md, math; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_MATH_H
#define COG_PUBLIC_MATH_H

#include <math.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef COG_THREADSAFE   // as cog/plugins/core.h defines it, for when this header is included alone
#define COG_THREADSAFE
#endif

typedef struct cog_vec2 { float x, y; }        cog_vec2;
typedef struct cog_vec3 { float x, y, z; }     cog_vec3;
typedef struct cog_vec4 { float x, y, z, w; }  cog_vec4;
typedef struct cog_quat { float x, y, z, w; }  cog_quat;
typedef struct cog_mat4 { float m[16]; }       cog_mat4;
typedef struct cog_rect { float x, y, w, h; }  cog_rect;
typedef struct cog_box  { cog_vec3 min, max; } cog_box;    // axis-aligned bounds
typedef struct cog_ray  { cog_vec3 origin, direction; } cog_ray;   // direction is normalized
typedef struct cog_insets { float left, top, right, bottom; } cog_insets;   // distances in from each edge
typedef struct cog_size { int32_t w, h; }      cog_size;   // pixel sizes: windows, textures, render targets
typedef struct cog_color { uint8_t r, g, b, a; } cog_color;   // sRGB-encoded, as colour pickers give it, with linear alpha; made linear wherever it reaches a shader or a clear

// Scalars
static inline COG_THREADSAFE float cog_clamp(float value, float min, float max);
static inline COG_THREADSAFE float cog_lerp(float a, float b, float t);
static inline COG_THREADSAFE float cog_deg_to_rad(float deg);
static inline COG_THREADSAFE float cog_rad_to_deg(float rad);

// cog_vec2
static inline COG_THREADSAFE cog_vec2 cog_vec2_add(cog_vec2 a, cog_vec2 b);
static inline COG_THREADSAFE cog_vec2 cog_vec2_sub(cog_vec2 a, cog_vec2 b);
static inline COG_THREADSAFE cog_vec2 cog_vec2_scale(cog_vec2 v, float s);
static inline COG_THREADSAFE float    cog_vec2_dot(cog_vec2 a, cog_vec2 b);
static inline COG_THREADSAFE float    cog_vec2_length(cog_vec2 v);
static inline COG_THREADSAFE cog_vec2 cog_vec2_normalize(cog_vec2 v);   // a zero vector gives the zero vector, not NaN
static inline COG_THREADSAFE cog_vec2 cog_vec2_lerp(cog_vec2 a, cog_vec2 b, float t);
static inline COG_THREADSAFE cog_vec2 cog_vec2_rotate(cog_vec2 v, float angle);

// cog_vec3
static inline COG_THREADSAFE cog_vec3 cog_vec3_add(cog_vec3 a, cog_vec3 b);
static inline COG_THREADSAFE cog_vec3 cog_vec3_sub(cog_vec3 a, cog_vec3 b);
static inline COG_THREADSAFE cog_vec3 cog_vec3_scale(cog_vec3 v, float s);
static inline COG_THREADSAFE float    cog_vec3_dot(cog_vec3 a, cog_vec3 b);
static inline COG_THREADSAFE cog_vec3 cog_vec3_cross(cog_vec3 a, cog_vec3 b);
static inline COG_THREADSAFE float    cog_vec3_length(cog_vec3 v);
static inline COG_THREADSAFE cog_vec3 cog_vec3_normalize(cog_vec3 v);   // a zero vector gives the zero vector, not NaN
static inline COG_THREADSAFE cog_vec3 cog_vec3_lerp(cog_vec3 a, cog_vec3 b, float t);

// cog_quat
static inline COG_THREADSAFE cog_quat cog_quat_identity(void);
static inline COG_THREADSAFE cog_quat cog_quat_from_axis_angle(cog_vec3 axis, float angle);   // counter-clockwise looking down the axis, which need not be unit; a zero axis gives the identity
static inline COG_THREADSAFE cog_quat cog_quat_from_euler(float pitch, float yaw, float roll);   // radians: yaw about Y, then pitch about X, then roll about Z
static inline COG_THREADSAFE cog_quat cog_quat_mul(cog_quat a, cog_quat b);   // the Hamilton product: rotates by b, then by a
static inline COG_THREADSAFE cog_quat cog_quat_slerp(cog_quat a, cog_quat b, float t);   // the shorter way round
static inline COG_THREADSAFE cog_vec3 cog_quat_rotate(cog_quat q, cog_vec3 v);   // q need not be unit; a zero q leaves v as it is

// cog_mat4
static inline COG_THREADSAFE cog_mat4 cog_mat4_identity(void);
static inline COG_THREADSAFE cog_mat4 cog_mat4_mul(cog_mat4 a, cog_mat4 b);   // transforms by b, then by a
static inline COG_THREADSAFE cog_mat4 cog_mat4_invert(cog_mat4 m);   // a singular matrix gives zeros
static inline COG_THREADSAFE cog_mat4 cog_mat4_translate(cog_vec3 t);
static inline COG_THREADSAFE cog_mat4 cog_mat4_scale(cog_vec3 s);
static inline COG_THREADSAFE cog_mat4 cog_mat4_from_quat(cog_quat q);   // q need not be unit; a zero q gives the identity
static inline COG_THREADSAFE cog_mat4 cog_mat4_trs(cog_vec3 t, cog_quat r, cog_vec3 s);   // translate × rotate × scale
static inline COG_THREADSAFE cog_mat4 cog_mat4_perspective(float fov_y, float aspect, float near_plane, float far_plane);   // fov_y is vertical; looks down -Z, the near plane at depth 0 and the far at 1
static inline COG_THREADSAFE cog_mat4 cog_mat4_ortho(float left, float right, float bottom, float top, float near_plane, float far_plane);   // looks down -Z, the near plane at depth 0 and the far at 1
static inline COG_THREADSAFE cog_mat4 cog_mat4_look_at(cog_vec3 eye, cog_vec3 target, cog_vec3 up);   // the view matrix: eye to the origin, target onto -Z, up toward +Y; an up along the view falls back to +Y, then +Z
static inline COG_THREADSAFE cog_vec3 cog_mat4_transform_point(cog_mat4 m, cog_vec3 p);   // applies translation, without dividing by w
static inline COG_THREADSAFE cog_vec3 cog_mat4_transform_direction(cog_mat4 m, cog_vec3 direction);   // ignores translation

// Bodies

static inline float cog_clamp(float value, float min, float max) {
    if (value < min) return min;
    if (value > max) return max;
    return value;
}

static inline float cog_lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

static inline float cog_deg_to_rad(float deg) {
    return deg * (3.14159265358979323846f / 180.0f);
}

static inline float cog_rad_to_deg(float rad) {
    return rad * (180.0f / 3.14159265358979323846f);
}

static inline cog_vec2 cog_vec2_add(cog_vec2 a, cog_vec2 b) {
    cog_vec2 result = {a.x + b.x, a.y + b.y};
    return result;
}

static inline cog_vec2 cog_vec2_sub(cog_vec2 a, cog_vec2 b) {
    cog_vec2 result = {a.x - b.x, a.y - b.y};
    return result;
}

static inline cog_vec2 cog_vec2_scale(cog_vec2 v, float s) {
    cog_vec2 result = {v.x * s, v.y * s};
    return result;
}

static inline float cog_vec2_dot(cog_vec2 a, cog_vec2 b) {
    return a.x * b.x + a.y * b.y;
}

static inline float cog_vec2_length(cog_vec2 v) {
    return sqrtf(cog_vec2_dot(v, v));
}

static inline cog_vec2 cog_vec2_normalize(cog_vec2 v) {
    float length = cog_vec2_length(v);
    return length == 0.0f ? v : cog_vec2_scale(v, 1.0f / length);
}

static inline cog_vec2 cog_vec2_lerp(cog_vec2 a, cog_vec2 b, float t) {
    cog_vec2 result = {cog_lerp(a.x, b.x, t), cog_lerp(a.y, b.y, t)};
    return result;
}

static inline cog_vec2 cog_vec2_rotate(cog_vec2 v, float angle) {
    float s = sinf(angle), c = cosf(angle);
    cog_vec2 result = {v.x * c - v.y * s, v.x * s + v.y * c};
    return result;
}

static inline cog_vec3 cog_vec3_add(cog_vec3 a, cog_vec3 b) {
    cog_vec3 result = {a.x + b.x, a.y + b.y, a.z + b.z};
    return result;
}

static inline cog_vec3 cog_vec3_sub(cog_vec3 a, cog_vec3 b) {
    cog_vec3 result = {a.x - b.x, a.y - b.y, a.z - b.z};
    return result;
}

static inline cog_vec3 cog_vec3_scale(cog_vec3 v, float s) {
    cog_vec3 result = {v.x * s, v.y * s, v.z * s};
    return result;
}

static inline float cog_vec3_dot(cog_vec3 a, cog_vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline cog_vec3 cog_vec3_cross(cog_vec3 a, cog_vec3 b) {
    cog_vec3 result = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    return result;
}

static inline float cog_vec3_length(cog_vec3 v) {
    return sqrtf(cog_vec3_dot(v, v));
}

static inline cog_vec3 cog_vec3_normalize(cog_vec3 v) {
    float length = cog_vec3_length(v);
    return length == 0.0f ? v : cog_vec3_scale(v, 1.0f / length);
}

static inline cog_vec3 cog_vec3_lerp(cog_vec3 a, cog_vec3 b, float t) {
    cog_vec3 result = {cog_lerp(a.x, b.x, t), cog_lerp(a.y, b.y, t), cog_lerp(a.z, b.z, t)};
    return result;
}

static inline cog_quat cog_quat_identity(void) {
    cog_quat result = {0.0f, 0.0f, 0.0f, 1.0f};
    return result;
}

static inline cog_quat cog_quat_from_axis_angle(cog_vec3 axis, float angle) {
    float length = cog_vec3_length(axis);
    if (length == 0.0f) return cog_quat_identity();
    float s = sinf(angle * 0.5f) / length;   // dividing by the length makes the axis unit
    cog_quat result = {axis.x * s, axis.y * s, axis.z * s, cosf(angle * 0.5f)};
    return result;
}

static inline cog_quat cog_quat_from_euler(float pitch, float yaw, float roll) {
    cog_quat y = {0.0f, sinf(yaw * 0.5f), 0.0f, cosf(yaw * 0.5f)};
    cog_quat x = {sinf(pitch * 0.5f), 0.0f, 0.0f, cosf(pitch * 0.5f)};
    cog_quat z = {0.0f, 0.0f, sinf(roll * 0.5f), cosf(roll * 0.5f)};
    return cog_quat_mul(cog_quat_mul(y, x), z);
}

static inline cog_quat cog_quat_mul(cog_quat a, cog_quat b) {
    cog_quat result = {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
    return result;
}

static inline cog_quat cog_quat_slerp(cog_quat a, cog_quat b, float t) {
    float cosine = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    float b_sign = cosine < 0.0f ? -1.0f : 1.0f;   // q and -q are the same rotation; the nearer is the shorter way
    cosine *= b_sign;
    float a_weight = 1.0f - t, b_weight = t;   // nearly equal rotations lerp, where the sine below would vanish
    if (cosine < 0.9995f) {
        float angle = acosf(cosine), sine = sinf(angle);
        a_weight = sinf((1.0f - t) * angle) / sine;
        b_weight = sinf(t * angle) / sine;
    }
    b_weight *= b_sign;
    cog_quat result = {
        a.x * a_weight + b.x * b_weight,
        a.y * a_weight + b.y * b_weight,
        a.z * a_weight + b.z * b_weight,
        a.w * a_weight + b.w * b_weight,
    };
    float length = sqrtf(result.x * result.x + result.y * result.y + result.z * result.z + result.w * result.w);
    if (length == 0.0f) return result;
    cog_quat unit = {result.x / length, result.y / length, result.z / length, result.w / length};
    return unit;
}

static inline cog_vec3 cog_quat_rotate(cog_quat q, cog_vec3 v) {
    float length_squared = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (length_squared == 0.0f) return v;
    // q v q⁻¹, expanded: v + 2(w (u × v) + u × (u × v)) / |q|², with u the vector part.
    cog_vec3 u = {q.x, q.y, q.z};
    cog_vec3 uv = cog_vec3_cross(u, v);
    cog_vec3 turn = cog_vec3_add(cog_vec3_scale(uv, q.w), cog_vec3_cross(u, uv));
    return cog_vec3_add(v, cog_vec3_scale(turn, 2.0f / length_squared));
}

static inline cog_mat4 cog_mat4_identity(void) {
    cog_mat4 result = {{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    }};
    return result;
}

static inline cog_mat4 cog_mat4_mul(cog_mat4 a, cog_mat4 b) {
    cog_mat4 result = {{0.0f}};
    for (int column = 0; column < 4; column++)
        for (int row = 0; row < 4; row++)
            for (int inner = 0; inner < 4; inner++)
                result.m[column * 4 + row] += a.m[inner * 4 + row] * b.m[column * 4 + inner];
    return result;
}

static inline cog_mat4 cog_mat4_invert(cog_mat4 m) {
    // The adjugate over the determinant, from the 2×2 minors of the first two columns (s) and the last two (c).
    // a<column><row> names m's entries.
    float a00 = m.m[0], a01 = m.m[1], a02 = m.m[2], a03 = m.m[3];
    float a10 = m.m[4], a11 = m.m[5], a12 = m.m[6], a13 = m.m[7];
    float a20 = m.m[8], a21 = m.m[9], a22 = m.m[10], a23 = m.m[11];
    float a30 = m.m[12], a31 = m.m[13], a32 = m.m[14], a33 = m.m[15];
    float s0 = a00 * a11 - a10 * a01, s1 = a00 * a12 - a10 * a02, s2 = a00 * a13 - a10 * a03;
    float s3 = a01 * a12 - a11 * a02, s4 = a01 * a13 - a11 * a03, s5 = a02 * a13 - a12 * a03;
    float c0 = a20 * a31 - a30 * a21, c1 = a20 * a32 - a30 * a22, c2 = a20 * a33 - a30 * a23;
    float c3 = a21 * a32 - a31 * a22, c4 = a21 * a33 - a31 * a23, c5 = a22 * a33 - a32 * a23;
    float determinant = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    if (determinant == 0.0f) {
        cog_mat4 zeros = {{0.0f}};
        return zeros;
    }
    float d = 1.0f / determinant;
    cog_mat4 result = {{
        ( a11 * c5 - a12 * c4 + a13 * c3) * d,
        (-a01 * c5 + a02 * c4 - a03 * c3) * d,
        ( a31 * s5 - a32 * s4 + a33 * s3) * d,
        (-a21 * s5 + a22 * s4 - a23 * s3) * d,
        (-a10 * c5 + a12 * c2 - a13 * c1) * d,
        ( a00 * c5 - a02 * c2 + a03 * c1) * d,
        (-a30 * s5 + a32 * s2 - a33 * s1) * d,
        ( a20 * s5 - a22 * s2 + a23 * s1) * d,
        ( a10 * c4 - a11 * c2 + a13 * c0) * d,
        (-a00 * c4 + a01 * c2 - a03 * c0) * d,
        ( a30 * s4 - a31 * s2 + a33 * s0) * d,
        (-a20 * s4 + a21 * s2 - a23 * s0) * d,
        (-a10 * c3 + a11 * c1 - a12 * c0) * d,
        ( a00 * c3 - a01 * c1 + a02 * c0) * d,
        (-a30 * s3 + a31 * s1 - a32 * s0) * d,
        ( a20 * s3 - a21 * s1 + a22 * s0) * d,
    }};
    return result;
}

static inline cog_mat4 cog_mat4_translate(cog_vec3 t) {
    cog_mat4 result = cog_mat4_identity();
    result.m[12] = t.x;
    result.m[13] = t.y;
    result.m[14] = t.z;
    return result;
}

static inline cog_mat4 cog_mat4_scale(cog_vec3 s) {
    cog_mat4 result = cog_mat4_identity();
    result.m[0] = s.x;
    result.m[5] = s.y;
    result.m[10] = s.z;
    return result;
}

static inline cog_mat4 cog_mat4_from_quat(cog_quat q) {
    float length_squared = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    float s = length_squared == 0.0f ? 0.0f : 2.0f / length_squared;   // 2 / |q|² makes q unit
    float xx = q.x * q.x * s, yy = q.y * q.y * s, zz = q.z * q.z * s;
    float xy = q.x * q.y * s, xz = q.x * q.z * s, yz = q.y * q.z * s;
    float wx = q.w * q.x * s, wy = q.w * q.y * s, wz = q.w * q.z * s;
    cog_mat4 result = {{
        1.0f - (yy + zz), xy + wz,          xz - wy,          0.0f,
        xy - wz,          1.0f - (xx + zz), yz + wx,          0.0f,
        xz + wy,          yz - wx,          1.0f - (xx + yy), 0.0f,
        0.0f,             0.0f,             0.0f,             1.0f,
    }};
    return result;
}

static inline cog_mat4 cog_mat4_trs(cog_vec3 t, cog_quat r, cog_vec3 s) {
    cog_mat4 result = cog_mat4_from_quat(r);
    for (int row = 0; row < 3; row++) {
        result.m[row] *= s.x;
        result.m[4 + row] *= s.y;
        result.m[8 + row] *= s.z;
    }
    result.m[12] = t.x;
    result.m[13] = t.y;
    result.m[14] = t.z;
    return result;
}

static inline cog_mat4 cog_mat4_perspective(float fov_y, float aspect, float near_plane, float far_plane) {
    float focal_length = 1.0f / tanf(fov_y * 0.5f);
    float depth = 1.0f / (near_plane - far_plane);
    cog_mat4 result = {{
        focal_length / aspect, 0.0f,         0.0f,                             0.0f,
        0.0f,                  focal_length, 0.0f,                             0.0f,
        0.0f,                  0.0f,         far_plane * depth,                -1.0f,
        0.0f,                  0.0f,         far_plane * near_plane * depth,   0.0f,
    }};
    return result;
}

static inline cog_mat4 cog_mat4_ortho(float left, float right, float bottom, float top, float near_plane, float far_plane) {
    float width = 1.0f / (right - left), height = 1.0f / (top - bottom), depth = 1.0f / (near_plane - far_plane);
    cog_mat4 result = {{
        2.0f * width,             0.0f,                      0.0f,               0.0f,
        0.0f,                     2.0f * height,             0.0f,               0.0f,
        0.0f,                     0.0f,                      depth,              0.0f,
        -(right + left) * width,  -(top + bottom) * height,  near_plane * depth, 1.0f,
    }};
    return result;
}

static inline cog_mat4 cog_mat4_look_at(cog_vec3 eye, cog_vec3 target, cog_vec3 up) {
    cog_vec3 forward = cog_vec3_normalize(cog_vec3_sub(target, eye));
    cog_vec3 side = cog_vec3_cross(forward, cog_vec3_normalize(up));
    // An up along forward leaves no side: +Y stands in for it, then +Z.
    cog_vec3 fallbacks[2] = {{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    for (int i = 0; i < 2 && cog_vec3_dot(side, side) < 1e-6f; i++) side = cog_vec3_cross(forward, fallbacks[i]);
    side = cog_vec3_normalize(side);
    cog_vec3 vertical = cog_vec3_cross(side, forward);
    cog_mat4 result = {{
        side.x,                     vertical.x,                     -forward.x,                0.0f,
        side.y,                     vertical.y,                     -forward.y,                0.0f,
        side.z,                     vertical.z,                     -forward.z,                0.0f,
        -cog_vec3_dot(side, eye),   -cog_vec3_dot(vertical, eye),   cog_vec3_dot(forward, eye), 1.0f,
    }};
    return result;
}

static inline cog_vec3 cog_mat4_transform_point(cog_mat4 m, cog_vec3 p) {
    cog_vec3 result = cog_mat4_transform_direction(m, p);
    result.x += m.m[12];
    result.y += m.m[13];
    result.z += m.m[14];
    return result;
}

static inline cog_vec3 cog_mat4_transform_direction(cog_mat4 m, cog_vec3 direction) {
    cog_vec3 result = {
        m.m[0] * direction.x + m.m[4] * direction.y + m.m[8] * direction.z,
        m.m[1] * direction.x + m.m[5] * direction.y + m.m[9] * direction.z,
        m.m[2] * direction.x + m.m[6] * direction.y + m.m[10] * direction.z,
    };
    return result;
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_MATH_H
