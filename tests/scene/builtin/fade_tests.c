// The pixels of two levels of detail while one fades into the other (api.md, scene and Resources; architecture.md,
// Scene, Levels of detail), in a child stepping an offscreen cog_test_run: through lit, unlit and a shader of the
// game's own, opaque and blended, with one of them moved by a joint, at three places of the zone, with multisampling
// and without: each pixel is one level's, whole, none is neither's or both's, and the simpler one has its share.

#include "cog.h"
#include "offscreen.h"
#include "run.h"
#include "test.h"

// Its instance component's colour, green or else red, moved by its entity's first joint.
static const char own_wgsl[] =
    "#include cog:wgsl/fade\n"
    "#include cog:wgsl/skin\n"
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) i: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"
    "    let world = cog_world(i) * cog_skin(i, vec4u(0u), vec4f(1.0, 0.0, 0.0, 0.0));\n"
    "    return Out(scene.projection * scene.view * world * vec4f(p, 1.0), i);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    cog_fade(in.i, in.position.xy);\n"
    "//#if IS_GREEN\n"
    "    return instances[cog_slot(in.i)] * vec4f(0.0, 1.0, 0.0, 1.0);\n"
    "//#else\n"
    "    return instances[cog_slot(in.i)] * vec4f(1.0, 0.0, 0.0, 1.0);\n"
    "//#endif\n"
    "}\n";

static cog_entity moved;

// Moves moved's mesh half its width to the right, as told for its first row alone.
static void give_joint(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        if (!same_entity(draw->entities[i], moved)) continue;
        if (draw->first_joints[i]) return;
        *scene_api->joint_matrices_add(draw->scene, 1, &draw->first_joints[i]) =
            (cog_joint_matrix){{{1, 0, 0, .5f}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
        return;
    }
}

// The textures the camera draws into, resolved into the target where they are multisampled.
static cog_gfx_texture colors, depth;

static void render_into(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    scene_api->draw(scene, &(cog_scene_pass){
                               .name = "color",
                               .camera = scene_camera,
                               .targets.color[0] = {.texture = colors.id ? colors : target,
                                                    .resolve = colors.id ? target : (cog_gfx_texture){},
                                                    .clear = {0, 0, 0, 1}},
                               .targets.depth = {.texture = depth, .clear = {1}},
                           });
    probe_read(target);
}

static cog_gfx_texture make_target(cog_gfx_format format, uint32_t samples) {
    return gfx_api->texture_create(core_api->new_resource_id(),
                                   &(cog_gfx_texture_desc){.format = format,
                                                           .size = {target_width, target_height},
                                                           .samples = samples,
                                                           .render_target = true});
}

static cog_material make_material(cog_gfx_shader shader, cog_gfx_blend blend, const char *color_var, bool is_green,
                                  cog_component instance) {
    const float black[4] = {0, 0, 0, 1}, color[4] = {!is_green, is_green, 0, 1};
    const cog_material_var vars[] = {{"base_color", black, 4},
                                     {color_var, color, strcmp(color_var, "emissive") ? 4 : 3}};
    const char *feature = "IS_GREEN";
    return scene_api->material_create(core_api->new_resource_id(),
                                      &(cog_material_desc){.shader = shader,
                                                           .blend = blend,
                                                           .no_depth_write = blend != COG_GFX_BLEND_NONE,
                                                           .instance_component = instance,
                                                           .vars = instance ? nullptr : vars,
                                                           .var_count = instance ? 0 : 2,
                                                           .features = &feature,
                                                           .feature_count = instance && is_green});
}

// Where each of the three stands, and how far its simpler level has come.
static const float places[3] = {-210, 0, 210}, comes[3] = {.25f, .5f, .9f};

// A tilted square 120 pixels wide, its edges through pixels: in red, and in green where it has come so far.
static cog_entity make_fading(int place, cog_gfx_shader shader, cog_gfx_blend blend, const char *color_var,
                              cog_component instance) {
    const float diagonal = 120 * 1.41421356f;
    const cog_mesh square = scene_api->mesh_get("cog:meshes/quad");
    const cog_mesh_lod levels[] = {{square}, {square, diagonal / (1 - .2f * comes[place])}};
    const cog_mesh_lods meshes = scene_api->mesh_lods_create(core_api->new_resource_id(), levels, 2);
    const cog_material colored[] = {make_material(shader, blend, color_var, false, instance),
                                    make_material(shader, blend, color_var, true, instance)};
    const cog_material_lods materials = scene_api->material_lods_create(core_api->new_resource_id(), colored, 2);
    // The one moved by a joint ends about its place.
    const float x = places[place] + (instance ? -60 : 0) + .3f;
    const cog_transform transform = {{x, .4f, 0}, cog_quat_from_euler(0, 0, .3f), {120, 120, 1}};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_lods_component(),
                                               scene_api->material_lods_component()},
                       (const void *const[]){&transform, &meshes, &materials}, 3);
}

// Checks that each pixel of fading is green as in whole, or as much red in its place, and how many are green.
static void check_shares(const uint8_t *fading, const uint8_t *whole) {
    uint32_t greens[3] = {}, counts[3] = {};
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 0; x < target_width; x++) {
            const uint8_t *is = pixel_in(fading, x, y), *wanted = pixel_in(whole, x, y);
            const bool is_green = is[1] > is[2];
            CHECK_EQ_UINT(0, is[0]);
            CHECK_EQ_UINT(0, is[is_green ? 2 : 1]);
            CHECK(abs(is[is_green ? 1 : 2] - wanted[1]) <= 1);
            if (wanted[1] < 250) continue;
            const int place = x * 3 / target_width;
            counts[place]++;
            greens[place] += is_green;
        }
    for (int i = 0; i < 3; i++) {
        CHECK(counts[i] > 120 * 120 * 9 / 10);
        CHECK_EQ_FLOAT(comes[i], (float)greens[i] / (float)counts[i], .02f);
    }
}

static void fading(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_gfx_shader own = gfx_api->shader_create(core_api->new_resource_id(), own_wgsl, nullptr, 0);
    const cog_component color = sized_component(16);
    moved = make_fading(0, own, COG_GFX_BLEND_ADD, "", color);
    put(scene_world, moved, color, (float[4]){1, 1, 1, 1});
    make_fading(1, gfx_api->shader_get("cog:shaders/unlit"), COG_GFX_BLEND_ADD, "base_color", 0);
    make_fading(2, gfx_api->shader_get("cog:shaders/lit"), COG_GFX_BLEND_NONE, "emissive", 0);
    for (uint32_t samples = 1; samples <= 4; samples += 3) {
        colors = samples > 1 ? make_target(COG_GFX_FORMAT_BGRA8_SRGB, samples) : (cog_gfx_texture){};
        depth = make_target(COG_GFX_FORMAT_DEPTH32F, samples);
        static uint8_t pictures[2][target_width * target_height * 4];
        for (int is_fading = 0; is_fading < 2; is_fading++) {
            scene_api->set_detail_fade(is_fading ? .2f : 0);
            CHECK(settle_shader(own) && settle_shader(gfx_api->shader_get("cog:shaders/lit")) &&
                  settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
            CHECK(read_whole_target(pictures[is_fading]));
        }
        check_shares(pictures[1], pictures[0]);
    }
}

BODY(fading)

TEST_CHILD(fades_between_levels) {
    test_register_builtins();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, give_joint, nullptr);
    test_get_apis();
    platform_api->on_render(render_into, nullptr);
    run_offscreen(body_fading);
}

TEST(each_pixel_is_one_levels_while_it_fades_into_the_next_by_its_share_in_every_shader_and_multisampled) {
    struct test_child child;
    SPAWN(fades_between_levels, &child);
    check_child(&child);
}
