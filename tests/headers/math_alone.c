// cog/math.h included alone, without cog.h: built with -std=c11 -Wall -Wextra -Wpedantic -Werror.

#include "cog/math.h"

int main(void) {
    cog_vec3 v = {1.0f, 2.0f, 3.0f};
    cog_mat4 m = cog_mat4_trs(v, cog_quat_identity(), v);
    cog_vec3 p = cog_mat4_transform_point(m, v);
    return (int)cog_clamp(p.x, 0.0f, 0.0f);
}
