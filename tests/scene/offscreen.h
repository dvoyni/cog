// What scene's drawing tests share: an offscreen cog_test_run of a 640 by 200 target, whose render callback renders
// one scene through the forward pipeline and reads the target for PROBE, the scene's camera, a node drawing the quad,
// and settling a shader.

#pragma once

#include "cog.h"
#include "cog_test.h"
#include "probe.h"
#include "test.h"

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// The target: its centre is the world's origin under the camera, one unit a pixel, +Y up.
constexpr int32_t target_width = 640, target_height = 200;

static inline void run_offscreen(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {target_width, target_height}}, body,
                                 nullptr));
}

// The scene drawn by the render callback, through the forward pipeline.
static cog_scene scene;

static inline void render_scene(void *, cog_gfx_texture target) {
    cog_scene_render_forward(scene, target);
    probe_read(target);
}

// Makes the scene, with an orthographic camera of height 0 at the origin clearing to clear.
static inline void make_scene_clearing_to(cog_color clear) {
    scene = cog_scene_create();
    cog_node camera = cog_node_create(scene, (cog_node){});
    cog_node_set_camera(camera, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = clear});
}

// A node under parent drawing the quad, 100 by 100, at x, y, with material.
static inline cog_node square(cog_node parent, float x, float y, cog_material material) {
    cog_node node = cog_node_create(scene, parent);
    cog_node_set_mesh(node, cog_mesh_get("cog:meshes/quad"));
    cog_node_set_material(node, material);
    cog_node_set_transform(node, (cog_vec3){x, y, 0}, cog_quat_identity(), (cog_vec3){100, 100, 1});
    return node;
}

// Steps until shader is ready, then once more, so the materials made with it are too and the next render draws with
// them.
static inline bool settle_shader(cog_gfx_shader shader) {
    while (cog_gfx_shader_get_state(shader) == COG_RESOURCE_PENDING)
        if (!cog_test_step()) return false;
    return cog_test_step();
}

// The target pixel of world position x, y.
#define AT(x, y) target_width / 2 + (x), target_height / 2 - (y)

// Colours as the target reads them, in BGRA order.
#define WHITE {255, 255, 255, 255}
#define BLACK {0, 0, 0, 255}
#define RED {0, 0, 255, 255}
#define GREEN {0, 255, 0, 255}
#define BLUE {255, 0, 0, 255}
#define YELLOW {0, 255, 255, 255}
#define MAGENTA {255, 0, 255, 255}
