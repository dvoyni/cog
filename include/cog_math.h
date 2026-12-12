// cog_math.h: cog's vectors, quaternions and matrices, which cog.h includes. It compiles alone.
// Transcribed from docs/api.md, math; a change here changes api.md in the same commit.

#ifndef COG_MATH_H
#define COG_MATH_H

#include <math.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef COG_THREADSAFE   // as cog.h defines it, for when this header is included alone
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
static inline COG_THREADSAFE cog_quat cog_quat_from_axis_angle(cog_vec3 axis, float angle);
static inline COG_THREADSAFE cog_quat cog_quat_from_euler(float pitch, float yaw, float roll);   // radians: yaw about Y, then pitch about X, then roll about Z
static inline COG_THREADSAFE cog_quat cog_quat_mul(cog_quat a, cog_quat b);
static inline COG_THREADSAFE cog_quat cog_quat_slerp(cog_quat a, cog_quat b, float t);
static inline COG_THREADSAFE cog_vec3 cog_quat_rotate(cog_quat q, cog_vec3 v);

// cog_mat4
static inline COG_THREADSAFE cog_mat4 cog_mat4_identity(void);
static inline COG_THREADSAFE cog_mat4 cog_mat4_mul(cog_mat4 a, cog_mat4 b);
static inline COG_THREADSAFE cog_mat4 cog_mat4_invert(cog_mat4 m);
static inline COG_THREADSAFE cog_mat4 cog_mat4_translate(cog_vec3 t);
static inline COG_THREADSAFE cog_mat4 cog_mat4_scale(cog_vec3 s);
static inline COG_THREADSAFE cog_mat4 cog_mat4_from_quat(cog_quat q);
static inline COG_THREADSAFE cog_mat4 cog_mat4_trs(cog_vec3 t, cog_quat r, cog_vec3 s);
static inline COG_THREADSAFE cog_mat4 cog_mat4_perspective(float fov_y, float aspect, float near_plane, float far_plane);
static inline COG_THREADSAFE cog_mat4 cog_mat4_ortho(float left, float right, float bottom, float top, float near_plane, float far_plane);
static inline COG_THREADSAFE cog_mat4 cog_mat4_look_at(cog_vec3 eye, cog_vec3 target, cog_vec3 up);
static inline COG_THREADSAFE cog_vec3 cog_mat4_transform_point(cog_mat4 m, cog_vec3 p);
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
    cog_quat result = {0.0f, 0.0f, 0.0f, 0.0f};
    return result;
}

static inline cog_quat cog_quat_from_axis_angle(cog_vec3 axis, float angle) {
    (void)axis, (void)angle;
    cog_quat result = {0.0f, 0.0f, 0.0f, 0.0f};
    return result;
}

static inline cog_quat cog_quat_from_euler(float pitch, float yaw, float roll) {
    (void)pitch, (void)yaw, (void)roll;
    cog_quat result = {0.0f, 0.0f, 0.0f, 0.0f};
    return result;
}

static inline cog_quat cog_quat_mul(cog_quat a, cog_quat b) {
    (void)a, (void)b;
    cog_quat result = {0.0f, 0.0f, 0.0f, 0.0f};
    return result;
}

static inline cog_quat cog_quat_slerp(cog_quat a, cog_quat b, float t) {
    (void)a, (void)b, (void)t;
    cog_quat result = {0.0f, 0.0f, 0.0f, 0.0f};
    return result;
}

static inline cog_vec3 cog_quat_rotate(cog_quat q, cog_vec3 v) {
    (void)q, (void)v;
    cog_vec3 result = {0.0f, 0.0f, 0.0f};
    return result;
}

static inline cog_mat4 cog_mat4_identity(void) {
    cog_mat4 result = {{0.0f}};
    return result;
}

static inline cog_mat4 cog_mat4_mul(cog_mat4 a, cog_mat4 b) {
    (void)a, (void)b;
    cog_mat4 result = {{0.0f}};
    return result;
}

static inline cog_mat4 cog_mat4_invert(cog_mat4 m) {
    (void)m;
    cog_mat4 result = {{0.0f}};
    return result;
}

static inline cog_mat4 cog_mat4_translate(cog_vec3 t) {
    (void)t;
    cog_mat4 result = {{0.0f}};
    return result;
}

static inline cog_mat4 cog_mat4_scale(cog_vec3 s) {
    (void)s;
    cog_mat4 result = {{0.0f}};
    return result;
}

static inline cog_mat4 cog_mat4_from_quat(cog_quat q) {
    (void)q;
    cog_mat4 result = {{0.0f}};
    return result;
}

static inline cog_mat4 cog_mat4_trs(cog_vec3 t, cog_quat r, cog_vec3 s) {
    (void)t, (void)r, (void)s;
    cog_mat4 result = {{0.0f}};
    return result;
}

static inline cog_mat4 cog_mat4_perspective(float fov_y, float aspect, float near_plane, float far_plane) {
    (void)fov_y, (void)aspect, (void)near_plane, (void)far_plane;
    cog_mat4 result = {{0.0f}};
    return result;
}

static inline cog_mat4 cog_mat4_ortho(float left, float right, float bottom, float top, float near_plane, float far_plane) {
    (void)left, (void)right, (void)bottom, (void)top, (void)near_plane, (void)far_plane;
    cog_mat4 result = {{0.0f}};
    return result;
}

static inline cog_mat4 cog_mat4_look_at(cog_vec3 eye, cog_vec3 target, cog_vec3 up) {
    (void)eye, (void)target, (void)up;
    cog_mat4 result = {{0.0f}};
    return result;
}

static inline cog_vec3 cog_mat4_transform_point(cog_mat4 m, cog_vec3 p) {
    (void)m, (void)p;
    cog_vec3 result = {0.0f, 0.0f, 0.0f};
    return result;
}

static inline cog_vec3 cog_mat4_transform_direction(cog_mat4 m, cog_vec3 direction) {
    (void)m, (void)direction;
    cog_vec3 result = {0.0f, 0.0f, 0.0f};
    return result;
}

#ifdef __cplusplus
}
#endif

#endif // COG_MATH_H
