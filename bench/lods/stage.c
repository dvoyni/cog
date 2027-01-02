// The scenes of the benchmark, and what draws them (bench.h): a camera's view in colour, as scene's forward pipeline
// has it, and before it three of the sun's in depth alone, which hold 6, 25 and 100% of how far things stand, each at
// the levels of that camera, and which nothing reads. cog's own shadows are timed by bench/shadows/, which has these
// scenes drawn by scene's pipeline instead.

#include "bench.h"

#include <math.h>
#include <stddef.h>

const level_settings default_settings = {.fade = .2f, .detail = 1, .smallest_size = 1,
                                   .shadow_choice = COG_SCENE_LEVEL_FADING};

static const stage *drawn; // NULL = nothing
static void (*draw_stage)(const stage *shown, cog_gfx_texture target);
static cog_scene_level_choice shadow_choice;
static bool is_read_asked;
static cog_gfx_readback read_back;
static cog_gfx_texture depth, shadow_maps[3];
static double scene_seconds;

static cog_gfx_texture create_depth(cog_size size) {
    return gfx_api->texture_create(core_api->new_resource_id(),
                                   &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F, .size = size,
                                                           .render_target = true});
}

static void draw_depth_views(void) {
    const cog_scene_detail detail =
        scene_api->camera_get_detail(drawn->scene, drawn->camera, gfx_api->target_size());
    const float ends[4] = {0, drawn->range * .06f, drawn->range * .25f, drawn->range};
    for (int i = 0; i < 3; i++) {
        const float radius = ends[i + 1] * .85f;
        const cog_vec3 middle = {0, 0, -(ends[i] + ends[i + 1]) / 2};
        const cog_vec3 away = cog_vec3_scale(cog_vec3_normalize((cog_vec3){.45f, .75f, .35f}), radius + 40);
        scene_api->draw(drawn->scene,
                        &(cog_scene_pass){.name = "depth",
                                          .view = cog_mat4_look_at(cog_vec3_add(middle, away), middle,
                                                                   (cog_vec3){0, 1, 0}),
                                          .projection = cog_mat4_ortho(-radius, radius, -radius, radius, 0,
                                                                       2 * radius + 80),
                                          .detail = detail,
                                          .level_choice = shadow_choice,
                                          .targets.depth = {.texture = shadow_maps[i], .clear = {1, 0, 0, 0}}});
    }
}

void draw_with_depth_views(const stage *shown, cog_gfx_texture target) {
    if (!depth.id) {
        depth = create_depth((cog_size){1920, 1080});
        for (int i = 0; i < 3; i++) shadow_maps[i] = create_depth((cog_size){SHADOW_SIDE, SHADOW_SIDE});
    }
    draw_depth_views();
    scene_api->draw(shown->scene,
                    &(cog_scene_pass){.name = "color",
                                      .camera = shown->camera,
                                      .targets.color[0] = {.texture = target, .clear = {.5f, .65f, .85f, 1}},
                                      .targets.depth = {.texture = depth, .clear = {1, 0, 0, 0}}});
}

static void render(void *, cog_gfx_texture target) {
    if (drawn) {
        const double began = core_api->get_time();
        scene_api->update(drawn->scene);
        draw_stage(drawn, target);
        scene_seconds = core_api->get_time() - began;
    }
    if (!is_read_asked) return;
    is_read_asked = false;
    read_back = gfx_api->read_texture(target, &(cog_gfx_texture_region){.size = {1, 1}});
}

void start_rendering(void (*draw)(const stage *shown, cog_gfx_texture target)) {
    draw_stage = draw;
    platform_api->on_render(render, NULL);
}

void show(const stage *shown, const level_settings *set) {
    drawn = shown;
    if (!set) return;
    cog_detail_settings settings = scene_api->get_detail_settings();
    settings.fade = set->fade;
    settings.detail = set->detail;
    settings.smallest_size = set->smallest_size;
    scene_api->set_detail_settings(&settings);
    shadow_choice = set->shadow_choice;
    scene_is_sorted_by_mesh = set->is_sorted_by_mesh;
}

double get_scene_seconds(void) {
    return scene_seconds;
}

void run_frame(void) {
    platform_api->test_step();
}

void run_last_frame(void) {
    is_read_asked = true;
    run_frame();
    const stage *shown = drawn;
    drawn = NULL;
    while (gfx_api->readback_poll(read_back) == COG_GFX_READBACK_PENDING) run_frame();
    gfx_api->readback_close(read_back);
    drawn = shown;
}

// ---- what stands in them

static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

static cog_entity record_entity(cog_command_buffer buffer, const cog_component *components, const void *const *values,
                                uint32_t count) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &entity);
    return entity;
}

cog_entity put_entity(cog_world world, const cog_component *components, const void *const *values, uint32_t count) {
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_entity entity = record_entity(buffer, components, values, count);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return entity;
}

stage open_empty(float range, cog_vec3 eye, float tilt) {
    const cog_world world = ecs_api->world_create();
    stage opened = {world, scene_api->create(world), .range = range};
    const cog_transform place = {eye, cog_quat_from_euler(tilt, 0, 0), {1, 1, 1}};
    const cog_camera camera = {.projection = COG_CAMERA_PERSPECTIVE, .near_plane = .2f, .far_plane = range * 2};
    opened.camera = put_entity(world, (cog_component[]){scene_api->transform_component(),
                                                        scene_api->camera_component()},
                               (const void *[]){&place, &camera}, 2);
    const cog_transform sun_place = {.rotation = cog_quat_from_euler(-.87f, .9f, 0), .scale = {1, 1, 1}};
    const cog_light sun = {.type = COG_LIGHT_DIRECTIONAL, .intensity = 2.6f};
    opened.sun = put_entity(world, (cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                            (const void *[]){&sun_place, &sun}, 2);
    scene_api->set_ambient_light(opened.scene, (cog_vec3){.25f, .28f, .33f});
    return opened;
}

void close_stage(const stage *closed) {
    scene_api->destroy(closed->scene);
    ecs_api->world_destroy(closed->world);
}

static void put_ground(const stage *under) {
    static cog_mesh ground;
    if (!ground.id) {
        static const float corners[4][8] = {{-1, 0, -1, 0, 1, 0, 0, 0}, {1, 0, -1, 0, 1, 0, 9, 0},
                                            {-1, 0, 1, 0, 1, 0, 0, 9}, {1, 0, 1, 0, 1, 0, 9, 9}};
        static const uint32_t faces[] = {0, 2, 1, 1, 2, 3};
        ground = scene_api->mesh_create(
            core_api->new_resource_id(),
            (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X2}},
            COG_BYTES(corners), COG_BYTES(faces));
    }
    const cog_transform place = {{0}, {0, 0, 0, 1}, {under->range * 2, 1, under->range * 2}};
    put_entity(under->world, (cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               scene_api->material_component()},
               (const void *[]){&place, &ground, &material}, 3);
}

// Where a thing stands: in a wedge of 100 degrees before the camera, from least to range away, as many to each square
// metre near as far.
static cog_transform choose_place(cog_rng *rng, float least, float range, float scale) {
    const float far = sqrtf(least * least + core_api->rng_float(rng) * (range * range - least * least));
    const float turn = (core_api->rng_float(rng) - .5f) * 1.745f;
    const cog_quat rotation = cog_quat_from_euler(0, core_api->rng_float(rng) * 6.2831853f, 0);
    return (cog_transform){{far * sinf(turn), 0, -far * cosf(turn)}, rotation, {scale, scale, scale}};
}

// The component that has an entity show shown of a model, and in *value what it holds.
static cog_component get_mesh_component(const model *of, showing shown, const void **value) {
    *value = shown == SHOWING_WHOLE    ? (const void *)&of->whole
             : shown == SHOWING_LEVELS ? &of->lods
             : shown == SHOWING_ALIKE  ? &of->alike
                                       : &of->separate;
    return shown == SHOWING_WHOLE ? scene_api->mesh_component() : scene_api->mesh_lods_component();
}

stage open_field(uint32_t count, float range, showing shown) {
    return open_mixed_field(count, range, .2f, shown);
}

stage open_mixed_field(uint32_t count, float range, float dense_share, showing shown) {
    create_props();
    const stage opened = open_empty(range, (cog_vec3){0, 6, 0}, -.06f);
    put_ground(&opened);
    cog_rng rng = core_api->rng_seed(2474);
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(opened.world);
    for (uint32_t i = 0; i < count; i++) {
        const bool is_dense = core_api->rng_float(&rng) < dense_share;
        const float chosen = core_api->rng_float(&rng);
        const model *of = is_dense ? &props[PACK_MODEL_COUNT + (uint32_t)(chosen * DENSE_MODEL_COUNT)]
                                   : &props[(uint32_t)(chosen * PACK_MODEL_COUNT)];
        // From 0.6 to 8 m large, small ones as common as large ones by ratio.
        const float size = .6f * powf(8 / .6f, core_api->rng_float(&rng));
        cog_transform place = choose_place(&rng, 4, range, size / of->diagonal);
        place.position.y = -of->bottom * place.scale.y;
        const void *mesh;
        const cog_component components[] = {get_mesh_component(of, shown, &mesh), scene_api->transform_component(),
                                            scene_api->material_component()};
        record_entity(buffer, components, (const void *[]){mesh, &place, &material}, 3);
    }
    ecs_api->world_submit(opened.world, buffer);
    ecs_api->world_drain_buffers(opened.world);
    return opened;
}

stage open_crowd(uint32_t count, float range, showing shown) {
    const stage opened = open_empty(range, (cog_vec3){0, 4, 0}, -.1f);
    put_ground(&opened);
    cog_rng rng = core_api->rng_seed(11);
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(opened.world);
    for (uint32_t i = 0; i < count; i++) {
        const cog_transform place = choose_place(&rng, 3, range, 1);
        const cog_motion_state state = {.motions = {{.motion = poses[i / CHARACTER_MODEL_COUNT % POSE_COUNT],
                                                     .end = COG_MOTION_HOLD, .weight = 1, .speed = 1}}};
        const cog_component body[] = {scene_api->transform_component(), scene_api->node_component(),
                                      mesh_anim_api->skeleton_component(), mesh_anim_api->motion_state_component()};
        const cog_node below = {
            .parent = record_entity(buffer, body, (const void *[]){&place, &(cog_node){0}, &skeleton, &state}, 4)};
        const void *mesh;
        const cog_component part[] = {get_mesh_component(&characters[i % CHARACTER_MODEL_COUNT], shown, &mesh),
                                      scene_api->transform_component(), scene_api->node_component(),
                                      scene_api->material_component(), mesh_anim_api->skin_component()};
        record_entity(buffer, part, (const void *[]){mesh, &unmoved, &below, &material, &skin}, 5);
    }
    ecs_api->world_submit(opened.world, buffer);
    ecs_api->world_drain_buffers(opened.world);
    return opened;
}
