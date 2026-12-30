// Materials (api.md, scene and Resources; architecture.md, Scene, Materials, and Resources): the render state kept, the
// embedded default material, and creates and bindings refused, in this process; then, each in a child stepping an
// offscreen cog_test_run, bindings set by name before the shader is ready drawing once it is, a name the shader does
// not declare logged once then, a material made in a background job item, one whose shader failed, managed materials
// loaded, unloaded and bound while their id loads, a texture still loading, one that fails and is loaded again, and the
// default material, all read back at probe pixels, and an error in WGSL scene embeds logged at its source's line.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- the render state, with no device

TEST(a_material_keeps_its_render_state_with_a_default_depth_comparison_read_as_less) {
    cog_component tint = sized_component(32);
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    cog_material material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
                                                                            .shader = unlit,
                                                                            .blend = COG_GFX_BLEND_ADD,
                                                                            .cull = COG_GFX_CULL_BACK,
                                                                            .no_depth_write = true,
                                                                            .instance_component = tint,
                                                                        });
    cog_material_desc desc;
    CHECK(scene_material_desc(material, &desc, "test"));
    CHECK_EQ_UINT(unlit.id, desc.shader.id);
    CHECK_EQ_INT(COG_GFX_BLEND_ADD, desc.blend);
    CHECK_EQ_INT(COG_GFX_CULL_BACK, desc.cull);
    CHECK_EQ_INT(COG_GFX_COMPARE_LESS, desc.depth_compare);
    CHECK(desc.no_depth_write);
    CHECK_EQ_UINT(tint, desc.instance_component);
    cog_material always = scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = unlit, .blend = COG_GFX_BLEND_MULTIPLY, .depth_compare = COG_GFX_COMPARE_ALWAYS});
    CHECK(scene_material_desc(always, &desc, "test"));
    CHECK_EQ_INT(COG_GFX_BLEND_MULTIPLY, desc.blend);
    CHECK_EQ_INT(COG_GFX_COMPARE_ALWAYS, desc.depth_compare);
    CHECK(!desc.no_depth_write);
    CHECK(!scene_material_desc((cog_material){}, &desc, "test"));
    scene_api->material_destroy(material);
    scene_api->material_destroy(always);
}

// ---- the default material

TEST(the_default_material_and_the_lit_shader_are_there_with_nothing_loaded) {
    cog_material material = scene_api->material_get("cog:materials/default");
    CHECK(material.id != 0);
    CHECK_EQ_UINT(material.id, scene_api->material_get("cog:materials/default").id);
    CHECK(gfx_api->shader_get("cog:shaders/lit").id != 0);
    cog_material_desc desc;
    CHECK(scene_material_desc(material, &desc, "test"));
    CHECK_EQ_UINT(gfx_api->shader_get("cog:shaders/lit").id, desc.shader.id);
    CHECK_EQ_INT(COG_GFX_BLEND_NONE, desc.blend);
}

// ---- creates and bindings refused

TEST(a_material_from_a_stale_shader_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->material_create: resource 0x");
    cog_gfx_shader stale = gfx_api->shader_create(core_api->new_resource_id(), "", nullptr, 0);
    gfx_api->shader_destroy(stale);
    CHECK_EQ_UINT(0, scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = stale}).id);
    CHECK(strstr(core_api->get_last_error(), "scene_api->material_create: resource 0x"));
    CHECK(strstr(core_api->get_last_error(), " is stale"));
}

TEST(a_material_naming_an_unregistered_or_empty_instance_component_is_0_and_sets_the_last_error) {
    // scene asks ecs for the component's size, which fails too, naming its own call.
    EXPECT_ERROR("ecs_api->component_info: component 4096 is not registered");
    EXPECT_ERROR("scene_api->material_create: desc->instance_component 4096 is not a registered component of some size");
    EXPECT_ERROR("scene_api->material_create: desc->instance_component");
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    CHECK_EQ_UINT(0, scene_api->material_create(core_api->new_resource_id(),
                                         &(cog_material_desc){.shader = unlit, .instance_component = 4096})
                         .id);
    static cog_component tag;
    if (!tag) tag = ecs_api->component_register("material_tests:tag", 0);
    CHECK_EQ_UINT(0, scene_api->material_create(core_api->new_resource_id(),
                                         &(cog_material_desc){.shader = unlit, .instance_component = tag})
                         .id);
    CHECK(strstr(core_api->get_last_error(), "is not a registered component of some size"));
}

TEST(a_material_with_an_alpha_cutoff_below_0_or_not_finite_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->material_create: desc->alpha_cutoff is below 0 or not finite");
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const float wrong[] = {-0.5f, NAN, INFINITY};
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_UINT(0, scene_api->material_create(core_api->new_resource_id(),
                                             &(cog_material_desc){.shader = unlit, .alpha_cutoff = wrong[i]})
                             .id);
        CHECK(strstr(core_api->get_last_error(), "desc->alpha_cutoff is below 0 or not finite"));
    }
}

TEST(a_material_with_a_feature_that_is_no_name_or_name_and_value_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->material_create: desc->features");
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const char *const wrong[] = {nullptr, "", "=12", "GRAIN=", "GRAIN=1\n2"};
    for (int i = 0; i < 5; i++) {
        const char *const features[] = {"SCRATCHES", wrong[i]};
        CHECK_EQ_UINT(0, scene_api->material_create(
                             core_api->new_resource_id(),
                             &(cog_material_desc){.shader = unlit, .features = features, .feature_count = 2})
                             .id);
        CHECK(strstr(core_api->get_last_error(), "desc->features[1] is no \"NAME\" or \"NAME=VALUE\""));
    }
    CHECK_EQ_UINT(0, scene_api->material_create(core_api->new_resource_id(),
                                                &(cog_material_desc){.shader = unlit, .feature_count = 1})
                         .id);
    CHECK(strstr(core_api->get_last_error(), "desc->features is NULL with a count of 1"));
}

TEST(a_material_with_a_texture_or_a_sampler_that_sets_nothing_is_0_and_sets_the_last_error) {
    const cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material_desc wrong[] = {
        {.shader = unlit, .texture_count = 1},
        {.shader = unlit, .textures = &(cog_material_texture){.name = "base_color_texture"}, .texture_count = 1},
        {.shader = unlit, .samplers = &(cog_material_sampler){.sampler = {1}}, .sampler_count = 1},
    };
    static const char *const errors[] = {
        "scene_api->material_create: desc->textures is NULL with a count of 1",
        "scene_api->material_create: desc->textures[0]: its handle is 0",
        "scene_api->material_create: desc->samplers[0]: name is NULL",
    };
    for (int i = 0; i < 3; i++) {
        EXPECT_ERROR(errors[i]);
        CHECK_EQ_UINT(0, scene_api->material_create(core_api->new_resource_id(), &wrong[i]).id);
        CHECK_EQ_STR(errors[i], core_api->get_last_error());
    }
}

TEST(a_binding_with_a_null_name_or_a_bind_setting_none_or_several_members_does_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->material_set_binding: name is NULL");
    EXPECT_ERROR("scene_api->material_set_binding: bind sets none of buffer, texture, sampler and data");
    EXPECT_ERROR("scene_api->material_set_binding: bind sets more than one of buffer, texture, sampler and data");
    EXPECT_ERROR("scene_api->material_set_binding: bind.data.ptr is NULL with a size");
    cog_material material = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
    const float color[4] = {1, 0, 0, 1};
    scene_api->material_set_binding(material, nullptr, (cog_gfx_bind){.data = COG_BYTES(color)});
    CHECK_EQ_STR("scene_api->material_set_binding: name is NULL", core_api->get_last_error());
    scene_api->material_set_binding(material, "tint", (cog_gfx_bind){});
    CHECK_EQ_STR("scene_api->material_set_binding: bind sets none of buffer, texture, sampler and data",
                 core_api->get_last_error());
    scene_api->material_set_binding(material, "tint",
                             (cog_gfx_bind){.texture = {core_api->new_resource_id().id}, .data = COG_BYTES(color)});
    CHECK_EQ_STR("scene_api->material_set_binding: bind sets more than one of buffer, texture, sampler and data",
                 core_api->get_last_error());
    scene_api->material_set_binding(material, "tint", (cog_gfx_bind){.data = {nullptr, 16}});
    CHECK_EQ_STR("scene_api->material_set_binding: bind.data.ptr is NULL with a size", core_api->get_last_error());
    scene_api->material_destroy(material);
}

TEST(a_binding_on_a_stale_material_is_logged_and_on_0_ignored_silently) {
    EXPECT_ERROR("scene_api->material_set_binding: resource 0x");
    EXPECT_ERROR("scene_api->material_set_binding: name is NULL");
    cog_material stale = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
    scene_api->material_destroy(stale);
    const float color[4] = {1, 0, 0, 1};
    // The last error stays the one before.
    scene_api->material_set_binding(stale, nullptr, (cog_gfx_bind){.data = COG_BYTES(color)});
    scene_api->material_set_binding((cog_material){}, "tint", (cog_gfx_bind){.data = COG_BYTES(color)});
    CHECK_EQ_STR("scene_api->material_set_binding: name is NULL", core_api->get_last_error());
    scene_api->material_set_binding(stale, "tint", (cog_gfx_bind){.data = COG_BYTES(color)});
    CHECK(strstr(core_api->get_last_error(), "scene_api->material_set_binding: resource 0x"));
    CHECK(strstr(core_api->get_last_error(), " is stale"));
}

// ---- drawn offscreen, read back at probe pixels

#include "offscreen.h"

// The quad's position, drawn through the forward pipeline, as every shader below draws it.
#define VERTEX                                                                                                         \
    "#include cog:wgsl/scene\n"                                                                                        \
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"                                                    \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> @builtin(position) vec4f {\n"      \
    "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"                                     \
    "}\n"

// Draws its "tint".
static const char tint_wgsl[] = VERTEX "@group(1) @binding(0) var<uniform> tint: vec4f;\n"
                                       "@fragment fn fs_color() -> @location(0) vec4f { return tint; }\n";

// Draws its "tint" times its texture, sampled, plus its storage buffer's first vec4f.
static const char four_wgsl[] = VERTEX
    "@group(1) @binding(0) var<uniform> tint: vec4f;\n"
    "@group(1) @binding(1) var<storage> extra: array<vec4f>;\n"
    "@group(1) @binding(2) var color_texture: texture_2d<f32>;\n"
    "@group(1) @binding(3) var color_sampler: sampler;\n"
    "@fragment fn fs_color() -> @location(0) vec4f {\n"
    "    return tint * textureSample(color_texture, color_sampler, vec2f(0.5)) + extra[0];\n"
    "}\n";

// Draws its texture.
static const char textured_wgsl[] = VERTEX "@group(1) @binding(0) var color_texture: texture_2d<f32>;\n"
                                           "@group(1) @binding(1) var color_sampler: sampler;\n"
                                           "@fragment fn fs_color() -> @location(0) vec4f {\n"
                                           "    return textureSample(color_texture, color_sampler, vec2f(0.5));\n"
                                           "}\n";

static const float red[4] = {1, 0, 0, 1}, green[4] = {0, 1, 0, 1};

static cog_material material_from(cog_gfx_shader shader) {
    return scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
}

// A 1 by 1 RGBA8 texture of pixel.
static cog_gfx_texture texel(cog_resource res, const uint8_t pixel[4]) {
    return gfx_api->texture_create(
        res, &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {1, 1}, .data = {pixel, 4}});
}

static cog_gfx_sampler nearest(void) {
    return gfx_api->sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_NEAREST});
}

// What the children's log sink heard: the messages holding heard.text.
static struct {
    const char *text;
    uint32_t count;
} heard;

static void hear(void *, cog_log_level, const char *message) {
    if (strstr(message, heard.text)) __atomic_add_fetch(&heard.count, 1, __ATOMIC_RELAXED);
}

// ---- a texture, a sampler, data and a storage buffer set before the shader is ready, then data replaced

static void binding_before_ready(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), four_wgsl, nullptr, 0);
    cog_material material = material_from(shader);
    square((cog_entity){}, 0, 0, material);
    // Yellow times red is red, and blue added makes magenta.
    const float blue[4] = {0, 0, 1, 0};
    scene_api->material_set_binding(material, "tint", (cog_gfx_bind){.data = COG_BYTES(red)});
    scene_api->material_set_binding(material, "color_texture",
                             (cog_gfx_bind){.texture = texel(core_api->new_resource_id(), (uint8_t[]){255, 255, 0, 255})});
    scene_api->material_set_binding(material, "color_sampler", (cog_gfx_bind){.sampler = nearest()});
    scene_api->material_set_binding(material, "extra",
                             (cog_gfx_bind){.buffer = gfx_api->buffer_create(core_api->new_resource_id(),
                                                                             COG_GFX_BUFFER_STORAGE, COG_BYTES(blue))});
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(shader));
    CHECK(settle_shader(shader));
    PROBE({AT(0, 0), MAGENTA}, {AT(60, 0), BLUE});
    // Setting a name again replaces its binding: yellow times green is green, and blue added makes cyan.
    scene_api->material_set_binding(material, "tint", (cog_gfx_bind){.data = COG_BYTES(green)});
    PROBE({AT(0, 0), CYAN}, {AT(60, 0), BLUE});
}

BODY(binding_before_ready)

TEST_CHILD(binds_before_ready) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_binding_before_ready);
}

TEST(bindings_set_by_name_before_the_shader_is_ready_draw_once_it_is_and_setting_a_name_again_replaces_it) {
    struct test_child child;
    SPAWN(binds_before_ready, &child);
    check_child(&child);
}

// ---- a name the shader does not declare in group 1, logged once when the shader is ready

static void binding_undeclared(void) {
    heard.text = "its shader declares no \"missing\" in group 1";
    core_api->on_log(hear, nullptr);
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), tint_wgsl, nullptr, 0);
    cog_material material = material_from(shader);
    square((cog_entity){}, 0, 0, material);
    scene_api->material_set_binding(material, "missing", (cog_gfx_bind){.data = COG_BYTES(green)});
    scene_api->material_set_binding(material, "tint", (cog_gfx_bind){.data = COG_BYTES(red)});
    // Not at the call: the shader is not ready yet.
    CHECK_EQ_UINT(0, __atomic_load_n(&heard.count, __ATOMIC_RELAXED));
    CHECK(settle_shader(shader));
    PROBE({AT(0, 0), RED}, {AT(60, 0), BLUE});
    CHECK_EQ_UINT(1, __atomic_load_n(&heard.count, __ATOMIC_RELAXED));
    // Set again, the name is not logged again, and the other bindings still draw.
    scene_api->material_set_binding(material, "missing", (cog_gfx_bind){.data = COG_BYTES(red)});
    PROBE({AT(0, 0), RED});
    CHECK_EQ_UINT(1, __atomic_load_n(&heard.count, __ATOMIC_RELAXED));
}

BODY(binding_undeclared)

TEST_CHILD(binds_undeclared) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_binding_undeclared);
}

TEST(a_name_the_shader_does_not_declare_in_group_1_is_logged_once_when_the_shader_is_ready_and_the_others_draw) {
    struct test_child child;
    SPAWN(binds_undeclared, &child);
    check_child(&child);
}

// ---- a material made in a background job item, and one whose shader failed

static cog_material made_in_job;

static bool make_in_job(void *shader, uint32_t) {
    made_in_job = material_from(*(cog_gfx_shader *)shader);
    scene_api->material_set_binding(made_in_job, "tint", (cog_gfx_bind){.data = COG_BYTES(green)});
    return true;
}

static void making_in_a_job(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), tint_wgsl, nullptr, 0);
    cog_job job = core_api->job_run(make_in_job, &shader, 1, COG_JOB_BACKGROUND);
    while (!core_api->job_is_done(job)) CHECK(platform_api->test_step());
    core_api->job_release(job);
    CHECK(made_in_job.id != 0);
    square((cog_entity){}, -150, 0, made_in_job);
    // A shader the device refuses.
    cog_gfx_shader broken = gfx_api->shader_create(
        core_api->new_resource_id(), VERTEX "@fragment fn fs_color() -> @location(0) vec4f { return nothing; }\n", nullptr, 0);
    cog_material failing = material_from(broken);
    square((cog_entity){}, 150, 0, failing);
    CHECK(settle_shader(shader));
    while (gfx_api->shader_get_state(broken) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->shader_get_state(broken));
    PROBE({AT(-150, 0), GREEN}, {AT(150, 0), BLUE}, {AT(0, 0), BLUE});
}

BODY(making_in_a_job)

TEST_CHILD(makes_in_a_job) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_making_in_a_job);
}

TEST(a_material_made_in_a_background_job_item_draws_once_its_shader_is_ready_and_one_whose_shader_failed_draws_nothing) {
    struct test_child child;
    SPAWN(makes_in_a_job, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "its shader failed"));
}

// ---- an error in WGSL cog embeds, whose comments its build takes out

// cog:wgsl/scene as its file has it.
static const char scene_source[] = {
#embed "../../../src/scene/builtin/wgsl/scene.wgsl"
    , 0};

// Hides WGSL's floor, so that the device refuses cog:wgsl/scene's one call of it.
static void hiding_what_an_include_calls(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), "fn floor() {}\n" VERTEX, nullptr, 0);
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->shader_get_state(shader));
}

BODY(hiding_what_an_include_calls)

TEST_CHILD(hides_what_an_include_calls) {
    test_register_builtins();
    test_get_apis();
    scene_api->material_get("cog:materials/default"); // which embeds cog:wgsl/scene
    run_offscreen(body_hiding_what_an_include_calls);
}

TEST(an_error_in_wgsl_cog_embeds_is_logged_at_the_line_of_its_source_file) {
    const char *call = strstr(scene_source, "floor(");
    CHECK(call);
    int line = 1;
    for (const char *at = scene_source; at < call; at++) line += *at == '\n';
    char place[64];
    snprintf(place, sizeof place, ": cog:wgsl/scene:%d:", line);
    struct test_child child;
    SPAWN(hides_what_an_include_calls, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, place));
}

// ---- a texture whose id still loads draws nothing and logs nothing, then draws once ready

static void load_green_texel(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    texel(res, (uint8_t[]){0, 255, 0, 255});
}

static void binding_a_loading_texture(void) {
    mount_held();
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), textured_wgsl, nullptr, 0);
    cog_material material = material_from(shader);
    scene_api->material_set_binding(material, "color_texture", (cog_gfx_bind){.texture = gfx_api->texture_get("held/green.tex")});
    scene_api->material_set_binding(material, "color_sampler", (cog_gfx_bind){.sampler = nearest()});
    square((cog_entity){}, 0, 0, material);
    CHECK(settle_shader(shader));
    PROBE({AT(0, 0), BLUE});
    CHECK(release_read());
    CHECK(settle_id("held/green.tex"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("held/green.tex"));
    PROBE({AT(0, 0), GREEN}, {AT(60, 0), BLUE});
}

BODY(binding_a_loading_texture)

TEST_CHILD(binds_a_loading_texture) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("held/*.tex", COG_LOADER_READ_FILE, load_green_texel, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_binding_a_loading_texture);
}

TEST(a_material_binding_a_texture_whose_id_still_loads_draws_nothing_and_logs_nothing_then_draws_once_it_is_ready) {
    struct test_child child;
    SPAWN(binds_a_loading_texture, &child);
    check_child(&child);
}

// ---- a texture that fails, then loads once its id is loaded again

// Fails its id at its first call, then makes a green texel.
static void load_at_second_try(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    static bool tried;
    if (tried) load_green_texel(nullptr, res, id, (cog_bytes){}, (cog_bytes){}, false);
    else core_api->resource_fail(res, "no image yet");
    tried = true;
}

static void failing_then_loading_a_texture(void) {
    static const char *const id = "held/late.tex";
    mount_held();
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit"),
                   custom = gfx_api->shader_create(core_api->new_resource_id(), textured_wgsl, nullptr, 0);
    cog_material on_unlit = material_from(unlit), on_custom = material_from(custom);
    const cog_gfx_texture late = gfx_api->texture_get(id);
    scene_api->material_set_binding(on_unlit, "base_color_texture", (cog_gfx_bind){.texture = late});
    scene_api->material_set_binding(on_custom, "color_texture", (cog_gfx_bind){.texture = late});
    scene_api->material_set_binding(on_custom, "color_sampler", (cog_gfx_bind){.sampler = nearest()});
    square((cog_entity){}, -150, 0, on_unlit);
    square((cog_entity){}, 150, 0, on_custom);
    CHECK(settle_shader(unlit) && settle_shader(custom));
    PROBE({AT(-150, 0), BLUE}, {AT(150, 0), BLUE});
    CHECK(release_read() && settle_id(id));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(late));
    PROBE({AT(-150, 0), WHITE}, {AT(150, 0), BLUE});
    core_api->resources_unload(&id, 1);
    core_api->resources_load(&id, 1);
    PROBE({AT(-150, 0), BLUE}, {AT(150, 0), BLUE});
    CHECK(release_read() && settle_id(id));
    PROBE({AT(-150, 0), GREEN}, {AT(150, 0), GREEN});
}

BODY(failing_then_loading_a_texture)

TEST_CHILD(fails_then_loads_a_texture) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("held/late.tex", COG_LOADER_READ_FILE, load_at_second_try, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_failing_then_loading_a_texture);
}

TEST(a_texture_that_failed_is_drawn_as_its_default_on_unlit_and_not_on_a_custom_shader_and_draws_itself_once_loaded) {
    struct test_child child;
    SPAWN(fails_then_loads_a_texture, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "no image yet"));
}

// ---- managed materials: in their id's handle, gone when it unloads, and bound while it loads

static void load_unlit(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_api->material_create(res, &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
}

static void load_tinted(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_api->material_create(res, &(cog_material_desc){
                                 .shader = gfx_api->shader_create(core_api->resource_id("held/tinted.mat#shader"), tint_wgsl,
                                                                  nullptr, 0)});
}

static void managing(void) {
    mount_held();
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    static const char *const white = "materials/white.mat";
    cog_material material = scene_api->material_get(white);
    CHECK(material.id != 0);
    square((cog_entity){}, -150, 0, material);
    // Then a render asks for the quad's variant of unlit, which the next draws through once it is ready.
    CHECK(settle_id(white) && platform_api->test_step() && settle_variants());
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(white));
    PROBE({AT(-150, 0), WHITE});
    core_api->resources_unload(&white, 1);
    PROBE({AT(-150, 0), BLUE});
    // Its handle is kept: a get loads it into the same one.
    CHECK_EQ_UINT(material.id, scene_api->material_get(white).id);
    CHECK(settle_id(white));
    PROBE({AT(-150, 0), WHITE});
    // A binding set while the id loads is held, then applied once the loader has made the material.
    cog_material tinted = scene_api->material_get("held/tinted.mat");
    scene_api->material_set_binding(tinted, "tint", (cog_gfx_bind){.data = COG_BYTES(green)});
    square((cog_entity){}, 150, 0, tinted);
    PROBE({AT(150, 0), BLUE});
    CHECK(release_read());
    CHECK(settle_id("held/tinted.mat"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("held/tinted.mat"));
    PROBE({AT(-150, 0), WHITE}, {AT(150, 0), GREEN});
}

BODY(managing)

TEST_CHILD(material_manages) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("materials/*.mat", 0, load_unlit, nullptr);
    core_api->loader_register("held/*.mat", COG_LOADER_READ_FILE, load_tinted, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_managing);
}

TEST(a_managed_material_is_in_its_ids_handle_goes_when_it_unloads_and_takes_the_bindings_set_while_it_loads) {
    struct test_child child;
    SPAWN(material_manages, &child);
    check_child(&child);
}

// ---- the default material

static void drawing_by_default(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    // White ambient light, which shows the default material's white base colour as it is.
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), tint_wgsl, nullptr, 0);
    cog_material material = material_from(shader);
    scene_api->material_set_binding(material, "tint", (cog_gfx_bind){.data = COG_BYTES(red)});
    cog_entity entity = square((cog_entity){}, 0, 0, (cog_material){});
    CHECK(!ecs_api->entity_read(scene_world, entity, scene_api->material_component()));
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/lit")));
    CHECK(settle_shader(shader));
    PROBE({AT(0, 0), WHITE}, {AT(60, 0), BLUE});
    put(scene_world, entity, scene_api->material_component(), &material);
    PROBE({AT(0, 0), RED});
    put(scene_world, entity, scene_api->material_component(), nullptr);
    CHECK(!ecs_api->entity_read(scene_world, entity, scene_api->material_component()));
    PROBE({AT(0, 0), WHITE});
}

BODY(drawing_by_default)

TEST_CHILD(draws_by_default) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_by_default);
}

TEST(an_entity_with_a_mesh_and_no_material_draws_through_the_default_material_and_removing_it_returns_it_there) {
    struct test_child child;
    SPAWN(draws_by_default, &child);
    check_child(&child);
}
