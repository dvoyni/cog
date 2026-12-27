// What gfx counts of a frame with profiling on (architecture.md, Profiling), read through core_api's list alone, on
// each implementation in turn: its draws and passes, the same on both, one refused counting none; and what only a GPU
// has, the writes of creates, updates, images and uniforms, their bytes, and the pipelines made, a strip's for its
// indices among them, on builtin, and out of the list on headless. The numbers are the same on every system, the web's
// among them, but for an indirect draw, left out where the device lacks indirect buffers.

#include "cog.h"
#include "gfx/builtin/lacks.h"
#include "gfx/compose.h"
#include "gfx/images.h"
#include "metrics.h"
#include "run.h"
#include "test.h"

static const char wgsl[] = "@group(0) @binding(0) var<uniform> color: vec4f;\n"
                           "@vertex fn vs(@location(0) p: vec2f) -> @builtin(position) vec4f {\n"
                           "    return vec4f(p, 0, 1);\n"
                           "}\n"
                           "@fragment fn fs() -> @location(0) vec4f { return color; }\n"
                           "@compute @workgroup_size(1) fn cs() {}\n";

static struct {
    cog_gfx_buffer vertices, indices, arguments;
    cog_gfx_texture target, picture;
    cog_gfx_pipeline strip, compute;
    bool indirect; // whether one draw is
    bool wanted;   // the next render draws
} calls;

static const float vertices[] = {-1, -1, 1, -1, 0, 1};
static const uint16_t indices[] = {0, 1, 2, 0};
static const uint32_t arguments[] = {3, 1, 0, 0};
static const uint8_t pixels[2 * 2 * 4];
static const cog_vec4 white = {1, 1, 1, 1};

static void render_calls(void *, cog_gfx_texture) {
    if (!calls.wanted) return;
    calls.wanted = false;
    // One with nothing to draw into, and its draw, are refused with no error.
    gfx_api->pass_begin(&(cog_gfx_pass){});
    gfx_api->draw(0, 3, 0, 1);
    gfx_api->pass_end();
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = calls.target}});
    gfx_api->set_pipeline(calls.strip);
    gfx_api->set_vertex_buffers(&calls.vertices, 1);
    gfx_api->set_index_buffer(calls.indices, COG_GFX_INDEX_U16);
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = {&white, sizeof white}});
    gfx_api->draw_indexed(0, 3, 0, 5);
    if (calls.indirect) gfx_api->draw_indirect(calls.arguments, 0);
    gfx_api->draw(0, 3, 0, 1);
    gfx_api->pass_end();
    gfx_api->set_pipeline(calls.compute);
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = {&white, sizeof white}});
    gfx_api->dispatch(1, 1, 1);
}

static void create_all(void) {
    calls.vertices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
    calls.indices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDEX, COG_BYTES(indices));
    if (calls.indirect)
        calls.arguments =
            gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDIRECT, COG_BYTES(arguments));
    calls.picture = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {2, 2}, .data = COG_BYTES(pixels)});
    calls.target = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {32, 32}, .render_target = true});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
    calls.strip = gfx_api->pipeline_create(
        core_api->new_resource_id(),
        &(cog_gfx_pipeline_desc){.shader = shader,
                                 .vertex = "vs",
                                 .fragment = "fs",
                                 .primitive = COG_GFX_TRIANGLE_STRIP,
                                 .buffers[0] = {.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}},
                                 .color[0] = COG_GFX_FORMAT_RGBA8});
    calls.compute = gfx_api->pipeline_create(core_api->new_resource_id(),
                                             &(cog_gfx_pipeline_desc){.shader = shader, .compute = "cs"});
}

// Whether the implementation running has a GPU, as builtin's.
static bool has_gpu;

static void check_count(const char *name, uint64_t expected) {
    cog_metric_value found = find_metric(name);
    CHECK_EQ_STR(name, found.name ? found.name : "not in the list");
    CHECK(!found.stands);
    CHECK_EQ_UINT(expected, (uint64_t)found.value);
}

// As check_count, for what only a GPU has: not in the list on headless.
static void check_gpu_count(const char *name, uint64_t expected) {
    if (has_gpu)
        check_count(name, expected);
    else
        CHECK_EQ_PTR(nullptr, find_metric(name).name);
}

static void check_counts(void) {
    calls.indirect = !has_gpu || makes_indirect_buffers();
    create_all();
    CHECK(platform_api->test_step());
    check_gpu_count("cog.gfx.writes", 3 + calls.indirect);
    check_gpu_count("cog.gfx.written_bytes",
                    sizeof vertices + sizeof indices + calls.indirect * sizeof arguments + sizeof pixels);

    // However many steps the shader takes.
    double pipelines_made = find_metric("cog.gfx.pipelines_made").value;
    while (gfx_api->pipeline_get_state(calls.strip) == COG_RESOURCE_PENDING ||
           gfx_api->pipeline_get_state(calls.compute) == COG_RESOURCE_PENDING) {
        platform_api->test_step();
        pipelines_made += find_metric("cog.gfx.pipelines_made").value;
    }
    CHECK_EQ_UINT(has_gpu ? 2 : 0, (uint64_t)pipelines_made);

    gfx_api->buffer_update(calls.vertices, 8, (cog_bytes){vertices, 8});
    calls.wanted = true;
    platform_api->test_step();
    check_count("cog.gfx.draws", 2 + calls.indirect);
    check_count("cog.gfx.passes", 2);
    // The update, and the frame's uniforms one block of two bindings, each at a 256-byte alignment.
    check_gpu_count("cog.gfx.writes", 2);
    check_gpu_count("cog.gfx.written_bytes", 8 + 2 * 256);
    check_gpu_count("cog.gfx.pipelines_made", 1);

    platform_api->test_step();
    check_count("cog.gfx.draws", 0);
    check_count("cog.gfx.passes", 0);
    check_gpu_count("cog.gfx.writes", 0);
}

// One write of the image with its padding, though the web fills that with more copies of the browser's image.
static void check_image_writes(void) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(grey_4x2_png), nullptr);
    double writes = 0, written_bytes = 0;
    while (gfx_api->sprite_get_state(sprite) == COG_RESOURCE_PENDING) {
        platform_api->test_step();
        writes += find_metric("cog.gfx.writes").value;
        written_bytes += find_metric("cog.gfx.written_bytes").value;
    }
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(sprite));
    CHECK_EQ_UINT(has_gpu ? 1 : 0, (uint64_t)writes);
    CHECK_EQ_UINT(has_gpu ? (4 + 2) * (2 + 2) * 4 : 0, (uint64_t)written_bytes);
}

static int body_counting(void *) {
    check_counts();
    check_image_writes();
    return 0;
}

static void count_on(void (*register_gfx)(void)) {
    compose_with_gfx(register_gfx);
    cog_core_metrics_register();
    test_get_apis();
    platform_api->on_render(render_calls, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 48}}, body_counting, nullptr));
}

TEST_CHILD(counts_on_builtin) {
    has_gpu = true;
    count_on(cog_gfx_builtin_register);
}

TEST_CHILD(counts_on_headless) {
    count_on(cog_gfx_headless_register);
}

TEST(a_frames_draws_and_passes_are_counted_on_each_implementation_and_its_writes_and_pipelines_on_builtin_alone) {
    struct test_child child;
    SPAWN(counts_on_headless, &child);
    check_child(&child);
    SPAWN(counts_on_builtin, &child);
    CHECK_CHILD_OR_SKIP(&child);
}
