// TEMPORARY scratch tests for #1618 on the web, removed before commit.

#include "gfx/gfx.h"
#include "gfx/served.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if defined(__wasm__)

static cog_resource_state settle_shader(cog_gfx_shader shader) {
    while (cog_gfx_shader_get_state(shader) == COG_RESOURCE_PENDING) cog_test_step();
    return cog_gfx_shader_get_state(shader);
}

static cog_resource_state settle_pipeline(cog_gfx_pipeline p) {
    while (cog_gfx_pipeline_get_state(p) == COG_RESOURCE_PENDING) cog_test_step();
    return cog_gfx_pipeline_get_state(p);
}

static const char broken[] = "fn fine() -> f32 {\n"
                             "    return 1.0;\n"
                             "}\n"
                             "\n"
                             "\n"
                             "\n"
                             "fn broken() -> f32 { return undefined_value; }\n";
static const char including_broken[] = "#include lib/broken.wgsl\n"
                                       "@fragment fn fs() -> @location(0) vec4f { return vec4f(fine()); }\n";

static const char every[] =
    "struct Camera { view: mat4x4f, tint: vec4f }\n"
    "@group(0) @binding(0) var<uniform> camera: Camera;\n"
    "@group(0) @binding(1) var<storage, read> lights: array<vec4f>;\n"
    "@group(1) @binding(0) var picture: texture_2d<f32>;\n"
    "@group(1) @binding(1) var filtering: sampler;\n"
    "@group(1) @binding(2) var shadow: texture_depth_2d;\n"
    "@group(1) @binding(3) var compare: sampler_comparison;\n"
    "@group(2) @binding(0) var<storage, read_write> out: array<u32>;\n"
    "@group(2) @binding(1) var written: texture_storage_2d<rgba8unorm, write>;\n"
    "@vertex fn vs(@location(0) position: vec2f) -> @builtin(position) vec4f {\n"
    "    return camera.view * vec4f(position, 0, 1) + lights[0];\n"
    "}\n"
    "@fragment fn fs() -> @location(0) vec4f { return textureSample(picture, filtering, vec2f(0)) * camera.tint; }\n"
    "@compute @workgroup_size(1) fn cs() { out[0] = 1u; textureStore(written, vec2u(0), vec4f(1)); }\n";

static void checks(void) {
    serve(FILES({"lib/broken.wgsl", broken}), false);
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), including_broken, nullptr, 0);
    cog_gfx_pipeline from_bad = cog_gfx_pipeline_create(
        cog_new_resource_id(), &(cog_gfx_pipeline_desc){.shader = shader, .compute = "cs"});
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_shader(shader));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_pipeline(from_bad));

    cog_gfx_shader good = cog_gfx_shader_create(cog_new_resource_id(), every, nullptr, 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(good));
    cog_gfx_pipeline compute =
        cog_gfx_pipeline_create(cog_new_resource_id(), &(cog_gfx_pipeline_desc){.shader = good, .compute = "cs"});
    cog_gfx_pipeline depth_only = cog_gfx_pipeline_create(
        cog_new_resource_id(),
        &(cog_gfx_pipeline_desc){.shader = good,
                                 .vertex = "vs",
                                 .depth = COG_GFX_FORMAT_DEPTH32F,
                                 .color = {COG_GFX_FORMAT_RGBA8},
                                 .depth_write = true,
                                 .buffers = {{.stride = 8, .attributes = {{.format = COG_GFX_VERTEX_FLOAT32X2}}}}});
    cog_gfx_pipeline full = cog_gfx_pipeline_create(
        cog_new_resource_id(),
        &(cog_gfx_pipeline_desc){.shader = good,
                                 .vertex = "vs",
                                 .fragment = "fs",
                                 .color = {COG_GFX_FORMAT_RGBA8_SRGB},
                                 .blend = {COG_GFX_BLEND_ALPHA},
                                 .primitive = COG_GFX_TRIANGLE_STRIP,
                                 .cull = COG_GFX_CULL_BACK,
                                 .samples = 4,
                                 .buffers = {{.stride = 8, .attributes = {{.format = COG_GFX_VERTEX_FLOAT32X2}}}}});
    cog_gfx_pipeline wrong = cog_gfx_pipeline_create(
        cog_new_resource_id(),
        &(cog_gfx_pipeline_desc){.shader = good,
                                 .vertex = "vs",
                                 .fragment = "fs",
                                 .color = {COG_GFX_FORMAT_RGBA8},
                                 .buffers = {{.stride = 4, .attributes = {{.format = COG_GFX_VERTEX_UINT32}}}}});
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_pipeline(compute));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_pipeline(depth_only));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_pipeline(full));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_pipeline(wrong));
    CHECK_EQ_STR("", cog_get_last_error());
    cog_gfx_shader_destroy(good);
    cog_gfx_pipeline_destroy(full);
    for (int i = 0; i < 3; i++) cog_test_step();
}

static int body(void *) {
    checks();
    return 0;
}

TEST_CHILD(scratch_web_child) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body, nullptr));
}

TEST(scratch_web_shaders_and_pipelines) {
    struct test_child child;
    SPAWN(scratch_web_child, &child);
    printf("---- child output:\n%s----\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

#endif
