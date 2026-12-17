// The debug shapes example: a window showing a few lit meshes under a perspective camera, with debug shapes drawn over
// them by the default render, since it sets no render callback of its own.
//
// - Axes at the origin as lines, X red, Y green and Z blue; each mesh's bounds as a white wireframe box; and a cyan
//   wireframe sphere circling the meshes, all drawn from the update.
// - A label over each mesh, its name as world text facing the camera, and the scene time as overlay text at the
//   target's top left, with a legend of the colours below it.
// - A yellow ray swept back and forth across the meshes each update from a marked origin at the left. Its
//   cog_scene_raycast_all hits are marked by small spheres kept for two seconds, so they trail the ray: the nearest
//   red, the others orange. The ground is in a layer the ray leaves out, so it is never hit.
// - A ring of twelve posts, vertical lines rising and falling in turn, each with a sphere on top, drawn from the
//   items of a high-priority job the update starts and waits for, since the debug calls are thread-safe.
// - A magenta line passing behind the meshes, its hidden parts drawn faint.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>
#include <stdio.h>

// Updates per second; each moves the example on by one step of 1/RATE seconds.
enum { RATE = 60 };

// The layers: the meshes the ray picks, and the ground it leaves out.
enum { PICKED = 1, GROUND = 2 };

// A full turn, in radians.
static const float TURN = 6.2831853f;

static const cog_color WHITE = {255, 255, 255, 255}, YELLOW = {255, 230, 0, 255};

static cog_scene scene;
static float seconds;   // the updates' time

// The meshes, resting on the ground behind the axes: three in a row across the ray's sweep and one behind them.
static struct {
    const char *name, *mesh;
    cog_vec3 color, position, scale;
} meshes[] = {
    {"cube", "cog:meshes/cube", {0.1f, 0.6f, 0.6f}, {-3, 0.6f, -1}, {1.2f, 1.2f, 1.2f}},
    {"sphere", "cog:meshes/sphere", {0.8f, 0.3f, 0.1f}, {0, 0.7f, -1}, {1.4f, 1.4f, 1.4f}},
    {"pillar", "cog:meshes/cube", {0.6f, 0.6f, 0.2f}, {3, 1, -1}, {0.8f, 2, 0.8f}},
    {"ball", "cog:meshes/sphere", {0.3f, 0.3f, 0.9f}, {1.5f, 0.5f, -4}, {1, 1, 1}},
};
enum { MESHES = sizeof meshes / sizeof meshes[0] };
static cog_legacy_node mesh_nodes[MESHES];   // made in main

// The uniform data of cog:shaders/lit's "material" binding, as WGSL lays out its struct: a vec4f, a vec3f with the
// f32 after it in its last 4 bytes, one more f32, and padding to a multiple of 16 bytes.
typedef struct lit_material {
    float base_color[4];   // linear RGBA
    float emissive[3];     // linear RGB
    float metallic, roughness;
    float padding[3];
} lit_material;

// A matte cog:shaders/lit material of base colour, opaque.
static cog_material lit(cog_vec3 base_color) {
    cog_material material = cog_material_create(cog_new_resource_id(), &(cog_material_desc){
        .shader = cog_gfx_shader_get("cog:shaders/lit")});
    lit_material data = {{base_color.x, base_color.y, base_color.z, 1}, {0}, 0, 0.6f, {0}};
    cog_material_set_binding(material, "material", (cog_gfx_bind){.data = COG_BYTES(data)});   // copied
    return material;
}

// A node of the scene drawing mesh with material, at position, scaled by scale.
static cog_legacy_node mesh_node(const char *mesh, cog_vec3 color, cog_vec3 position, cog_vec3 scale) {
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){0});
    cog_legacy_node_set_mesh(node, cog_mesh_get(mesh));
    cog_legacy_node_set_material(node, lit(color));
    cog_legacy_node_set_transform(node, position, cog_quat_identity(), scale);
    return node;
}

// The ring of posts around the meshes' middle, drawn by a job's items: each item draws one post, its height
// waving with its place in the ring.
enum { POSTS = 12 };

static bool draw_post(void *payload, uint32_t index) {
    float t = *(const float *)payload;
    float angle = TURN * ((float)index + 0.5f) / POSTS;   // half a step round, so no post hides the Z axis
    cog_vec3 foot = {5.5f * cosf(angle), 0, -2 + 3.5f * sinf(angle)};
    cog_vec3 top = {foot.x, 0.8f + 0.6f * sinf(3 * t - angle), foot.z};
    cog_color color = {(uint8_t)(140 + 100 * cosf(angle)), 200, (uint8_t)(140 + 100 * sinf(angle)), 255};
    cog_scene_debug_line(scene, foot, top, color, 0);
    cog_scene_debug_sphere(scene, top, 0.12f, color, 0);
    return true;
}

// The ray's origin, at the left of the meshes at their middle's height.
static const cog_vec3 ray_origin = {-6.5f, 0.6f, -1.5f};

static void update(void *payload) {
    (void)payload;
    seconds += 1.0f / RATE;

    // Axes at the origin, 1.5 long.
    cog_vec3 origin = {0, 0, 0};
    cog_scene_debug_line(scene, origin, (cog_vec3){1.5f, 0, 0}, (cog_color){255, 60, 60, 255}, 0);
    cog_scene_debug_line(scene, origin, (cog_vec3){0, 1.5f, 0}, (cog_color){60, 255, 60, 255}, 0);
    cog_scene_debug_line(scene, origin, (cog_vec3){0, 0, 1.5f}, (cog_color){80, 120, 255, 255}, 0);

    // Each mesh's bounds under its node's world transform, and its label above them, its top left at the box's top
    // left front corner raised a little.
    for (int i = 0; i < MESHES; i++) {
        cog_legacy_node node = mesh_nodes[i];
        cog_box bounds = cog_mesh_get_bounds(cog_legacy_node_get_mesh(node));
        cog_mat4 world = cog_legacy_node_get_world_transform(node);
        cog_scene_debug_box(scene, bounds, world, WHITE, 0);
        cog_vec3 corner = cog_mat4_transform_point(world, (cog_vec3){bounds.min.x, bounds.max.y, bounds.max.z});
        cog_scene_debug_text(scene, cog_vec3_add(corner, (cog_vec3){0, 0.6f, 0}), meshes[i].name, WHITE, 0);
    }

    // A sphere circling the meshes once in 6 seconds.
    float circle = TURN * seconds / 6;
    cog_scene_debug_sphere(scene, (cog_vec3){3.5f * cosf(circle), 2.5f, -2 + 2.5f * sinf(circle)}, 0.4f,
                           (cog_color){60, 220, 255, 255}, 0);

    // The swept ray: its direction turns about Y, 25 degrees either side of +X, there and back in 8 seconds. Each
    // hit is marked for two seconds, so the marks trail the ray.
    float sweep = cog_deg_to_rad(25) * sinf(TURN * seconds / 8);
    cog_ray ray = {ray_origin, {cosf(sweep), 0, sinf(sweep)}};
    cog_scene_debug_sphere(scene, ray.origin, 0.15f, YELLOW, 0);
    cog_scene_debug_line(scene, ray.origin, cog_vec3_add(ray.origin, cog_vec3_scale(ray.direction, 14)), YELLOW, 0);
    cog_scene_hit hits[4];
    uint32_t count = cog_scene_raycast_all(scene, ray, PICKED, hits, sizeof hits / sizeof hits[0]);
    for (uint32_t i = 0; i < count; i++)
        cog_scene_debug_sphere(scene, hits[i].position, 0.06f,
                               i == 0 ? (cog_color){255, 40, 40, 255} : (cog_color){255, 160, 30, 255}, 2);

    // A line behind the meshes, as the camera sees them: its parts they hide are drawn faint.
    cog_scene_debug_line(scene, (cog_vec3){-5, 0.6f, -2.5f}, (cog_vec3){5, 0.6f, -2.5f}, (cog_color){255, 60, 220, 255},
                         0);

    // The ring of posts, from a high-priority job's items. Its items all finish at once, so waiting for it is safe;
    // releasing it lets its handle go.
    cog_job job = cog_job_run(draw_post, &seconds, POSTS, COG_JOB_HIGH);
    cog_job_wait(job);
    cog_job_release(job);

    // The scene time at the target's top left, and the legend under it.
    char text[256];
    snprintf(text, sizeof text,
             "scene time %.2f s\n"
             "yellow: the swept ray; red: its nearest hits; orange: the others\n"
             "white: mesh bounds; magenta: a line behind the meshes, faint where hidden",
             cog_scene_get_time(scene));
    cog_scene_debug_text_2d(scene, (cog_vec2){16, 16}, text, WHITE, 0);
}

int main(void) {
    cog_set_window_title("cog: debug shapes");
    cog_set_update_rate(RATE, 0);

    scene = cog_scene_create(cog_world_create());
    cog_scene_set_ambient_light(scene, (cog_vec3){0.08f, 0.09f, 0.11f});

    // Above and in front of the meshes, looking down on them by 22 degrees; it draws the ground's layer too.
    cog_legacy_node camera = cog_legacy_node_create(scene, (cog_legacy_node){0});
    cog_legacy_node_set_camera(camera, &(cog_camera){.projection = COG_CAMERA_PERSPECTIVE, .fov_y = cog_deg_to_rad(50),
                                              .layers = PICKED | GROUND, .clear_color = {14, 16, 24, 255}});
    cog_legacy_node_set_transform(camera, (cog_vec3){0, 4, 9},
                           cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, cog_deg_to_rad(-22)), (cog_vec3){1, 1, 1});

    // A directional light slanting from the front left, lighting both layers.
    cog_legacy_node sun = cog_legacy_node_create(scene, (cog_legacy_node){0});
    cog_legacy_node_set_rotation(sun, cog_quat_from_euler(cog_deg_to_rad(-50), cog_deg_to_rad(-35), 0));
    cog_legacy_node_set_light(sun, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .intensity = 2, .layers = PICKED | GROUND});

    // The ground: the plane stretched to 40 by 30, in the layer the ray leaves out, a little below the axes, so they
    // are not lost in it.
    cog_legacy_node ground = mesh_node("cog:meshes/plane", (cog_vec3){0.3f, 0.3f, 0.33f}, (cog_vec3){0, -0.02f, -5},
                                (cog_vec3){40, 1, 30});
    cog_legacy_node_set_layers(ground, GROUND);

    for (int i = 0; i < MESHES; i++)
        mesh_nodes[i] = mesh_node(meshes[i].mesh, meshes[i].color, meshes[i].position, meshes[i].scale);

    cog_on_update(update, NULL);
    cog_run();
    return 0;
}
