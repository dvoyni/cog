// The lit meshes example, on the world: a window showing a small scene of mesh entities under every type of light,
// each light and the camera an entity too, drawn by the default render, since it sets no render callback of its own.
//
// - The built-in meshes cog:meshes/plane as the ground, cog:meshes/sphere and cog:meshes/cube, and a pyramid of the
//   example's own layout, positions and normals, made in code.
// - cog:shaders/lit materials, each set by name through the shader's "material" binding: a teal cube, a terracotta
//   pyramid, a white sphere and a marker that only glows.
// - A back row of spheres from glossy and matte plastic to gold and copper, all of one custom material: a shader of
//   the example's own lighting each sphere by cog:wgsl/lighting from a surface of its own, its colour, metallic and
//   roughness, the material's instance component, which each sphere's entity carries. They draw as one instanced draw.
// - A directional light, slanting from the front left; a blue point light circling the meshes, its marker beside it,
//   its highlights moving over them; a warm spot light shining straight down on the pyramid; and a dim ambient colour.
// - One sphere at the front right in a layer of its own, which the directional and spot lights leave out by their
//   layers: lit only by the circling light and the ambient colour, it reads darker than the rest.
// - A perspective camera looking down on the scene.
// - The cube and the pyramid turning, and the circling light going round: the light is a child node of a pivot in the
//   scene's middle, and the marker a child of the light, so turning the pivot carries both. Each update turns the three
//   in one walk of one query over a game component, spin, then calls scene_api->update.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

// Updates per second; each moves the scene on by one step of 1/RATE seconds.
enum { RATE = 60 };

static cog_world world;
static cog_scene scene;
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
    cog_material material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/lit")});
    lit_material data = {{base_color.x, base_color.y, base_color.z, 1}, {emissive.x, emissive.y, emissive.z},
                         metallic, roughness, {0}};
    scene_api->material_set_binding(material, "material", (cog_gfx_bind){.data = COG_BYTES(data)});   // copied
    return material;
}

// The back row's material: each entity's surface, its instance component, lit as cog:shaders/lit lights a mesh with
// normals. Surface is 32 bytes in WGSL, a vec4f and two f32 rounded up to its 16-byte alignment, as its C struct is.
typedef struct surface {
    float base_color[4];   // linear RGBA
    float metallic, roughness;
    float padding[2];
} surface;

static const char surface_wgsl[] =
    "#include cog:wgsl/lighting\n"
    "struct Surface { base_color: vec4f, metallic: f32, roughness: f32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Surface>;\n"
    "struct Fragment {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) world_position: vec3f,\n"
    "    @location(1) normal: vec3f,\n"
    "    @location(2) @interpolate(flat) instance: u32,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f,\n"
    "                    @location(1) normal: vec3f) -> Fragment {\n"
    "    let world = cog_world(instance);\n"
    "    let at = world * vec4f(position, 1.0);\n"
    "    return Fragment(scene.projection * scene.view * at, at.xyz, cog_normal_to_world(world, normal), instance);\n"
    "}\n"
    "@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {\n"
    "    let own = instances[cog_slot(in.instance)];\n"
    "    let lit = CogSurface(in.world_position, normalize(in.normal), own.base_color.rgb, own.metallic,\n"
    "                         own.roughness, 1.0);\n"
    "    return vec4f(cog_lighting(lit, cog_layers(in.instance)), own.base_color.a);\n"
    "}\n";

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
    return scene_api->mesh_create(core_api->new_resource_id(), layout, COG_BYTES(vertices), (cog_bytes){0});   // copied
}

// A transform at position, turned by rotation, scaled by scale.
static cog_transform placed(cog_vec3 position, cog_quat rotation, cog_vec3 scale) {
    return (cog_transform){position, rotation, scale};
}

static cog_transform at(cog_vec3 position, float scale) {
    return placed(position, cog_quat_identity(), (cog_vec3){scale, scale, scale});
}

// The game's own component: a turn about axis at rate radians a second, from the rotation start.
typedef struct spin {
    cog_quat start;
    cog_vec3 axis;
    float    rate;
} spin;

static cog_component spin_component;
static cog_query spinners;   // transform and spin

// Records into buffer an entity drawing mesh with material, transformed by transform; its id.
static cog_entity mesh_entity(cog_command_buffer buffer, cog_mesh mesh, cog_material material,
                              cog_transform transform) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(
        buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component()},
        (const void *[]){&transform, &mesh, &material}, 3, &entity);
    return entity;
}

// Records into buffer that entity spins about axis at rate, from its rotation start.
static void spin_entity(cog_command_buffer buffer, cog_entity entity, cog_quat start, cog_vec3 axis, float rate) {
    ecs_api->command_buffer_add(buffer, &entity, 1, spin_component, &(spin){start, axis, rate});
}

static void update(void *) {
    seconds += 1.0f / RATE;

    // One walk turns every spinner: the cube, the pyramid and the circling light's pivot.
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(spinners, &chunk_count);
    for (cog_chunk *chunk = chunks; chunk < chunks + chunk_count; chunk++) {
        cog_transform *transforms = cog_chunk_column(chunk, 0);
        const spin *spins = cog_chunk_column(chunk, 1);
        for (uint32_t row = 0; row < chunk->count; row++)
            transforms[row].rotation =
                cog_quat_mul(cog_quat_from_axis_angle(spins[row].axis, spins[row].rate * seconds), spins[row].start);
    }
    scene_api->update(scene);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    platform_api->set_window_title("cog: lit meshes");
    platform_api->set_update_rate(RATE, 0);

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    scene_api->set_ambient_light(scene, (cog_vec3){0.04f, 0.045f, 0.06f});
    spin_component = ecs_api->component_register("spin", sizeof(spin));
    spinners =
        ecs_api->query_create(world, (cog_term[]){{scene_api->transform_component(), 0}, {spin_component, COG_TERM_READONLY}}, 2);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_vec3 up = {0, 1, 0}, one = {1, 1, 1};

    // Above and in front of the scene, looking down on it by 22 degrees. Layer 2 holds the sphere the directional and
    // spot lights leave out, so the camera draws layers 1 and 2.
    cog_transform eye = placed((cog_vec3){0, 4, 8.5f}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, cog_deg_to_rad(-22)),
                               one);
    cog_camera view = {.projection = COG_CAMERA_PERSPECTIVE, .fov_y = cog_deg_to_rad(50), .layers = 1 | 2,
                       .clear_color = {14, 16, 24, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                                            (const void *[]){&eye, &view}, 2, nullptr);

    // The ground: the plane, 1 by 1 facing +Y, stretched to 40 by 30, past the camera's view.
    mesh_entity(buffer, scene_api->mesh_get("cog:meshes/plane"), lit((cog_vec3){0.35f, 0.35f, 0.38f}, 0, 0.85f, (cog_vec3){0}),
                placed((cog_vec3){0, 0, -5}, cog_quat_identity(), (cog_vec3){40, 1, 30}));

    // The back row: spheres of diameter 1.4 resting on the ground, from dielectric to metal, glossy to rough, each its
    // own surface, all of one material.
    enum { ROW = 5 };
    static const surface row[ROW] = {
        {{0.80f, 0.08f, 0.06f, 1}, 0, 0.15f, {0}},     // red plastic, glossy
        {{0.20f, 0.65f, 0.20f, 1}, 0, 0.90f, {0}},     // green plastic, matte
        {{1.00f, 0.77f, 0.34f, 1}, 1, 0.25f, {0}},     // gold, polished
        {{0.95f, 0.64f, 0.54f, 1}, 1, 0.60f, {0}},     // copper, brushed
        {{0.10f, 0.30f, 0.90f, 1}, 0.5f, 0.35f, {0}},  // blue, half metal
    };
    cog_component surface_component = ecs_api->component_register("surface", sizeof(surface));
    cog_material surfaced = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_create(core_api->new_resource_id(), surface_wgsl, nullptr, 0),
        .instance_component = surface_component});
    cog_mesh sphere = scene_api->mesh_get("cog:meshes/sphere");
    cog_transform row_transforms[ROW];
    cog_mesh row_meshes[ROW];
    cog_material row_materials[ROW];
    for (int i = 0; i < ROW; i++) {
        row_transforms[i] = at((cog_vec3){-5 + 2.5f * (float)i, 0.7f, -2.5f}, 1.4f);
        row_meshes[i] = sphere;
        row_materials[i] = surfaced;
    }
    ecs_api->command_buffer_create_entities(
        buffer, ROW,
        (cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(), surface_component},
        (const void *[]){row_transforms, row_meshes, row_materials, row}, 4, nullptr);

    // The front row: the cube, the pyramid under the spot light, both turning, and the sphere the directional and spot
    // lights leave out, in layer 2 alone.
    cog_quat tilt = cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, cog_deg_to_rad(20));
    cog_entity cube = mesh_entity(buffer, scene_api->mesh_get("cog:meshes/cube"),
                                  lit((cog_vec3){0.10f, 0.60f, 0.60f}, 0, 0.40f, (cog_vec3){0}),
                                  placed((cog_vec3){-3, 0.8f, 1.5f}, tilt, (cog_vec3){1.1f, 1.1f, 1.1f}));
    spin_entity(buffer, cube, tilt, up, 0.6f);
    cog_entity pyramid = mesh_entity(buffer, make_pyramid(),
                                     lit((cog_vec3){0.85f, 0.45f, 0.25f}, 0, 0.55f, (cog_vec3){0}),
                                     at((cog_vec3){0, 0, 1.5f}, 1.6f));
    spin_entity(buffer, pyramid, cog_quat_identity(), up, -0.4f);
    cog_entity left_out = mesh_entity(buffer, sphere, lit((cog_vec3){0.90f, 0.90f, 0.90f}, 0, 0.50f, (cog_vec3){0}),
                                      at((cog_vec3){3, 0.7f, 1.5f}, 1.4f));
    ecs_api->command_buffer_add(buffer, &left_out, 1, scene_api->visibility_component(),
                                &(cog_visibility){.visible = true, .layers = 2});

    // The lights. The directional light shines down its -Z axis: tilted 50 degrees down and turned 35 to come from
    // the front left. Like the spot light, it lights layer 1 alone, its default.
    cog_transform sun_transform = placed((cog_vec3){0}, cog_quat_from_euler(cog_deg_to_rad(-50), cog_deg_to_rad(-35), 0),
                                         one);
    cog_light sun = {.type = COG_LIGHT_DIRECTIONAL, .color = {1, 0.96f, 0.88f}, .intensity = 2.2f};
    cog_transform spot_transform = placed((cog_vec3){0, 4, 1.5f},
                                          cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, cog_deg_to_rad(-90)), one);
    cog_light spot = {.type = COG_LIGHT_SPOT, .color = {1, 0.8f, 0.55f}, .intensity = 30, .range = 8,
                      .inner_angle = cog_deg_to_rad(18), .outer_angle = cog_deg_to_rad(28)};
    ecs_api->command_buffer_create_entities(buffer, 2, (cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                                            (const void *[]){(cog_transform[]){sun_transform, spot_transform},
                                                        (cog_light[]){sun, spot}},
                                       2, nullptr);

    // The circling light, 4 out from a pivot in the scene's middle, 1.8 above the ground, which turns once in 8
    // seconds; it lights both layers. Its marker, a small sphere that only glows, is its child.
    cog_entity pivot, circling;
    cog_transform pivot_transform = at((cog_vec3){0, 1.8f, -0.5f}, 1);
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->node_component()},
                                            (const void *[]){&pivot_transform, nullptr}, 2, &pivot);
    spin_entity(buffer, pivot, cog_quat_identity(), up, 6.2831853f / 8);
    cog_transform circling_transform = at((cog_vec3){4, 0, 0}, 1);
    cog_light circling_light = {.type = COG_LIGHT_POINT, .color = {0.45f, 0.65f, 1}, .intensity = 18, .range = 9,
                                .layers = 1 | 2};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->node_component(), scene_api->light_component()},
        (const void *[]){&circling_transform, &(cog_node){.parent = pivot}, &circling_light}, 3, &circling);
    cog_entity marker = mesh_entity(buffer, sphere, lit((cog_vec3){0}, 0, 1, (cog_vec3){0.6f, 0.8f, 1}),
                                    at((cog_vec3){0}, 0.25f));
    ecs_api->command_buffer_add(buffer, &marker, 1, scene_api->node_component(), &(cog_node){.parent = circling});

    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
