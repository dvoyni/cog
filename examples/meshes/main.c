// The lit meshes example: a window showing a small scene of meshes under every type of light, drawn by the default
// render, since it sets no render callback of its own.
//
// - The built-in meshes cog:meshes/plane as the ground, cog:meshes/sphere and cog:meshes/cube, and a pyramid of the
//   example's own layout, positions and normals, made in code.
// - cog:shaders/lit materials across a range of colours and metallic and roughness values, each set by name through
//   the shader's "material" binding: a back row of spheres from glossy and matte plastic to gold and copper, a teal
//   cube, a terracotta pyramid and a marker that only glows.
// - A directional light, slanting from the front left; a blue point light circling the meshes, its marker beside it,
//   its highlights moving over them; a warm spot light shining straight down on the pyramid; and a dim ambient colour.
// - One sphere at the front right in a layer of its own, which the directional and spot lights leave out by their
//   layers: lit only by the circling light and the ambient colour, it reads darker than the rest.
// - A perspective camera looking down on the scene, and the cube and pyramid turning in the update.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>

// Updates per second; each moves the scene on by one step of 1/RATE seconds.
enum { RATE = 60 };

static cog_legacy_node cube, pyramid, circling_light, marker;
static float seconds;   // the updates' time

// The uniform data of cog:shaders/lit's "material" binding, as WGSL lays out its CogLitMaterial: a vec4f, a vec3f
// with the f32 after it in its last 4 bytes, one more f32, and padding to a multiple of 16 bytes.
typedef struct lit_material {
    float base_color[4];   // linear RGBA
    float emissive[3];     // linear RGB
    float metallic, roughness;
    float padding[3];
} lit_material;

// A cog:shaders/lit material of base colour, metallic and roughness, glowing emissive, opaque.
static cog_material lit(cog_vec3 base_color, float metallic, float roughness, cog_vec3 emissive) {
    cog_material material = cog_material_create(cog_new_resource_id(), &(cog_material_desc){
        .shader = cog_gfx_shader_get("cog:shaders/lit")});
    lit_material data = {{base_color.x, base_color.y, base_color.z, 1}, {emissive.x, emissive.y, emissive.z},
                         metallic, roughness, {0}};
    cog_material_set_binding(material, "material", (cog_gfx_bind){.data = COG_BYTES(data)});   // copied
    return material;
}

// A pyramid 1 wide and 1 tall, its square base on y = 0 and its apex above the origin: six triangles, each corner
// counter-clockwise seen from outside, its position at location 0 and its face's normal at location 1, not indexed.
static cog_mesh make_pyramid(void) {
    static const cog_vec3 apex = {0, 1, 0}, base[4] = {{-0.5f, 0, -0.5f}, {0.5f, 0, -0.5f}, {0.5f, 0, 0.5f},
                                                        {-0.5f, 0, 0.5f}};
    const cog_vec3 triangles[6][3] = {
        {base[3], base[2], apex}, {base[2], base[1], apex}, {base[1], base[0], apex}, {base[0], base[3], apex},
        {base[0], base[1], base[2]}, {base[0], base[2], base[3]},
    };
    struct {
        cog_vec3 position, normal;
    } vertices[6][3];
    for (int i = 0; i < 6; i++) {
        const cog_vec3 *t = triangles[i];
        cog_vec3 normal = cog_vec3_normalize(cog_vec3_cross(cog_vec3_sub(t[1], t[0]), cog_vec3_sub(t[2], t[0])));
        for (int corner = 0; corner < 3; corner++) {
            vertices[i][corner].position = t[corner];
            vertices[i][corner].normal = normal;
        }
    }
    cog_mesh_layout layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}};
    return cog_mesh_create(cog_new_resource_id(), layout, COG_BYTES(vertices), (cog_bytes){0});   // copied
}

// A node of scene drawing mesh with material, at position, scaled uniformly by scale.
static cog_legacy_node mesh_node(cog_scene scene, cog_mesh mesh, cog_material material, cog_vec3 position, float scale) {
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){0});
    cog_legacy_node_set_mesh(node, mesh);
    cog_legacy_node_set_material(node, material);
    cog_legacy_node_set_transform(node, position, cog_quat_identity(), (cog_vec3){scale, scale, scale});
    return node;
}

// The circling light's path: a circle of radius 4 around the scene's middle, 1.8 above the ground, once in 8 seconds.
static cog_vec3 circling_position(float t) {
    float angle = 6.2831853f * t / 8;
    return (cog_vec3){4 * cosf(angle), 1.8f, -0.5f + 4 * sinf(angle)};
}

static void update(void *payload) {
    (void)payload;
    seconds += 1.0f / RATE;
    cog_vec3 position = circling_position(seconds);
    cog_legacy_node_set_position(circling_light, position);
    cog_legacy_node_set_position(marker, position);
    cog_legacy_node_set_rotation(cube, cog_quat_from_euler(cog_deg_to_rad(20), 0.6f * seconds, 0));
    cog_legacy_node_set_rotation(pyramid, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, -0.4f * seconds));
}

int main(void) {
    cog_set_window_title("cog: lit meshes");
    cog_set_update_rate(RATE, 0);

    cog_scene scene = cog_scene_create(cog_world_create());
    cog_scene_set_ambient_light(scene, (cog_vec3){0.04f, 0.045f, 0.06f});

    // Above and in front of the scene, looking down on it by 22 degrees. Layer 2 holds the sphere the directional and
    // spot lights leave out, so the camera draws layers 1 and 2.
    cog_legacy_node camera = cog_legacy_node_create(scene, (cog_legacy_node){0});
    cog_legacy_node_set_camera(camera, &(cog_camera){.projection = COG_CAMERA_PERSPECTIVE, .fov_y = cog_deg_to_rad(50),
                                              .layers = 1 | 2, .clear_color = {14, 16, 24, 255}});
    cog_legacy_node_set_transform(camera, (cog_vec3){0, 4, 8.5f},
                           cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, cog_deg_to_rad(-22)), (cog_vec3){1, 1, 1});

    // The ground: the plane, 1 by 1 facing +Y, stretched to 40 by 30, past the camera's view.
    cog_material concrete = lit((cog_vec3){0.35f, 0.35f, 0.38f}, 0, 0.85f, (cog_vec3){0});
    cog_legacy_node ground = mesh_node(scene, cog_mesh_get("cog:meshes/plane"), concrete, (cog_vec3){0, 0, -5}, 1);
    cog_legacy_node_set_scale(ground, (cog_vec3){40, 1, 30});

    // The back row: spheres of diameter 1.4 resting on the ground, from dielectric to metal, glossy to rough.
    static const struct {
        cog_vec3 base_color;
        float metallic, roughness;
    } row[5] = {
        {{0.80f, 0.08f, 0.06f}, 0, 0.15f},     // red plastic, glossy
        {{0.20f, 0.65f, 0.20f}, 0, 0.90f},     // green plastic, matte
        {{1.00f, 0.77f, 0.34f}, 1, 0.25f},     // gold, polished
        {{0.95f, 0.64f, 0.54f}, 1, 0.60f},     // copper, brushed
        {{0.10f, 0.30f, 0.90f}, 0.5f, 0.35f},  // blue, half metal
    };
    cog_mesh sphere = cog_mesh_get("cog:meshes/sphere");
    for (int i = 0; i < 5; i++)
        mesh_node(scene, sphere, lit(row[i].base_color, row[i].metallic, row[i].roughness, (cog_vec3){0}),
                  (cog_vec3){-5 + 2.5f * (float)i, 0.7f, -2.5f}, 1.4f);

    // The front row: the cube, the pyramid under the spot light, and the sphere the directional and spot lights leave
    // out, in layer 2 alone.
    cog_material teal = lit((cog_vec3){0.10f, 0.60f, 0.60f}, 0, 0.40f, (cog_vec3){0});
    cube = mesh_node(scene, cog_mesh_get("cog:meshes/cube"), teal, (cog_vec3){-3, 0.8f, 1.5f}, 1.1f);
    pyramid = mesh_node(scene, make_pyramid(), lit((cog_vec3){0.85f, 0.45f, 0.25f}, 0, 0.55f, (cog_vec3){0}),
                        (cog_vec3){0, 0, 1.5f}, 1.6f);
    cog_legacy_node left_out = mesh_node(scene, sphere, lit((cog_vec3){0.90f, 0.90f, 0.90f}, 0, 0.50f, (cog_vec3){0}),
                                  (cog_vec3){3, 0.7f, 1.5f}, 1.4f);
    cog_legacy_node_set_layers(left_out, 2);

    // The lights. The directional light shines down its -Z axis: tilted 50 degrees down and turned 35 to come from
    // the front left. Like the spot light, it lights layer 1 alone, its default.
    cog_legacy_node sun = cog_legacy_node_create(scene, (cog_legacy_node){0});
    cog_legacy_node_set_rotation(sun, cog_quat_from_euler(cog_deg_to_rad(-50), cog_deg_to_rad(-35), 0));
    cog_legacy_node_set_light(sun, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 0.96f, 0.88f}, .intensity = 2.2f});

    cog_legacy_node spot = cog_legacy_node_create(scene, (cog_legacy_node){0});
    cog_legacy_node_set_transform(spot, (cog_vec3){0, 4, 1.5f}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0},
                                                                                   cog_deg_to_rad(-90)),
                           (cog_vec3){1, 1, 1});
    cog_legacy_node_set_light(spot, &(cog_light){.type = COG_LIGHT_SPOT, .color = {1, 0.8f, 0.55f}, .intensity = 30,
                                          .range = 8, .inner_angle = cog_deg_to_rad(18),
                                          .outer_angle = cog_deg_to_rad(28)});

    // The circling light lights both layers; its marker, a small sphere that only glows, travels with it.
    circling_light = cog_legacy_node_create(scene, (cog_legacy_node){0});
    cog_legacy_node_set_position(circling_light, circling_position(0));
    cog_legacy_node_set_light(circling_light, &(cog_light){.type = COG_LIGHT_POINT, .color = {0.45f, 0.65f, 1},
                                                    .intensity = 18, .range = 9, .layers = 1 | 2});
    marker = mesh_node(scene, sphere, lit((cog_vec3){0}, 0, 1, (cog_vec3){0.6f, 0.8f, 1}), circling_position(0),
                       0.25f);

    cog_on_update(update, NULL);
    cog_run();
    return 0;
}
