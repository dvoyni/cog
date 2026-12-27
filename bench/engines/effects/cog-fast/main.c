// Effects in cog with the sRGB numbers blended as they stand, as docs/architecture.md tells it (Graphics (gfx),
// Passes and drawing): the scene of ../cog/, but the atlas is linear, the glows' shader the game's own, every target
// RGBA8, and the bloom's last pass makes its sum linear for the screen.

#include <cog.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../clock.h"

static constexpr float width = 1920, height = 1080, tau = 6.2831853f, step = 1.0f / 60;

typedef struct motion {
    float vx, vy, angle, spin;
} motion;

static const cog_core_api *core_api;         // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

// The glows' shader: the texel times the tint, both the sRGB numbers as they stand, with none of the 9-slices, wrapping
// and clips that cog's own has and these glows do not use.
static const char glow_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/sprite\n"
    "struct Fragment {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) at: vec2f,\n"
    "    @location(1) @interpolate(flat) page: u32,\n"
    "    @location(2) @interpolate(flat) color: vec4f,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f, @location(2) uv: vec2f)\n"
    "    -> Fragment {\n"
    "    let shown = cog_sprite_frame(instance);\n"
    "    let at = vec4f((position.xy - shown.pivot) * shown.size, position.z, 1.0);\n"
    "    return Fragment(scene.projection * scene.view * cog_world(instance) * at, shown.uv.xy + uv * shown.uv.zw,\n"
    "                    shown.page, unpack4x8unorm(shown.color));\n"
    "}\n"
    "@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {\n"
    "    return textureSample(cog_atlas, cog_atlas_sampler, in.at, in.page) * in.color;\n"
    "}\n";

// The bloom's three shaders, over the sRGB numbers but for what the last one writes: the screen's target is sRGB, so it
// takes linear light.
static const char bloom_wgsl[] =
    "@group(0) @binding(0) var linear_sampler: sampler;\n"
    "@group(0) @binding(1) var source: texture_2d<f32>;\n"
    "@group(0) @binding(2) var<uniform> texel: vec4f;\n"
    "@group(0) @binding(3) var blurred: texture_2d<f32>;\n"
    "struct Fragment { @builtin(position) position: vec4f, @location(0) uv: vec2f }\n"
    "@vertex fn vs(@builtin(vertex_index) index: u32) -> Fragment {\n"
    "    let uv = vec2f(f32((index << 1u) & 2u), f32(index & 2u));\n"
    "    return Fragment(vec4f(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0), uv);\n"
    "}\n"
    "@fragment fn fs_threshold(in: Fragment) -> @location(0) vec4f {\n"
    "    return vec4f(max(textureSample(source, linear_sampler, in.uv).rgb - 0.5, vec3f()), 1.0);\n"
    "}\n"
    "@fragment fn fs_blur(in: Fragment) -> @location(0) vec4f {\n"
    "    var sum = vec4f();\n"
    "    for (var i = -8; i <= 8; i++) {\n"
    "        let weight = exp(f32(-i * i) / 32.0);\n"
    "        sum += weight * vec4f(textureSampleLevel(source, linear_sampler, in.uv + f32(i) * texel.xy, 0.0).rgb, 1.0);\n"
    "    }\n"
    "    return vec4f(sum.rgb / sum.a, 1.0);\n"
    "}\n"
    "@fragment fn fs_add(in: Fragment) -> @location(0) vec4f {\n"
    "    let sum = textureSample(source, linear_sampler, in.uv).rgb + textureSample(blurred, linear_sampler, in.uv).rgb;\n"
    "    return vec4f(select(pow((sum + 0.055) / 1.055, vec3f(2.4)), sum / 12.92, sum <= vec3f(0.04045)), 1.0);\n"
    "}\n";

static cog_gfx_sprite image;
static cog_gfx_texture drawn, halves[2];
static cog_gfx_sampler sampler;
static cog_gfx_shader bloom_shader;
static cog_gfx_pipeline threshold, blur, add;
static cog_material material;
static cog_world world;
static cog_scene scene;
static cog_component motion_component;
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
        cog_material *materials = malloc(added * sizeof *materials);
        for (uint32_t i = 0; i < added; i++) {
            float x = random_next() * width - width / 2, y = random_next() * height - height / 2;
            motion m = {.vx = random_next() * 400 - 200, .vy = random_next() * 400 - 200};
            m.angle = random_next() * tau;
            m.spin = random_next() * 6 - 3;
            float scale = 0.5f + random_next();
            cog_color tint = {.a = 255};
            tint.r = (uint8_t)(40 * random_next());
            tint.g = (uint8_t)(40 * random_next());
            tint.b = (uint8_t)(40 * random_next());
            transforms[i] = (cog_transform){{x, y, 0}, rotation(m.angle), {scale, scale, 1}};
            sprites[i] = (cog_sprite){image, {256, 256}, tint};
            motions[i] = m;
            materials[i] = material;
        }
        ecs_api->command_buffer_create_entities(buffer, added,
            (cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), scene_api->material_component(),
                              motion_component},
            (const void *[]){transforms, sprites, materials, motions}, 4, entities + count);
        free(transforms);
        free(sprites);
        free(motions);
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
        for (uint32_t i = 0; i < chunk->count; i++) {
            at[i].position.x += m[i].vx * step;
            at[i].position.y += m[i].vy * step;
            if ((at[i].position.x < -width / 2 && m[i].vx < 0) || (at[i].position.x > width / 2 && m[i].vx > 0)) m[i].vx = -m[i].vx;
            if ((at[i].position.y < -height / 2 && m[i].vy < 0) || (at[i].position.y > height / 2 && m[i].vy > 0)) m[i].vy = -m[i].vy;
            m[i].angle += m[i].spin * step;
            at[i].rotation = rotation(m[i].angle);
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

static cog_gfx_pipeline create_pipeline(const char *fragment, cog_gfx_format format) {
    return gfx_api->pipeline_create(core_api->new_resource_id(), &(cog_gfx_pipeline_desc){
        .shader = bloom_shader, .vertex = "vs", .fragment = fragment, .color[0] = format});
}

// Draws the whole of a target with a pipeline of the bloom's.
static void draw_pass(cog_gfx_texture target, cog_gfx_pipeline pipeline, cog_gfx_texture source, cog_gfx_texture blurred,
                      cog_vec4 texel) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
    gfx_api->set_pipeline(pipeline);
    COG_GFX_SET_GROUP(0, {.sampler = sampler}, {.texture = source}, {.data = COG_BYTES(texel)}, {.texture = blurred});
    gfx_api->draw(0, 3, 0, 1);
    gfx_api->pass_end();
}

static void render(void *, cog_gfx_texture target) {
    if (add.id == 0) { // the screen's format is known once its window is there
        threshold = create_pipeline("fs_threshold", COG_GFX_FORMAT_RGBA8);
        blur = create_pipeline("fs_blur", COG_GFX_FORMAT_RGBA8);
        add = create_pipeline("fs_add", gfx_api->get_screen_format());
    }
    scene_api->render_forward(scene, target); // its camera draws into drawn
    draw_pass(halves[0], threshold, drawn, drawn, (cog_vec4){});
    draw_pass(halves[1], blur, halves[0], halves[0], (cog_vec4){1.0f / 960});
    draw_pass(halves[0], blur, halves[1], halves[1], (cog_vec4){0, 1.0f / 540});
    draw_pass(target, add, drawn, halves[0], (cog_vec4){});
}

static cog_gfx_texture create_target(cog_size size) {
    return gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
        .format = COG_GFX_FORMAT_RGBA8, .size = size, .render_target = true});
}

static void load_atlas(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    gfx_api->atlas_create_image(res, file, &(cog_gfx_atlas_image_desc){.linear = true});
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

    platform_api->set_window_title("effects");
    platform_api->set_window_size((cog_size){1920, 1080});
    gfx_api->set_vsync(false);
    platform_api->set_update_rate(100000, 1.0f / 100000); // one update for each frame drawn
    core_api->loader_register("glow.png", COG_LOADER_READ_FILE, load_atlas, nullptr);
    image = gfx_api->atlas_add_region(core_api->new_resource_id(), gfx_api->atlas_get("glow.png"),
                                      (cog_rect){0, 0, 256, 256}, nullptr);
    drawn = create_target((cog_size){1920, 1080});
    halves[0] = create_target((cog_size){960, 540});
    halves[1] = create_target((cog_size){960, 540});
    sampler = gfx_api->sampler_create(core_api->new_resource_id(),
        &(cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_LINEAR, .address = COG_GFX_ADDRESS_CLAMP});
    bloom_shader = gfx_api->shader_create(core_api->new_resource_id(), bloom_wgsl, nullptr, 0);

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    motion_component = ecs_api->component_register("motion", sizeof(motion));
    material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_create(core_api->new_resource_id(), glow_wgsl, nullptr, 0),
        .blend = COG_GFX_BLEND_ADD,
        .no_depth_write = true,
    });
    moving = ecs_api->query_create(world, (cog_term[]){{scene_api->transform_component(), 0}, {motion_component, 0}}, 2);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = height, .target = drawn,
                         .clear_color = {0, 0, 0, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->camera_component()},
                                            (const void *[]){&camera}, 1, nullptr);
    ecs_api->world_submit(world, buffer);
    platform_api->on_update(update, nullptr);
    platform_api->on_render(render, nullptr);
    cog_run();
    return 0;
}
