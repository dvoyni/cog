// Shaders (api.md, Shaders; architecture.md, Graphics, Shaders and pipelines): the calls refused and handle 0
// ignored, in this process; then, each in a child stepping an offscreen cog_test_run, shaders compiled at the step
// after their create, their bind group layouts, visible by kind and shared between shaders, cog: includes, and WGSL
// the device rejects.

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

static const WGPUShaderStage every_stage = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment | WGPUShaderStage_Compute;

// The layout entry of r's binding named name, checked to be at binding and visible to the stages its kind gives.
static WGPUBindGroupLayoutEntry entry_of(const cog_wgsl_reflection *r, const char *name, uint32_t binding) {
    const cog_wgsl_binding *found = cog_wgsl_find_binding(r, name);
    WGPUBindGroupLayoutEntry entry = cog_gfx_layout_entry(found);
    WGPUShaderStage visible =
        cog_wgsl_writable(found) ? WGPUShaderStage_Fragment | WGPUShaderStage_Compute : every_stage;
    test_check(entry.binding == binding, __FILE__, __LINE__, name);
    test_check(entry.visibility == visible, __FILE__, __LINE__, name);
    return entry;
}

// The error scope's answer: whether the device refused what was made inside it, its message printed.
static void scope_popped(WGPUPopErrorScopeStatus, WGPUErrorType type, WGPUStringView message, void *refused, void *) {
    *(bool *)refused = type != WGPUErrorType_NoError;
    if (*(bool *)refused) printf("the device refused it: %.*s\n", (int)message.length, message.data);
}

static void catch_errors(void) {
    wgpuDevicePushErrorScope(cog_gfx_device(), WGPUErrorFilter_Validation);
}

// Whether the device accepted what was made since catch_errors.
static bool accepted(void) {
    bool refused = true;
    wgpuDevicePopErrorScope(cog_gfx_device(), (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                                               .callback = scope_popped,
                                                                               .userdata1 = &refused});
    return !refused;
}

// Makes a render pipeline from the shader's module and pipeline layout with its vs and fs entry points, drawing into
// the screen format from vertex buffers of buffer_count: whether the device accepted it, its message printed if not, so
// the layouts hold the entries the module's declarations need.
static bool device_accepts_a_pipeline(const cog_gfx_shader_gpu *gpu, const WGPUVertexBufferLayout *buffers,
                                      size_t buffer_count) {
    WGPUColorTargetState target = {.format = WGPUTextureFormat_BGRA8UnormSrgb, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fragment = {
        .module = gpu->module, .entryPoint = {"fs", WGPU_STRLEN}, .targetCount = 1, .targets = &target};
    catch_errors();
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(
        cog_gfx_device(), &(WGPURenderPipelineDescriptor){
                              .layout = gpu->layout,
                              .vertex = {.module = gpu->module,
                                         .entryPoint = {"vs", WGPU_STRLEN},
                                         .bufferCount = buffer_count,
                                         .buffers = buffers},
                              .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
                              .multisample = {.count = 1, .mask = ~0u},
                              .fragment = &fragment,
                          });
    bool made = accepted();
    wgpuRenderPipelineRelease(pipeline);
    return made;
}

// The same for a compute pipeline from its entry point named entry.
static bool device_accepts_a_compute_pipeline(const cog_gfx_shader_gpu *gpu, const char *entry) {
    catch_errors();
    WGPUComputePipeline pipeline = wgpuDeviceCreateComputePipeline(
        cog_gfx_device(),
        &(WGPUComputePipelineDescriptor){.layout = gpu->layout,
                                         .compute = {.module = gpu->module, .entryPoint = {entry, WGPU_STRLEN}}});
    bool made = accepted();
    wgpuComputePipelineRelease(pipeline);
    return made;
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

    WGPUVertexAttribute attributes[] = {{.format = WGPUVertexFormat_Float32x3, .shaderLocation = 0},
                                        {.format = WGPUVertexFormat_Float32x2, .offset = 12, .shaderLocation = 1}};
    WGPUVertexBufferLayout buffer = {
        .stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 20, .attributeCount = 2, .attributes = attributes};
    CHECK(device_accepts_a_pipeline(gpu, &buffer, 1));
    cog_gfx_shader_destroy(shader);
    cog_test_step();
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

// ---- every kind

// A binding of every kind reflection reads, some used by no entry point: a compute entry point writes a read-write
// storage buffer and storage textures, and the vertex entry point reads a read-only storage buffer.
static const char every_kind[] = "struct Particle { position: vec4f, velocity: vec4f }\n"
                                 "@group(0) @binding(0) var<uniform> camera: mat4x4f;\n"
                                 "@group(0) @binding(1) var<storage, read> particles: array<Particle>;\n"
                                 "@group(0) @binding(2) var<storage, read_write> moved: array<Particle>;\n"
                                 "@group(1) @binding(0) var picture: texture_2d<f32>;\n"
                                 "@group(1) @binding(1) var tiles: texture_2d_array<i32>;\n"
                                 "@group(1) @binding(2) var sky: texture_cube<f32>;\n"
                                 "@group(1) @binding(3) var volume: texture_3d<u32>;\n"
                                 "@group(1) @binding(4) var samples: texture_multisampled_2d<f32>;\n"
                                 "@group(1) @binding(5) var shadow: texture_depth_2d;\n"
                                 "@group(1) @binding(6) var shadows: texture_depth_cube;\n"
                                 "@group(1) @binding(7) var cascades: texture_depth_2d_array;\n"
                                 "@group(1) @binding(8) var depths: texture_depth_multisampled_2d;\n"
                                 "@group(1) @binding(9) var filtering: sampler;\n"
                                 "@group(1) @binding(10) var comparing: sampler_comparison;\n"
                                 "@group(2) @binding(0) var written: texture_storage_2d<rgba8unorm, write>;\n"
                                 "@group(2) @binding(1) var sums: texture_storage_2d_array<r32float, read_write>;\n"
                                 "@group(2) @binding(2) var fog: texture_storage_3d<rgba16float, read>;\n"
                                 "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
                                 "    return camera * particles[i].position;\n"
                                 "}\n"
                                 "@fragment fn fs() -> @location(0) vec4f {\n"
                                 "    let lit = textureSampleCompare(shadow, comparing, vec2f(0.5), 0.5);\n"
                                 "    return textureSample(picture, filtering, vec2f(0.5)) * lit;\n"
                                 "}\n"
                                 "@compute @workgroup_size(64) fn advance(@builtin(global_invocation_id) id: vec3u) {\n"
                                 "    moved[id.x].position = particles[id.x].position + particles[id.x].velocity;\n"
                                 "    textureStore(written, id.xy, textureLoad(fog, id));\n"
                                 "    textureStore(sums, id.xy, 0, textureLoad(sums, id.xy, 0) + vec4f(1));\n"
                                 "}\n";

static void compiling_every_kind(void) {
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), every_kind, nullptr, 0);
    cog_test_step();
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_shader_get_state(shader));
    const cog_wgsl_reflection *r = cog_gfx_shader_reflection(shader);
    const cog_gfx_shader_gpu *gpu = cog_gfx_shader_get_gpu(shader);
    CHECK(r && gpu);
    CHECK_EQ_UINT(3, gpu->group_count);

    CHECK_EQ_INT(WGPUBufferBindingType_Uniform, entry_of(r, "camera", 0).buffer.type);
    CHECK_EQ_INT(WGPUBufferBindingType_ReadOnlyStorage, entry_of(r, "particles", 1).buffer.type);
    CHECK_EQ_INT(WGPUBufferBindingType_Storage, entry_of(r, "moved", 2).buffer.type);
    WGPUTextureBindingLayout texture = entry_of(r, "picture", 0).texture;
    CHECK_EQ_INT(WGPUTextureSampleType_Float, texture.sampleType);
    CHECK_EQ_INT(WGPUTextureViewDimension_2D, texture.viewDimension);
    texture = entry_of(r, "tiles", 1).texture;
    CHECK_EQ_INT(WGPUTextureSampleType_Sint, texture.sampleType);
    CHECK_EQ_INT(WGPUTextureViewDimension_2DArray, texture.viewDimension);
    CHECK_EQ_INT(WGPUTextureViewDimension_Cube, entry_of(r, "sky", 2).texture.viewDimension);
    texture = entry_of(r, "volume", 3).texture;
    CHECK_EQ_INT(WGPUTextureSampleType_Uint, texture.sampleType);
    CHECK_EQ_INT(WGPUTextureViewDimension_3D, texture.viewDimension);
    texture = entry_of(r, "samples", 4).texture;
    CHECK_EQ_INT(WGPUTextureSampleType_UnfilterableFloat, texture.sampleType);
    CHECK(texture.multisampled);
    CHECK_EQ_INT(WGPUTextureSampleType_Depth, entry_of(r, "shadow", 5).texture.sampleType);
    CHECK_EQ_INT(WGPUTextureViewDimension_Cube, entry_of(r, "shadows", 6).texture.viewDimension);
    CHECK_EQ_INT(WGPUTextureViewDimension_2DArray, entry_of(r, "cascades", 7).texture.viewDimension);
    texture = entry_of(r, "depths", 8).texture;
    CHECK_EQ_INT(WGPUTextureSampleType_Depth, texture.sampleType);
    CHECK(texture.multisampled);
    CHECK_EQ_INT(WGPUSamplerBindingType_Filtering, entry_of(r, "filtering", 9).sampler.type);
    CHECK_EQ_INT(WGPUSamplerBindingType_Comparison, entry_of(r, "comparing", 10).sampler.type);
    WGPUStorageTextureBindingLayout storage = entry_of(r, "written", 0).storageTexture;
    CHECK_EQ_INT(WGPUStorageTextureAccess_WriteOnly, storage.access);
    CHECK_EQ_INT(WGPUTextureFormat_RGBA8Unorm, storage.format);
    storage = entry_of(r, "sums", 1).storageTexture;
    CHECK_EQ_INT(WGPUStorageTextureAccess_ReadWrite, storage.access);
    CHECK_EQ_INT(WGPUTextureFormat_R32Float, storage.format);
    CHECK_EQ_INT(WGPUTextureViewDimension_2DArray, storage.viewDimension);
    storage = entry_of(r, "fog", 2).storageTexture;
    CHECK_EQ_INT(WGPUStorageTextureAccess_ReadOnly, storage.access);
    CHECK_EQ_INT(WGPUTextureFormat_RGBA16Float, storage.format);
    CHECK_EQ_INT(WGPUTextureViewDimension_3D, storage.viewDimension);

    CHECK(device_accepts_a_compute_pipeline(gpu, "advance"));
    CHECK(device_accepts_a_pipeline(gpu, nullptr, 0));
    cog_gfx_shader_destroy(shader);
    cog_test_step();
}

BODY(compiling_every_kind)

TEST_CHILD(compiles_every_kind) {
    run_offscreen(body_compiling_every_kind);
}

TEST(a_shader_declaring_every_kind_creates_its_layouts_visible_by_kind_and_its_pipelines_with_no_device_error) {
    struct test_child child;
    SPAWN(compiles_every_kind, &child);
    check_child(&child);
}

// ---- layouts shared between shaders

static void sharing_layouts(void) {
    cog_gfx_embed_wgsl("cog:test/view", "struct View { projection: mat4x4f, tint: vec4f }\n"
                                        "@group(0) @binding(0) var<uniform> view: View;\n"
                                        "@group(0) @binding(1) var<storage, read> lights: array<vec4f>;\n");
    static const char filtered[] = "#include cog:test/view\n"
                                   "@group(1) @binding(0) var picture: texture_2d<f32>;\n"
                                   "@group(1) @binding(1) var blur: sampler;\n"
                                   "@vertex fn vs() -> @builtin(position) vec4f { return view.projection[0]; }\n"
                                   "@fragment fn fs() -> @location(0) vec4f {\n"
                                   "    return textureSample(picture, blur, vec2f(0.5)) * view.tint + lights[0];\n"
                                   "}\n";
    static const char compared[] = "#include cog:test/view\n"
                                   "@group(1) @binding(0) var picture: texture_2d<f32>;\n"
                                   "@group(1) @binding(1) var comparing: sampler_comparison;\n"
                                   "@fragment fn fs() -> @location(0) vec4f { return view.tint; }\n";
    CHECK_EQ_UINT(0, cog_gfx_shared_layout_count());
    cog_gfx_shader a = cog_gfx_shader_create(cog_new_resource_id(), filtered, nullptr, 0);
    cog_gfx_shader same = cog_gfx_shader_create(cog_new_resource_id(), filtered, nullptr, 0);
    cog_gfx_shader other = cog_gfx_shader_create(cog_new_resource_id(), compared, nullptr, 0);
    cog_test_step();
    const cog_gfx_shader_gpu *gpu_a = cog_gfx_shader_get_gpu(a), *gpu_same = cog_gfx_shader_get_gpu(same),
                             *gpu_other = cog_gfx_shader_get_gpu(other);
    CHECK(gpu_a && gpu_same && gpu_other);
    CHECK_EQ_PTR(gpu_a->groups[0], gpu_same->groups[0]);
    CHECK_EQ_PTR(gpu_a->groups[1], gpu_same->groups[1]);
    CHECK_EQ_PTR(gpu_a->groups[0], gpu_other->groups[0]);
    CHECK(gpu_a->groups[1] != gpu_other->groups[1]);
    CHECK_EQ_UINT(3, cog_gfx_shared_layout_count());

    // A layout lasts as long as a shader holds it, and pipelines are made from it after another shader let it go.
    cog_gfx_shader_destroy(other);
    cog_test_step();
    CHECK_EQ_UINT(2, cog_gfx_shared_layout_count());
    cog_gfx_shader_destroy(a);
    cog_test_step();
    CHECK_EQ_UINT(2, cog_gfx_shared_layout_count());
    CHECK(device_accepts_a_pipeline(gpu_same, nullptr, 0));
    cog_gfx_shader_destroy(same);
    cog_test_step();
    CHECK_EQ_UINT(0, cog_gfx_shared_layout_count());
}

BODY(sharing_layouts)

TEST_CHILD(shares_layouts) {
    run_offscreen(body_sharing_layouts);
}

TEST(shaders_declaring_a_group_identically_share_its_layout_and_one_differing_in_one_binding_gets_its_own) {
    struct test_child child;
    SPAWN(shares_layouts, &child);
    check_child(&child);
}

// ---- float32-filterable

static void adapter_given(WGPURequestAdapterStatus, WGPUAdapter adapter, WGPUStringView, void *to, void *) {
    *(WGPUAdapter *)to = adapter;
}

static void checking_float32_filterable(void) {
    WGPUInstance instance = wgpuCreateInstance(nullptr);
    WGPUAdapter adapter = nullptr;
    wgpuInstanceRequestAdapter(instance, &(WGPURequestAdapterOptions){},
                               (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                                .callback = adapter_given,
                                                                .userdata1 = &adapter});
    CHECK(adapter);
    bool offered = wgpuAdapterHasFeature(adapter, WGPUFeatureName_Float32Filterable);
    printf("the adapter %s float32-filterable\n", offered ? "offers" : "does not offer");
    CHECK_EQ_INT(offered, wgpuDeviceHasFeature(cog_gfx_device(), WGPUFeatureName_Float32Filterable));
    wgpuAdapterRelease(adapter);
    wgpuInstanceRelease(instance);
}

BODY(checking_float32_filterable)

TEST_CHILD(checks_float32_filterable) {
    run_offscreen(body_checking_float32_filterable);
}

TEST(the_device_has_float32_filterable_where_the_adapter_offers_it) {
    struct test_child child;
    SPAWN(checks_float32_filterable, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strncmp(after_version(&child), "the adapter ", 12) == 0);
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
