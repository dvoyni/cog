// Shaders in cog: an entity for each sprite, with cog's transform and sprite, the game's motion and its moment, which its
// material names as its instance component, so that all share one material. One query walk moves them.

#include <cog.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../clock.h"

static constexpr float width = 1920, height = 1080, tau = 6.2831853f, step = 1.0f / 60;

// The sprite's instance data, struct Dissolve in the shader.
typedef struct dissolve {
    float moment;
} dissolve;

static const char dissolve_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/sprite\n"
    "struct Dissolve { moment: f32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Dissolve>;\n"
    "struct Fragment {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) uv: vec2f,\n"
    "    @location(1) @interpolate(flat) instance: u32,\n"
    "    @location(2) @interpolate(flat) color: vec4f,\n"
    "    @location(3) @interpolate(flat) moment: f32,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f, @location(2) uv: vec2f)\n"
    "    -> Fragment {\n"
    "    let at = vec4f(cog_sprite_position(instance, position), 1.0);\n"
    "    return Fragment(scene.projection * scene.view * cog_world(instance) * at, uv, instance,\n"
    "                    cog_sprite_color(cog_sprite(instance)), instances[cog_slot(instance)].moment);\n"
    "}\n"
    "fn hash(c: vec2f) -> f32 { return fract(52.9829189 * fract(dot(c, vec2f(0.06711056, 0.00583715)))); }\n"
    "fn noise(at: vec2f) -> f32 {\n"
    "    let p = at * 0.4;\n"
    "    let c = floor(p);\n"
    "    let f = (p - c) * (p - c) * (3.0 - 2.0 * (p - c));\n"
    "    return mix(mix(hash(c), hash(c + vec2f(1.0, 0.0)), f.x),\n"
    "               mix(hash(c + vec2f(0.0, 1.0)), hash(c + vec2f(1.0, 1.0)), f.x), f.y);\n"
    "}\n"
    "@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {\n"
    "    let color = cog_sprite_sample(in.instance, in.uv);\n"
    "    let n = noise(in.uv * 16.0);\n"
    "    let edge = 1.0 - smoothstep(in.moment, in.moment + 0.15, n);\n"
    // The glow as linear light, which cog's shaders work in.
    "    let glowing = mix(color.rgb, vec3f(1.0, 0.319, 0.01), edge);\n"
    "    return vec4f(glowing, color.a * step(in.moment, n)) * in.color;\n"
    "}\n";

typedef struct motion {
    float vx, vy, angle, spin;
} motion;

static const cog_core_api *core_api;         // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

static cog_gfx_atlas atlas;
static cog_gfx_sprite images[16];
static cog_world world;
static cog_scene scene;
static cog_component motion_component, dissolve_component;
static cog_material material;
static cog_query moving;
static cog_entity *entities;
static int count;

static cog_quat rotation(float angle) { return cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, angle); }

// Creates or destroys the last entities until there are wanted.
static void resize(int wanted) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    if (wanted < count) ecs_api->command_buffer_destroy_entities(buffer, entities + wanted, (uint32_t)(count - wanted));
    if (wanted > count) {
        uint32_t added = (uint32_t)(wanted - count);
        entities = realloc(entities, (size_t)wanted * sizeof *entities);
        cog_transform *transforms = malloc(added * sizeof *transforms);
        cog_sprite *sprites = malloc(added * sizeof *sprites);
        motion *motions = malloc(added * sizeof *motions);
        dissolve *dissolves = malloc(added * sizeof *dissolves);
        cog_material *materials = malloc(added * sizeof *materials);
        for (uint32_t i = 0; i < added; i++) {
            float x = random_next() * width - width / 2, y = random_next() * height - height / 2;
            motion m = {.vx = random_next() * 400 - 200, .vy = random_next() * 400 - 200};
            m.angle = random_next() * tau;
            m.spin = random_next() * 6 - 3;
            float scale = 0.5f + random_next();
            cog_color tint = {.a = 255};
            tint.r = (uint8_t)(102 + 153 * random_next());
            tint.g = (uint8_t)(102 + 153 * random_next());
            tint.b = (uint8_t)(102 + 153 * random_next());
            transforms[i] = (cog_transform){{x, y, 0}, rotation(m.angle), {scale, scale, 1}};
            sprites[i] = (cog_sprite){images[((uint32_t)count + i) % 16], {16, 16}, tint};
            motions[i] = m;
            dissolves[i].moment = random_next();
            materials[i] = material;
        }
        ecs_api->command_buffer_create_entities(buffer, added,
            (cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), scene_api->material_component(),
                              motion_component, dissolve_component},
            (const void *[]){transforms, sprites, materials, motions, dissolves}, 5, entities + count);
        free(transforms);
        free(sprites);
        free(motions);
        free(dissolves);
        free(materials);
    }
    ecs_api->world_submit(world, buffer);
    count = wanted;
}

static void move(void) {
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(moving, &chunk_count);
    for (cog_chunk *chunk = chunks; chunk < chunks + chunk_count; chunk++) {
        cog_transform *at = cog_chunk_column(chunk, 0);
        motion *m = cog_chunk_column(chunk, 1);
        dissolve *d = cog_chunk_column(chunk, 2);
        for (uint32_t i = 0; i < chunk->count; i++) {
            at[i].position.x += m[i].vx * step;
            at[i].position.y += m[i].vy * step;
            if ((at[i].position.x < -width / 2 && m[i].vx < 0) || (at[i].position.x > width / 2 && m[i].vx > 0)) m[i].vx = -m[i].vx;
            if ((at[i].position.y < -height / 2 && m[i].vy < 0) || (at[i].position.y > height / 2 && m[i].vy > 0)) m[i].vy = -m[i].vy;
            m[i].angle += m[i].spin * step;
            at[i].rotation = rotation(m[i].angle);
            d[i].moment += step / 2;
            if (d[i].moment >= 1) d[i].moment -= 1;
        }
    }
}

static void update(void *) {
    int wanted = clock_frame(core_api->get_time());
    if (wanted == 0) platform_api->quit();
    if (wanted > 0) resize(wanted);
    ecs_api->world_drain_buffers(world);
    move();
    scene_api->update(scene);
}

static void load_atlas(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    gfx_api->atlas_create_image(res, file, nullptr);
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_decoder_register_png();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();

    platform_api->set_window_title("shaders");
    platform_api->set_window_size((cog_size){1920, 1080});
    gfx_api->set_vsync(false);
    platform_api->set_update_rate(100000, 1.0f / 100000); // one update for each frame drawn
    core_api->loader_register("sprites.png", COG_LOADER_READ_FILE, load_atlas, nullptr);
    atlas = gfx_api->atlas_get("sprites.png");
    for (int i = 0; i < 16; i++)
        images[i] = gfx_api->atlas_add_region(core_api->new_resource_id(), atlas,
                                              (cog_rect){(float)(i % 4 * 256), (float)(i / 4 * 256), 16, 16}, nullptr);

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    motion_component = ecs_api->component_register("motion", sizeof(motion));
    dissolve_component = ecs_api->component_register("dissolve", sizeof(dissolve));
    material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_create(core_api->new_resource_id(), dissolve_wgsl, nullptr, 0),
        .blend = COG_GFX_BLEND_ALPHA,
        .no_depth_write = true,
        .instance_component = dissolve_component,
    });
    moving = ecs_api->query_create(world,
        (cog_term[]){{scene_api->transform_component(), 0}, {motion_component, 0}, {dissolve_component, 0}}, 3);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = height, .clear_color = {0, 0, 0, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->camera_component()},
                                            (const void *[]){&camera}, 1, nullptr);
    ecs_api->world_submit(world, buffer);
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
