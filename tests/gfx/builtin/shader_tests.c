// Shaders (api.md, Shaders; architecture.md, Graphics, Shaders and pipelines): the calls refused and handle 0
// ignored, in this process; then, each in a child stepping an offscreen cog_test_run, shaders compiled once their
// sources are in, their bind group layouts, visible by kind and shared between shaders, cog: includes and includes
// read from a game file system, variants from defines, loaders' shaders and their gets, errors at file and line, and
// a shader destroyed while its includes load, and variants made of a shader's kept source, after a device loss too.

#include "gfx/builtin/gfx.h"
#include "gfx/served.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

TEST(a_shader_created_with_null_wgsl_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("gfx_api->shader_create: wgsl is NULL");
    CHECK_EQ_UINT(0, gfx_api->shader_create(core_api->new_resource_id(), nullptr, nullptr, 0).id);
    CHECK_EQ_STR("gfx_api->shader_create: wgsl is NULL", core_api->get_last_error());
}

TEST(a_define_with_an_empty_name_or_value_or_a_newline_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("gfx_api->shader_create: defines[1] \"=16\" has an empty name");
    EXPECT_ERROR("gfx_api->shader_create: defines[0] contains a newline");
    EXPECT_ERROR("gfx_api->shader_create: defines[0] \"N=\" has an empty value");
    const char *const empty_name[] = {"ON", "=16"}, *const newline[] = {"N=1\n6"}, *const empty_value[] = {"N="};
    CHECK_EQ_UINT(0, gfx_api->shader_create(core_api->new_resource_id(), "fn f() {}\n", empty_name, 2).id);
    CHECK_EQ_STR("gfx_api->shader_create: defines[1] \"=16\" has an empty name", core_api->get_last_error());
    CHECK_EQ_UINT(0, gfx_api->shader_create(core_api->new_resource_id(), "fn f() {}\n", newline, 1).id);
    CHECK_EQ_STR("gfx_api->shader_create: defines[0] contains a newline", core_api->get_last_error());
    CHECK_EQ_UINT(0, gfx_api->shader_create(core_api->new_resource_id(), "fn f() {}\n", empty_value, 1).id);
    CHECK_EQ_STR("gfx_api->shader_create: defines[0] \"N=\" has an empty value", core_api->get_last_error());
}

TEST(a_shader_created_into_an_ids_handle_outside_its_loader_is_0_and_sets_the_last_error) {
    const char *refused = "gfx_api->shader_create: \"gfx/shader not loading\" is an id's handle, which only its loader "
                          "creates into";
    EXPECT_ERROR(refused);
    CHECK_EQ_UINT(0, gfx_api->shader_create(core_api->resource_id("gfx/shader not loading"), "fn f() {}\n", nullptr, 0).id);
    CHECK_EQ_STR(refused, core_api->get_last_error());
}

TEST(state_and_destroy_ignore_handle_0) {
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->shader_get_state((cog_gfx_shader){}));
    gfx_api->shader_destroy((cog_gfx_shader){});
    CHECK_EQ_PTR(nullptr, cog_gfx_shader_reflection((cog_gfx_shader){}));
}

TEST(a_shader_reads_pending_until_compiled_and_failed_once_destroyed) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), "@fragment fn fs() {}\n", nullptr, 0);
    CHECK(shader.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(shader));
    CHECK_EQ_PTR(nullptr, cog_gfx_shader_reflection(shader));
    gfx_api->shader_destroy(shader);
    EXPECT_ERROR("is stale");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->shader_get_state(shader));
}

#include "gfx/builtin/gpu.h"

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// What the log says after the place an error points to: natively wgpu-native's words too, while the browser words its
// errors otherwise, so on the web a check reads the place alone.
#if defined(__wasm__)
#define AT_PLACE(place, words) place
#else
#define AT_PLACE(place, words) place words
#endif

// Runs body offscreen, failing the child if cog_test_run does.
static void run_offscreen(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body, nullptr));
}

// Steps until shader has left PENDING: preprocessed by the steps' background items, then compiled at a step. Gives its
// state.
static cog_resource_state settle_shader(cog_gfx_shader shader) {
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_PENDING) platform_api->test_step();
    return gfx_api->shader_get_state(shader);
}

// Steps until id has left PENDING, its loader's work ended. Gives its state.
static cog_resource_state settle_id(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING) platform_api->test_step();
    return core_api->get_resource_state(id);
}

// The name of the first entry point of a ready shader's reflection, "" for none.
static const char *first_entry(cog_gfx_shader shader) {
    const cog_wgsl_reflection *r = cog_gfx_shader_reflection(shader);
    return r && r->entry_count ? r->entries[0].name : "";
}

// How many lines of text contain part.
static int lines_with(const char *text, const char *part) {
    int count = 0;
    for (const char *line = text; *line;) {
        const char *end = strchr(line, '\n');
        size_t length = end ? (size_t)(end - line) : strlen(line);
        for (const char *c = line; c + strlen(part) <= line + length; c++)
            if (strncmp(c, part, strlen(part)) == 0) {
                count++;
                break;
            }
        line += length + (end != nullptr);
    }
    return count;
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
    from_job = gfx_api->shader_create(core_api->new_resource_id(), textured, nullptr, 0);
    return true;
}

static void creating_from_a_job(void) {
    cog_job job = core_api->job_run(create_in_job, nullptr, 1, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(from_job));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(from_job));
    const cog_wgsl_binding *found = cog_wgsl_find_binding(cog_gfx_shader_reflection(from_job), "filtering");
    CHECK(found);
    CHECK_EQ_UINT(1, found->group);
    CHECK_EQ_UINT(2, found->binding);
    CHECK_EQ_INT(COG_WGSL_SAMPLER, found->kind);
    gfx_api->shader_destroy(from_job);
    platform_api->test_step();
}

BODY(creating_from_a_job)

TEST_CHILD(creates_a_shader_from_a_job) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_creating_from_a_job);
}

TEST(a_shader_created_from_a_job_reads_pending_then_ready_after_steps_its_bindings_found_by_name) {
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

static void catch_errors(void) {
    wgpuDevicePushErrorScope(cog_gfx_device(), WGPUErrorFilter_Validation);
}

// Whether the device accepted what was made since catch_errors, its message printed if not: stepping until it has
// answered, which on the web it does at a later step.
static bool accepted(void) {
    cog_gfx_answer *answer = cog_gfx_answer_create();
    cog_gfx_answer_pop_scopes(answer, cog_gfx_device(), 1);
    while (!cog_gfx_answered(answer)) platform_api->test_step();
    bool made = answer->error == WGPUErrorType_NoError;
    if (!made) printf("the device refused it: %s\n", answer->message);
    cog_gfx_answer_release(answer);
    return made;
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
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), textured, nullptr, 0);
    settle_shader(shader);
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
    gfx_api->shader_destroy(shader);
    platform_api->test_step();
}

BODY(checking_layouts)

TEST_CHILD(checks_layouts) {
    test_register_builtins();
    test_get_apis();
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
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), every_kind, nullptr, 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(shader));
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
    gfx_api->shader_destroy(shader);
    platform_api->test_step();
}

BODY(compiling_every_kind)

TEST_CHILD(compiles_every_kind) {
    test_register_builtins();
    test_get_apis();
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
    cog_gfx_shader a = gfx_api->shader_create(core_api->new_resource_id(), filtered, nullptr, 0);
    cog_gfx_shader same = gfx_api->shader_create(core_api->new_resource_id(), filtered, nullptr, 0);
    cog_gfx_shader other = gfx_api->shader_create(core_api->new_resource_id(), compared, nullptr, 0);
    settle_shader(a);
    settle_shader(same);
    settle_shader(other);
    const cog_gfx_shader_gpu *gpu_a = cog_gfx_shader_get_gpu(a), *gpu_same = cog_gfx_shader_get_gpu(same),
                             *gpu_other = cog_gfx_shader_get_gpu(other);
    CHECK(gpu_a && gpu_same && gpu_other);
    CHECK_EQ_PTR(gpu_a->groups[0], gpu_same->groups[0]);
    CHECK_EQ_PTR(gpu_a->groups[1], gpu_same->groups[1]);
    CHECK_EQ_PTR(gpu_a->groups[0], gpu_other->groups[0]);
    CHECK(gpu_a->groups[1] != gpu_other->groups[1]);
    CHECK_EQ_UINT(3, cog_gfx_shared_layout_count());

    // A layout lasts as long as a shader holds it, and pipelines are made from it after another shader let it go.
    gfx_api->shader_destroy(other);
    platform_api->test_step();
    CHECK_EQ_UINT(2, cog_gfx_shared_layout_count());
    gfx_api->shader_destroy(a);
    platform_api->test_step();
    CHECK_EQ_UINT(2, cog_gfx_shared_layout_count());
    CHECK(device_accepts_a_pipeline(gpu_same, nullptr, 0));
    gfx_api->shader_destroy(same);
    platform_api->test_step();
    CHECK_EQ_UINT(0, cog_gfx_shared_layout_count());
}

BODY(sharing_layouts)

TEST_CHILD(shares_layouts) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_sharing_layouts);
}

TEST(shaders_declaring_a_group_identically_share_its_layout_and_one_differing_in_one_binding_gets_its_own) {
    struct test_child child;
    SPAWN(shares_layouts, &child);
    check_child(&child);
}

// ---- The features the device has of its adapter's

// The adapter asked for, once answered.
typedef struct adapter_answer {
    bool answered;
    WGPUAdapter adapter;
} adapter_answer;

static void adapter_given(WGPURequestAdapterStatus, WGPUAdapter adapter, WGPUStringView, void *to, void *) {
    *(adapter_answer *)to = (adapter_answer){.answered = true, .adapter = adapter};
}

static void checking_features(void) {
    WGPUInstance instance = wgpuCreateInstance(nullptr);
    adapter_answer answer = {};
    wgpuInstanceRequestAdapter(instance, &(WGPURequestAdapterOptions){},
                               (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                                .callback = adapter_given,
                                                                .userdata1 = &answer});
    // Answered at once natively, and on the web at a later frame.
    wgpuInstanceProcessEvents(instance);
    while (!answer.answered) {
        CHECK(platform_api->test_step());
        wgpuInstanceProcessEvents(instance);
    }
    WGPUAdapter adapter = answer.adapter;
    CHECK(adapter);
    bool offered = wgpuAdapterHasFeature(adapter, WGPUFeatureName_Float32Filterable);
    printf("the adapter %s float32-filterable\n", offered ? "offers" : "does not offer");
    CHECK_EQ_INT(offered, wgpuDeviceHasFeature(cog_gfx_device(), WGPUFeatureName_Float32Filterable));
    // The compressions of cog's formats too.
    static const WGPUFeatureName compressions[] = {WGPUFeatureName_TextureCompressionBC,
                                                   WGPUFeatureName_TextureCompressionASTC};
    for (int i = 0; i < 2; i++)
        CHECK_EQ_INT(wgpuAdapterHasFeature(adapter, compressions[i]),
                     wgpuDeviceHasFeature(cog_gfx_device(), compressions[i]));
    wgpuAdapterRelease(adapter);
    wgpuInstanceRelease(instance);
}

BODY(checking_features)

TEST_CHILD(checks_features) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_checking_features);
}

TEST(the_device_has_float32_filterable_and_each_texture_compression_where_the_adapter_offers_it) {
    struct test_child child;
    SPAWN(checks_features, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strncmp(after_version(&child), "the adapter ", 12) == 0);
}

// ---- cog: includes

static void including(void) {
    cog_gfx_embed_wgsl("cog:test/tint", "struct Tint { color: vec4f }\n"
                                        "@group(0) @binding(0) var<uniform> tint: Tint;\n");
    cog_gfx_shader found = gfx_api->shader_create(core_api->new_resource_id(),
                                                  "#include cog:test/tint\n"
                                                  "@fragment fn fs() -> @location(0) vec4f { return tint.color; }\n",
                                                  nullptr, 0);
    cog_gfx_shader missing = gfx_api->shader_create(core_api->new_resource_id(),
                                                    "//#include cog:test/missing\n"
                                                    "@fragment fn fs() -> @location(0) vec4f { return vec4f(1); }\n",
                                                    nullptr, 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(found));
    CHECK(cog_wgsl_find_binding(cog_gfx_shader_reflection(found), "tint"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_shader(missing));
}

BODY(including)

TEST_CHILD(includes_cog_sources) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_including);
}

TEST(a_shader_including_a_registered_cog_source_compiles_and_one_including_an_unknown_one_fails_logged) {
    struct test_child child;
    SPAWN(includes_cog_sources, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    CHECK(strncmp(output, "ERROR: shader 0x", 16) == 0);
    CHECK(strstr(output, ": line 1: #include \"cog:test/missing\" not found\n"));
    CHECK_EQ_PTR(nullptr, strchr(strchr(output, '\n') + 1, '\n'));
}

// ---- WGSL the device rejects

static void compiling_rejected_wgsl(void) {
    cog_gfx_shader shader = gfx_api->shader_create(
        core_api->new_resource_id(), "@fragment fn fs() -> @location(0) vec4f { return undefined_color; }\n", nullptr, 0);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_shader(shader));
    CHECK_EQ_PTR(nullptr, cog_gfx_shader_reflection(shader));
}

BODY(compiling_rejected_wgsl)

TEST_CHILD(compiles_rejected_wgsl) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_compiling_rejected_wgsl);
}

TEST(wgsl_the_device_rejects_reads_failed_with_the_devices_message_logged_on_one_line_at_its_line_and_column) {
    struct test_child child;
    SPAWN(compiles_rejected_wgsl, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    CHECK(strncmp(output, "ERROR: shader 0x", 16) == 0);
    CHECK(
        strstr(output, AT_PLACE(": line 1, column 50: ", "no definition in scope for identifier: `undefined_color`")));
    CHECK_EQ_PTR(nullptr, strchr(strchr(output, '\n') + 1, '\n'));
}

// ---- includes from the file space

static const char tint[] = "struct Tint { color: vec4f }\n@group(0) @binding(0) var<uniform> tint: Tint;\n";

// Includes lib/tint.wgsl from the file space's root, or from a root in shaders/.
static const char tinted[] = "#include lib/tint.wgsl\n"
                             "@fragment fn fs() -> @location(0) vec4f { return tint.color; }\n";
static const char tinted_in_shaders[] = "#include ../lib/tint.wgsl\n"
                                        "@fragment fn fs() -> @location(0) vec4f { return tint.color; }\n";

static void load_tinted(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, tinted_in_shaders, nullptr, 0);
}

static void including_files(void) {
    serve(FILES({"lib/tint.wgsl", tint}), true);
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), tinted, nullptr, 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(shader));
    cog_gfx_shader managed = gfx_api->shader_get("shaders/tinted.wgsl");
    CHECK_EQ_UINT(core_api->resource_id("shaders/tinted.wgsl").id, managed.id);
    // While their reads are held, frames pass with both shaders, and the id, pending.
    while (held_count() < 2) platform_api->test_step();
    platform_api->test_step();
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(shader));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(managed));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("shaders/tinted.wgsl"));
    answer_held();
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(shader));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(managed));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_id("shaders/tinted.wgsl"));
    CHECK(cog_wgsl_find_binding(cog_gfx_shader_reflection(managed), "tint"));
    CHECK_EQ_INT(2, reads_of("lib/tint.wgsl"));
}

BODY(including_files)

TEST_CHILD(includes_files) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("shaders/tinted.wgsl", 0, load_tinted, nullptr);
    run_offscreen(body_including_files);
}

TEST(a_shader_including_a_file_reads_pending_until_it_is_read_then_ready_and_a_loaders_id_only_then) {
    struct test_child child;
    SPAWN(includes_files, &child);
    check_child(&child);
}

// ---- variants

// A flag picks the entry point, and N's value, asserted when it compiles, is 1 unless a define overrides it.
static const char variants[] = "#const N=1\n"
                               "#if WIDE\n"
                               "const_assert N == 2;\n"
                               "@fragment fn wide() -> @location(0) vec4f { return vec4f(f32(N)); }\n"
                               "#else\n"
                               "const_assert N == 1;\n"
                               "@fragment fn narrow() -> @location(0) vec4f { return vec4f(f32(N)); }\n"
                               "#endif\n";
static const char *const wide_defines[] = {"WIDE", "N=2"};

static void load_variants(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, variants, nullptr, 0);
    gfx_api->shader_create(core_api->resource_id("variants.wgsl#WIDE"), variants, wide_defines, 2);
}

static void making_variants(void) {
    cog_gfx_shader narrow = gfx_api->shader_create(core_api->new_resource_id(), variants, nullptr, 0);
    cog_gfx_shader wider = gfx_api->shader_create(core_api->new_resource_id(), variants, wide_defines, 2);
    CHECK(narrow.id != wider.id);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(narrow));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(wider));
    CHECK_EQ_STR("narrow", first_entry(narrow));
    CHECK_EQ_STR("wide", first_entry(wider));

    cog_gfx_shader loaded = gfx_api->shader_get("variants.wgsl");
    cog_gfx_shader loaded_wide = gfx_api->shader_get("variants.wgsl#WIDE");
    CHECK_EQ_UINT(core_api->resource_id("variants.wgsl").id, loaded.id);
    CHECK_EQ_UINT(core_api->resource_id("variants.wgsl#WIDE").id, loaded_wide.id);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_id("variants.wgsl"));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(loaded));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(loaded_wide));
    CHECK_EQ_STR("narrow", first_entry(loaded));
    CHECK_EQ_STR("wide", first_entry(loaded_wide));
}

BODY(making_variants)

TEST_CHILD(makes_variants) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("variants.wgsl", 0, load_variants, nullptr);
    run_offscreen(body_making_variants);
}

TEST(one_source_with_two_sets_of_defines_gives_two_shaders_a_flag_picking_a_branch_and_a_value_overriding_a_const) {
    struct test_child child;
    SPAWN(makes_variants, &child);
    check_child(&child);
}

// A value is WGSL text: 16 is an abstract integer, which an i32 takes, and 16u a u32, which it does not.
static const char typed[] = "#const N=1\n"
                            "@fragment fn fs() -> @location(0) vec4f {\n"
                            "    let x: i32 = N;\n"
                            "    return vec4f(f32(x));\n"
                            "}\n";

static void typing_values(void) {
    const char *const untyped[] = {"N=16"}, *const unsigned_[] = {"N=16u"};
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(gfx_api->shader_create(core_api->new_resource_id(), typed, untyped, 1)));
    CHECK_EQ_INT(COG_RESOURCE_FAILED,
                 settle_shader(gfx_api->shader_create(core_api->new_resource_id(), typed, unsigned_, 1)));
}

BODY(typing_values)

TEST_CHILD(types_values) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_typing_values);
}

TEST(a_value_is_wgsl_text_so_n_16u_fails_a_shader_using_n_as_an_i32_and_n_16_compiles) {
    struct test_child child;
    SPAWN(types_values, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    CHECK(strncmp(output, "ERROR: shader 0x", 16) == 0);
    CHECK(strstr(output, AT_PLACE(": line 3, column 9: ", "the type of `x` is expected to be `i32`, but got `u32`")));
    CHECK_EQ_INT(1, lines_with(output, "ERROR"));
}

// ---- errors at file and line

// Its line 7 names what nothing defines.
static const char broken[] = "// fine until line 7\n"
                             "\n"
                             "\n"
                             "fn fine() -> f32 {\n"
                             "    return 1.0;\n"
                             "}\n"
                             "fn broken() -> f32 { return undefined_value; }\n";
static const char including_broken[] = "#include lib/broken.wgsl\n"
                                       "@fragment fn fs() -> @location(0) vec4f { return vec4f(fine()); }\n";

static void load_including_broken(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, including_broken, nullptr, 0);
}

static void failing_in_an_include(void) {
    serve(FILES({"lib/broken.wgsl", broken}), false);
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), including_broken, nullptr, 0);
    cog_gfx_pipeline pipeline = gfx_api->pipeline_create(
        core_api->new_resource_id(),
        &(cog_gfx_pipeline_desc){.shader = shader, .vertex = "vs", .fragment = "fs", .color[0] = COG_GFX_FORMAT_RGBA8});
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_shader(shader));
    while (gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_PENDING) platform_api->test_step();
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->pipeline_get_state(pipeline));
    cog_gfx_shader managed = gfx_api->shader_get("broken.wgsl");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_id("broken.wgsl"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->shader_get_state(managed));
}

BODY(failing_in_an_include)

TEST_CHILD(fails_in_an_include) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("broken.wgsl", 0, load_including_broken, nullptr);
    run_offscreen(body_failing_in_an_include);
}

TEST(a_compile_error_on_line_7_of_an_include_is_logged_at_its_file_and_line_failing_the_shader_its_pipeline_and_id) {
    struct test_child child;
    SPAWN(fails_in_an_include, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    const char *at = AT_PLACE(": lib/broken.wgsl:7:29: ", "no definition in scope for identifier: `undefined_value`");
    CHECK(strncmp(output, "ERROR: shader 0x", 16) == 0);
    CHECK_EQ_INT(2, lines_with(output, at));
    CHECK_EQ_INT(1, lines_with(output, "ERROR: \"broken.wgsl\": shader: lib/broken.wgsl:7:29: "));
    CHECK_EQ_INT(1, lines_with(output, ": its shader failed"));
    CHECK_EQ_INT(3, lines_with(output, "ERROR"));
}

// A missing include, and a preprocessing error in an include.
static void load_misplaced(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, "\n#include lib/misplaced.wgsl\n", nullptr, 0);
}

static void failing_to_preprocess(void) {
    serve(FILES({"lib/misplaced.wgsl", "fn a() {}\n\n#endif\n"}), false);
    cog_gfx_shader missing = gfx_api->shader_create(core_api->new_resource_id(), "\n#include lib/missing.wgsl\n", nullptr, 0);
    cog_gfx_shader misplaced = gfx_api->shader_get("misplaced.wgsl");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_shader(missing));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_id("misplaced.wgsl"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->shader_get_state(misplaced));
    // Failed once, each is logged once, however many frames pass.
    for (int i = 0; i < 3; i++) platform_api->test_step();
}

BODY(failing_to_preprocess)

TEST_CHILD(fails_to_preprocess) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("misplaced.wgsl", 0, load_misplaced, nullptr);
    run_offscreen(body_failing_to_preprocess);
}

TEST(a_missing_include_and_a_preprocessing_error_fail_the_shader_each_logged_once_at_its_file_and_line) {
    struct test_child child;
    SPAWN(fails_to_preprocess, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    CHECK_EQ_INT(1, lines_with(output, ": line 2: #include \"lib/missing.wgsl\" not found"));
    CHECK_EQ_INT(1, lines_with(output, "ERROR: \"misplaced.wgsl\": shader: lib/misplaced.wgsl:3: "));
    CHECK_EQ_INT(1, lines_with(output, "; included through misplaced.wgsl:2"));
    CHECK_EQ_INT(2, lines_with(output, "ERROR"));
}

// ---- destroyed while its includes load

static void destroying_while_reading(void) {
    serve(FILES({"lib/tint.wgsl", tint}), true);
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), tinted, nullptr, 0);
    while (held_count() < 1) platform_api->test_step();
    gfx_api->shader_destroy(shader);
    // The next step closes the read: answered after, its data is released at once.
    platform_api->test_step();
    answer_held();
    CHECK_EQ_INT(1, served.releases);
    for (int i = 0; i < 3; i++) platform_api->test_step();
    CHECK_EQ_INT(1, served.read_count);
    CHECK_EQ_UINT(0, cog_gfx_shared_layout_count());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->shader_get_state(shader));
}

BODY(destroying_while_reading)

TEST_CHILD(destroys_while_reading) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_destroying_while_reading);
}

TEST(destroying_a_shader_whose_includes_load_closes_its_reads_compiles_nothing_and_logs_only_its_stale_use) {
    struct test_child child;
    SPAWN(destroys_while_reading, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    CHECK(strncmp(output, "ERROR: gfx_api->shader_get_state: ", 33) == 0);
    CHECK(strstr(output, "is stale"));
    CHECK_EQ_INT(1, lines_with(output, "ERROR"));
}

// ---- variants made of a shader that is there

// Its include's flag picks the entry point, and N, 1 by default, is asserted to be what each variant is given.
static const char flagged[] = "#include ./flags.wgsl\n"
                              "#if TWO\n"
                              "const_assert N == 2;\n"
                              "#endif\n"
                              "#if THREE\n"
                              "const_assert N == 3;\n"
                              "#endif\n";
static const char flags[] = "#const N=1\n"
                            "#if WIDE\n"
                            "@fragment fn wide() -> @location(0) vec4f { return vec4f(1); }\n"
                            "#else\n"
                            "@fragment fn narrow() -> @location(0) vec4f { return vec4f(1); }\n"
                            "#endif\n";

static void load_flagged(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, flagged, nullptr, 0);
}

static cog_gfx_shader create_variant(cog_gfx_shader shader, const char *const *defines, uint32_t count) {
    return gfx_api->shader_create_variant(core_api->new_resource_id(), shader, defines, count);
}

static void making_variants_of_a_shader(void) {
    serve(FILES({"shaders/flags.wgsl", flags}), false);
    const char *const two[] = {"WIDE", "TWO", "N=2"};
    const char *const three[] = {"N=3", "THREE"};

    // An unmanaged shader, destroyed as soon as a variant is asked of it.
    cog_gfx_shader own = gfx_api->shader_create(core_api->new_resource_id(), "#include shaders/flags.wgsl\n", nullptr, 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(own));
    cog_gfx_shader outliving = create_variant(own, two, 1);
    gfx_api->shader_destroy(own);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(outliving));
    CHECK_EQ_STR("wide", first_entry(outliving));

    cog_gfx_shader shader = gfx_api->shader_get("shaders/flagged.wgsl");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_id("shaders/flagged.wgsl"));
    int reads = reads_of("shaders/flags.wgsl");
    cog_gfx_shader wide = create_variant(shader, two, 3);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(wide));
    CHECK_EQ_STR("narrow", first_entry(shader));
    CHECK_EQ_STR("wide", first_entry(wide));
    CHECK_EQ_UINT(4, cog_gfx_shader_reflection(wide)->flag_count);
    // A variant of a variant keeps the defines of its own but for N's new value, which TWO then refuses to compile.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_shader(create_variant(wide, three, 1)));
    CHECK_EQ_INT(reads, reads_of("shaders/flags.wgsl"));

    // The lost shader is not ready until its id has loaded again.
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_READY) platform_api->test_step();
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(shader));
    cog_gfx_shader again = create_variant(shader, three, 2);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(again));
    CHECK_EQ_STR("narrow", first_entry(again));
}

BODY(making_variants_of_a_shader)

TEST_CHILD(makes_variants_of_a_shader) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("shaders/flagged.wgsl", 0, load_flagged, nullptr);
    run_offscreen(body_making_variants_of_a_shader);
}

TEST(a_variant_is_made_of_a_shaders_kept_source_with_more_defines_and_no_read_and_after_a_device_loss_too) {
    struct test_child child;
    SPAWN(makes_variants_of_a_shader, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    CHECK_EQ_INT(1, lines_with(output, AT_PLACE("shaders/flagged.wgsl:3", "")));
    CHECK_EQ_INT(1, lines_with(output, "ERROR"));
}

static void refusing_variants(void) {
    cog_gfx_shader plain = gfx_api->shader_create(core_api->new_resource_id(), "@fragment fn fs() {}\n", nullptr, 0);
    CHECK_EQ_UINT(0, create_variant(plain, nullptr, 0).id);
    CHECK_EQ_STR("gfx_api->shader_create_variant: shader is not ready", core_api->get_last_error());
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_shader(plain));
    CHECK_EQ_UINT(0, create_variant(plain, nullptr, 0).id);
    CHECK_EQ_STR("gfx_api->shader_create_variant: shader's source tests no flag, so it is not kept",
                 core_api->get_last_error());
    CHECK_EQ_UINT(0, create_variant((cog_gfx_shader){}, nullptr, 0).id);
    CHECK_EQ_STR("gfx_api->shader_create_variant: shader is 0", core_api->get_last_error());
}

BODY(refusing_variants)

TEST_CHILD(refuses_variants) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_refusing_variants);
}

TEST(a_variant_of_a_shader_not_ready_or_whose_source_tests_no_flag_is_0_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(refuses_variants, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_INT(3, lines_with(after_version(&child), "ERROR"));
}
