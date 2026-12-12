// Shaders (api.md, Shaders; architecture.md, Graphics, Shaders and pipelines): the calls refused and handle 0
// ignored, in this process; then, each in a child stepping an offscreen cog_test_run, shaders compiled at the step
// after their create, their bind group layouts, cog: includes, and WGSL the device rejects.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

TEST(a_shader_created_with_null_wgsl_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("cog_gfx_shader_create: wgsl is NULL");
    CHECK_EQ_UINT(0, cog_gfx_shader_create(cog_new_resource_id(), nullptr, nullptr, 0).id);
    CHECK_EQ_STR("cog_gfx_shader_create: wgsl is NULL", cog_get_last_error());
}

TEST(state_and_destroy_ignore_handle_0) {
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_shader_get_state((cog_gfx_shader){}));
    cog_gfx_shader_destroy((cog_gfx_shader){});
    CHECK_EQ_PTR(nullptr, cog_gfx_shader_reflection((cog_gfx_shader){}));
}

TEST(a_shader_reads_pending_until_compiled_and_failed_once_destroyed) {
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), "@fragment fn fs() {}\n", nullptr, 0);
    CHECK(shader.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_shader_get_state(shader));
    CHECK_EQ_PTR(nullptr, cog_gfx_shader_reflection(shader));
    cog_gfx_shader_destroy(shader);
    EXPECT_ERROR("is stale");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_shader_get_state(shader));
}

#if TARGET_OS_OSX

#include "gfx/native/native.h"

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Runs body offscreen, failing the child if cog_test_run does.
static void run_offscreen(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body, nullptr));
}

// ---- created from a job, ready after one step

static const char textured[] = "struct Camera { view: mat4x4f, tint: vec4f }\n"
                               "struct Lights { count: u32, colors: array<vec4f> }\n"
                               "@group(0) @binding(0) var<uniform> camera: Camera;\n"
                               "@group(0) @binding(1) var<storage, read> lights: Lights;\n"
                               "@group(1) @binding(0) var picture: texture_2d<f32>;\n"
                               "@group(1) @binding(1) var layers: texture_2d_array<f32>;\n"
                               "@group(1) @binding(2) var filtering: sampler;\n"
                               "struct In { @location(0) position: vec3f, @location(1) uv: vec2f }\n"
                               "struct Out { @builtin(position) position: vec4f, @location(0) uv: vec2f }\n"
                               "@vertex fn vs(v: In) -> Out {\n"
                               "    return Out(camera.view * vec4f(v.position, 1) + lights.colors[0], v.uv);\n"
                               "}\n"
                               "@fragment fn fs(in: Out) -> @location(0) vec4f {\n"
                               "    let flat = textureSample(picture, filtering, in.uv);\n"
                               "    let layered = textureSample(layers, filtering, in.uv, 1);\n"
                               "    return (flat + layered) * camera.tint;\n"
                               "}\n";

static cog_gfx_shader from_job;

static bool create_in_job(void *, uint32_t) {
    from_job = cog_gfx_shader_create(cog_new_resource_id(), textured, nullptr, 0);
    return true;
}

static void creating_from_a_job(void) {
    cog_job job = cog_job_run(create_in_job, nullptr, 1, COG_JOB_HIGH);
    cog_job_wait(job);
    cog_job_release(job);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_shader_get_state(from_job));
    cog_test_step();
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_shader_get_state(from_job));
    const cog_wgsl_binding *found = cog_wgsl_find_binding(cog_gfx_shader_reflection(from_job), "filtering");
    CHECK(found);
    CHECK_EQ_UINT(1, found->group);
    CHECK_EQ_UINT(2, found->binding);
    CHECK_EQ_INT(COG_WGSL_SAMPLER, found->kind);
    cog_gfx_shader_destroy(from_job);
    cog_test_step();
}

BODY(creating_from_a_job)

TEST_CHILD(creates_a_shader_from_a_job) {
    run_offscreen(body_creating_from_a_job);
}

TEST(a_shader_created_from_a_job_reads_pending_then_ready_after_one_step_its_bindings_found_by_name) {
    struct test_child child;
    SPAWN(creates_a_shader_from_a_job, &child);
    check_child(&child);
}

// ---- bind group layouts

// The layout entry of r's binding named name, checked to be at binding and visible to every stage.
static WGPUBindGroupLayoutEntry entry_of(const cog_wgsl_reflection *r, const char *name, uint32_t binding) {
    WGPUBindGroupLayoutEntry entry = cog_gfx_layout_entry(cog_wgsl_find_binding(r, name));
    test_check(entry.binding == binding, __FILE__, __LINE__, name);
    test_check(entry.visibility == (WGPUShaderStage_Vertex | WGPUShaderStage_Fragment | WGPUShaderStage_Compute),
               __FILE__, __LINE__, name);
    return entry;
}

// The pipeline's error scope: whether the device refused it, its message printed.
static void pipeline_scope_popped(WGPUPopErrorScopeStatus, WGPUErrorType type, WGPUStringView message, void *refused,
                                  void *) {
    *(bool *)refused = type != WGPUErrorType_NoError;
    if (*(bool *)refused) printf("the pipeline is refused: %.*s\n", (int)message.length, message.data);
}

// Makes a render pipeline from the shader's module and pipeline layout, false with the device's message printed if
// the device refuses it: so the layouts hold the entries the module's declarations need.
static bool device_accepts_a_pipeline(const cog_gfx_shader_gpu *gpu) {
    WGPUDevice device = cog_gfx_device();
    WGPUVertexAttribute attributes[] = {{.format = WGPUVertexFormat_Float32x3, .shaderLocation = 0},
                                        {.format = WGPUVertexFormat_Float32x2, .offset = 12, .shaderLocation = 1}};
    WGPUVertexBufferLayout buffer = {
        .stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 20, .attributeCount = 2, .attributes = attributes};
    WGPUColorTargetState target = {.format = WGPUTextureFormat_BGRA8UnormSrgb, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fragment = {
        .module = gpu->module, .entryPoint = {"fs", WGPU_STRLEN}, .targetCount = 1, .targets = &target};
    wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(
        device, &(WGPURenderPipelineDescriptor){
                    .layout = gpu->layout,
                    .vertex = {.module = gpu->module,
                               .entryPoint = {"vs", WGPU_STRLEN},
                               .bufferCount = 1,
                               .buffers = &buffer},
                    .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
                    .multisample = {.count = 1, .mask = ~0u},
                    .fragment = &fragment,
                });
    bool refused = true;
    wgpuDevicePopErrorScope(device, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                                     .callback = pipeline_scope_popped,
                                                                     .userdata1 = &refused});
    wgpuRenderPipelineRelease(pipeline);
    return !refused;
}

static void checking_layouts(void) {
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), textured, nullptr, 0);
    cog_test_step();
    const cog_wgsl_reflection *r = cog_gfx_shader_reflection(shader);
    const cog_gfx_shader_gpu *gpu = cog_gfx_shader_get_gpu(shader);
    CHECK(r && gpu);
    CHECK_EQ_UINT(2, gpu->group_count);
    CHECK(gpu->groups[0] && gpu->groups[1] && gpu->layout && gpu->module);

    CHECK_EQ_INT(WGPUBufferBindingType_Uniform, entry_of(r, "camera", 0).buffer.type);
    CHECK_EQ_INT(WGPUBufferBindingType_ReadOnlyStorage, entry_of(r, "lights", 1).buffer.type);
    WGPUTextureBindingLayout picture = entry_of(r, "picture", 0).texture;
    CHECK_EQ_INT(WGPUTextureSampleType_Float, picture.sampleType);
    CHECK_EQ_INT(WGPUTextureViewDimension_2D, picture.viewDimension);
    WGPUTextureBindingLayout layers = entry_of(r, "layers", 1).texture;
    CHECK_EQ_INT(WGPUTextureSampleType_Float, layers.sampleType);
    CHECK_EQ_INT(WGPUTextureViewDimension_2DArray, layers.viewDimension);
    CHECK_EQ_INT(WGPUSamplerBindingType_Filtering, entry_of(r, "filtering", 2).sampler.type);

    CHECK(device_accepts_a_pipeline(gpu));
}

BODY(checking_layouts)

TEST_CHILD(checks_layouts) {
    run_offscreen(body_checking_layouts);
}

TEST(a_shader_with_bindings_in_groups_0_and_1_gets_two_bind_group_layouts_holding_its_declarations_entries) {
    struct test_child child;
    SPAWN(checks_layouts, &child);
    check_child(&child);
}

// ---- cog: includes

static void including(void) {
    cog_gfx_embed_wgsl("cog:test/tint", "struct Tint { color: vec4f }\n"
                                        "@group(0) @binding(0) var<uniform> tint: Tint;\n");
    cog_gfx_shader found = cog_gfx_shader_create(cog_new_resource_id(),
                                                 "#include cog:test/tint\n"
                                                 "@fragment fn fs() -> @location(0) vec4f { return tint.color; }\n",
                                                 nullptr, 0);
    cog_gfx_shader missing = cog_gfx_shader_create(cog_new_resource_id(),
                                                   "//#include cog:test/missing\n"
                                                   "@fragment fn fs() -> @location(0) vec4f { return vec4f(1); }\n",
                                                   nullptr, 0);
    cog_test_step();
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_shader_get_state(found));
    CHECK(cog_wgsl_find_binding(cog_gfx_shader_reflection(found), "tint"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_shader_get_state(missing));
}

BODY(including)

TEST_CHILD(includes_cog_sources) {
    run_offscreen(body_including);
}

TEST(a_shader_including_a_registered_cog_source_compiles_and_one_including_an_unknown_one_fails_logged) {
    struct test_child child;
    SPAWN(includes_cog_sources, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    CHECK(strncmp(output, "ERROR: shader 0x", 16) == 0);
    CHECK(strstr(output, "#include \"cog:test/missing\" not found"));
    CHECK_EQ_PTR(nullptr, strchr(strchr(output, '\n') + 1, '\n'));
}

// ---- WGSL the device rejects

static void compiling_rejected_wgsl(void) {
    cog_gfx_shader shader = cog_gfx_shader_create(
        cog_new_resource_id(), "@fragment fn fs() -> @location(0) vec4f { return undefined_color; }\n", nullptr, 0);
    cog_test_step();
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_shader_get_state(shader));
    CHECK_EQ_PTR(nullptr, cog_gfx_shader_reflection(shader));
}

BODY(compiling_rejected_wgsl)

TEST_CHILD(compiles_rejected_wgsl) {
    run_offscreen(body_compiling_rejected_wgsl);
}

TEST(wgsl_the_device_rejects_reads_failed_with_the_devices_message_logged) {
    struct test_child child;
    SPAWN(compiles_rejected_wgsl, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    CHECK(strncmp(output, "ERROR: shader 0x", 16) == 0);
    CHECK(strstr(output, "undefined_color"));
}

#endif
