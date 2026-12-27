// The debug shapes example, on the world: a window showing a few lit mesh entities under a camera entity, with debug
// shapes drawn over them by the default render, since it sets no render callback of its own.
//
// - Axes at the origin as lines, X red, Y green and Z blue; each mesh's bounds, the cog_bounds the scene's update
//   derived, as a white wireframe box; and a cyan wireframe sphere circling the meshes, all drawn from the update.
// - A label over each mesh, its name, a game component of its entity, as world text facing the camera; boxes and
//   labels both come from one walk of one query over the derived bounds and the names. The scene time is overlay text
//   at the target's top left, with a legend of the colours below it.
// - The metrics under the legend, with profiling on: each one's mean and highest value over the last second, cog's and
//   the example's own, game.raycast, the time of the update's raycast.
// - A yellow ray swept back and forth across the meshes each update from a marked origin at the left. Its
//   scene_api->raycast_all hits are marked by small spheres kept for two seconds, so they trail the ray: the nearest
//   red, the others orange. Each hit is an entity: the overlay names the nearest one's, read from its name component,
//   and its box is drawn yellow. The ground is in a layer the ray leaves out, so it is never hit.
// - A ring of twelve posts, vertical lines rising and falling in turn, each with a sphere on top, drawn from the
//   items of a high-priority job the update starts and waits for, since the debug calls are thread-safe.
// - A magenta line passing behind the meshes, its hidden parts drawn faint.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>
#include <stdio.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

// Updates per second; each moves the example on by one step of 1/RATE seconds.
enum { RATE = 60 };

// The layers: the meshes the ray picks, and the ground it leaves out.
enum { PICKED = 1, GROUND = 2 };

// A full turn, in radians.
static const float TURN = 6.2831853f;

static const cog_color WHITE = {255, 255, 255, 255}, YELLOW = {255, 230, 0, 255};

static cog_world world;
static cog_scene scene;
static float seconds;   // the updates' time
static cog_metric raycast_metric;   // the raycast's time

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

// The game's own component: a mesh entity's name, for its label.
typedef struct name {
    const char *text;
} name;

static cog_component name_component;
static cog_query labelled;   // the derived bounds and the name, both read only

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
    cog_material material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/lit")});
    lit_material data = {{base_color.x, base_color.y, base_color.z, 1}, {0}, 0, 0.6f, {0}};
    scene_api->material_set_binding(material, "material", (cog_gfx_bind){.data = COG_BYTES(data)});   // copied
    return material;
}

// Records into buffer an entity drawing mesh with a matte material of color, at position, scaled by scale; its id.
static cog_entity mesh_entity(cog_command_buffer buffer, const char *mesh, cog_vec3 color, cog_vec3 position,
                              cog_vec3 scale) {
    cog_transform transform = {position, cog_quat_identity(), scale};
    cog_mesh shape = scene_api->mesh_get(mesh);
    cog_material material = lit(color);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(
        buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component()},
        (const void *[]){&transform, &shape, &material}, 3, &entity);
    return entity;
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
    scene_api->debug_line(scene, foot, top, color, 0);
    scene_api->debug_sphere(scene, top, 0.12f, color, 0);
    return true;
}

// The ray's origin, at the left of the meshes at their middle's height.
static const cog_vec3 ray_origin = {-6.5f, 0.6f, -1.5f};

static void update(void *payload) {
    (void)payload;
    seconds += 1.0f / RATE;

    // Axes at the origin, 1.5 long.
    cog_vec3 origin = {0, 0, 0};
    scene_api->debug_line(scene, origin, (cog_vec3){1.5f, 0, 0}, (cog_color){255, 60, 60, 255}, 0);
    scene_api->debug_line(scene, origin, (cog_vec3){0, 1.5f, 0}, (cog_color){60, 255, 60, 255}, 0);
    scene_api->debug_line(scene, origin, (cog_vec3){0, 0, 1.5f}, (cog_color){80, 120, 255, 255}, 0);

    // Each named mesh's bounds, as the last update derived them in world space, and its label above them, its top
    // left at the box's top left front corner raised a little. A mesh not ready has no bounds yet, so neither.
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(labelled, &chunk_count);
    for (cog_chunk *chunk = chunks; chunk < chunks + chunk_count; chunk++) {
        const cog_bounds *bounds = cog_chunk_column(chunk, 0);
        const name *names = cog_chunk_column(chunk, 1);
        for (uint32_t row = 0; row < chunk->count; row++) {
            cog_box box = bounds[row].box;
            scene_api->debug_box(scene, box, cog_mat4_identity(), WHITE, 0);
            cog_vec3 corner = {box.min.x, box.max.y + 0.6f, box.max.z};
            scene_api->debug_text(scene, corner, names[row].text, WHITE, 0);
        }
    }

    // A sphere circling the meshes once in 6 seconds.
    float circle = TURN * seconds / 6;
    scene_api->debug_sphere(scene, (cog_vec3){3.5f * cosf(circle), 2.5f, -2 + 2.5f * sinf(circle)}, 0.4f,
                           (cog_color){60, 220, 255, 255}, 0);

    // The swept ray: its direction turns about Y, 25 degrees either side of +X, there and back in 8 seconds. Each
    // hit is marked for two seconds, so the marks trail the ray.
    float sweep = cog_deg_to_rad(25) * sinf(TURN * seconds / 8);
    cog_ray ray = {ray_origin, {cosf(sweep), 0, sinf(sweep)}};
    scene_api->debug_sphere(scene, ray.origin, 0.15f, YELLOW, 0);
    scene_api->debug_line(scene, ray.origin, cog_vec3_add(ray.origin, cog_vec3_scale(ray.direction, 14)), YELLOW, 0);
    cog_scene_hit hits[4];
    double start = core_api->get_time();
    uint32_t count = scene_api->raycast_all(scene, ray, PICKED, hits, sizeof hits / sizeof hits[0]);
    core_api->metric_add(raycast_metric, core_api->get_time() - start);
    for (uint32_t i = 0; i < count; i++)
        scene_api->debug_sphere(scene, hits[i].position, 0.06f,
                               i == 0 ? (cog_color){255, 40, 40, 255} : (cog_color){255, 160, 30, 255}, 2);
    // The nearest hit's entity: its name, and its box in yellow over the white.
    const char *nearest = "nothing";
    if (count) {
        nearest = ((const name *)ecs_api->entity_read(world, hits[0].entity, name_component))->text;
        const cog_bounds *hit_bounds = ecs_api->entity_read(world, hits[0].entity, scene_api->bounds_component());
        scene_api->debug_box(scene, hit_bounds->box, cog_mat4_identity(), YELLOW, 0);
    }

    // A line behind the meshes, as the camera sees them: its parts they hide are drawn faint.
    scene_api->debug_line(scene, (cog_vec3){-5, 0.6f, -2.5f}, (cog_vec3){5, 0.6f, -2.5f}, (cog_color){255, 60, 220, 255},
                         0);

    // The ring of posts, from a high-priority job's items. Its items all finish at once, so waiting for it is safe;
    // releasing it lets its handle go.
    cog_job job = core_api->job_run(draw_post, &seconds, POSTS, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);

    // The scene time at the target's top left, the legend under it, in two lines so that a phone held sideways has room
    // for the metrics, and those, once their first second is over.
    char text[2048];
    int length = snprintf(text, sizeof text,
                          "scene time %.2f s; yellow: the ray, its nearest hit: %s\n"
                          "red: nearest hits; orange: others; white: bounds; magenta: faint\n",
                          scene_api->get_time(scene), nearest);
    core_api->metrics_format(text + length, sizeof text - (size_t)length);
    scene_api->debug_text_2d(scene, (cog_vec2){16, 16}, text, WHITE, 0);

    scene_api->update(scene);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_core_metrics_register();   // profiling, before core_api is got
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    raycast_metric = core_api->metric_get("game.raycast", COG_METRIC_SECONDS, false);
    platform_api->set_window_title("cog: debug shapes");
    platform_api->set_update_rate(RATE, 0);

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    scene_api->set_ambient_light(scene, (cog_vec3){0.08f, 0.09f, 0.11f});
    name_component = ecs_api->component_register("debug.name", sizeof(name));
    labelled = ecs_api->query_create(world, (cog_term[]){{scene_api->bounds_component(), COG_TERM_READONLY},
                                                         {name_component, COG_TERM_READONLY}}, 2);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_vec3 one = {1, 1, 1};

    // Above and in front of the meshes, looking down on them by 22 degrees; it draws the ground's layer too.
    cog_transform eye = {{0, 4, 9}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, cog_deg_to_rad(-22)), one};
    cog_camera view = {.projection = COG_CAMERA_PERSPECTIVE, .fov_y = cog_deg_to_rad(50), .layers = PICKED | GROUND,
                       .clear_color = {14, 16, 24, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                                            (const void *[]){&eye, &view}, 2, NULL);

    // A directional light slanting from the front left, lighting both layers.
    cog_transform sun_transform = {{0}, cog_quat_from_euler(cog_deg_to_rad(-50), cog_deg_to_rad(-35), 0), one};
    cog_light sun = {.type = COG_LIGHT_DIRECTIONAL, .intensity = 2, .layers = PICKED | GROUND};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                                            (const void *[]){&sun_transform, &sun}, 2, NULL);

    // The ground: the plane stretched to 40 by 30, in the layer the ray leaves out, a little below the axes, so they
    // are not lost in it. It has no name, so no label or box.
    cog_entity ground = mesh_entity(buffer, "cog:meshes/plane", (cog_vec3){0.3f, 0.3f, 0.33f},
                                    (cog_vec3){0, -0.02f, -5}, (cog_vec3){40, 1, 30});
    ecs_api->command_buffer_add(buffer, &ground, 1, scene_api->visibility_component(),
                                &(cog_visibility){.visible = true, .layers = GROUND});

    // The meshes, each named, on layer 1, the one the ray picks, as an entity without cog_visibility is.
    for (int i = 0; i < MESHES; i++) {
        cog_entity entity = mesh_entity(buffer, meshes[i].mesh, meshes[i].color, meshes[i].position, meshes[i].scale);
        ecs_api->command_buffer_add(buffer, &entity, 1, name_component, &(name){meshes[i].name});
    }

    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    platform_api->on_update(update, NULL);
    cog_run();
    return 0;
}
