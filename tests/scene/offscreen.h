// What scene's drawing tests share: an offscreen cog_test_run of a 640 by 200 target, whose render callback renders
// one scene through the forward pipeline and reads the target for PROBE, the scene's camera, a node drawing the quad,
// settling a shader or an id, and reads held until released.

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

// Reads under "held", each held until release_read completes it: a file system mounted by mount_held.
static struct {
    cog_mutex lock;
    bool asked;
    cog_fs_request request;
} held;

static inline void hold_read(void *, cog_fs_request request, const char *) {
    cog_mutex_lock(&held.lock);
    held.asked = true;
    held.request = request;
    cog_mutex_unlock(&held.lock);
}

static inline void answer_none(void *, cog_fs_request request, const char *) {
    cog_fs_complete(request, COG_FS_NOT_FOUND);
}

static inline void mount_held(void) {
    cog_fs fs = cog_fs_create(&(cog_fs_reader){.read = hold_read, .stat = answer_none, .list = answer_none}, nullptr);
    cog_fs_mount_read_only(fs, "held", 10);
}

// Steps until a held read is asked, then completes it with 4 bytes.
static inline bool release_read(void) {
    for (;;) {
        cog_mutex_lock(&held.lock);
        bool asked = held.asked;
        held.asked = false;
        cog_mutex_unlock(&held.lock);
        if (asked) break;
        if (!cog_test_step()) return false;
    }
    cog_fs_complete_read(held.request, COG_FS_OK, (cog_bytes){"held", 4});
    return true;
}

// Steps while id reads PENDING.
static inline bool settle_id(const char *id) {
    while (cog_get_resource_state(id) == COG_RESOURCE_PENDING)
        if (!cog_test_step()) return false;
    return true;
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
#define CYAN {255, 255, 0, 255}
