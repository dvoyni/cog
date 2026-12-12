// cog_math.h included alone, as a C++ game's, calling every function so that every inline body compiles as C++:
// built with zig c++ -std=c++11 -Wall -Wextra -Wpedantic -Werror.

#include "cog_math.h"

int main() {
    cog_vec2 a2 = {1.0f, 2.0f}, b2 = {3.0f, 4.0f};
    cog_vec3 a3 = {1.0f, 2.0f, 3.0f}, b3 = {4.0f, 5.0f, 6.0f};
    cog_quat q = cog_quat_identity();
    cog_mat4 m = cog_mat4_identity();

    float s = cog_clamp(2.0f, 0.0f, 1.0f) + cog_lerp(0.0f, 1.0f, 0.5f);
    s += cog_rad_to_deg(cog_deg_to_rad(s));

    cog_vec2 v2 = cog_vec2_add(a2, b2);
    v2 = cog_vec2_sub(v2, a2);
    v2 = cog_vec2_scale(v2, s);
    v2 = cog_vec2_normalize(v2);
    v2 = cog_vec2_lerp(v2, b2, 0.5f);
    v2 = cog_vec2_rotate(v2, 1.0f);
    s += cog_vec2_dot(v2, a2) + cog_vec2_length(v2);

    cog_vec3 v3 = cog_vec3_add(a3, b3);
    v3 = cog_vec3_sub(v3, a3);
    v3 = cog_vec3_scale(v3, s);
    v3 = cog_vec3_cross(v3, b3);
    v3 = cog_vec3_normalize(v3);
    v3 = cog_vec3_lerp(v3, b3, 0.5f);
    s += cog_vec3_dot(v3, a3) + cog_vec3_length(v3);

    q = cog_quat_mul(q, cog_quat_from_axis_angle(a3, s));
    q = cog_quat_slerp(q, cog_quat_from_euler(0.1f, 0.2f, 0.3f), 0.5f);
    v3 = cog_quat_rotate(q, v3);

    m = cog_mat4_mul(m, cog_mat4_invert(m));
    m = cog_mat4_mul(m, cog_mat4_translate(v3));
    m = cog_mat4_mul(m, cog_mat4_scale(b3));
    m = cog_mat4_mul(m, cog_mat4_from_quat(q));
    m = cog_mat4_mul(m, cog_mat4_trs(a3, q, b3));
    m = cog_mat4_mul(m, cog_mat4_perspective(1.0f, 1.5f, 0.1f, 100.0f));
    m = cog_mat4_mul(m, cog_mat4_ortho(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 100.0f));
    m = cog_mat4_mul(m, cog_mat4_look_at(a3, b3, v3));
    v3 = cog_mat4_transform_point(m, cog_mat4_transform_direction(m, v3));

    (void)v2, (void)v3, (void)m;
    return 0;
}
