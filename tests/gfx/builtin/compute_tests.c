// Compute dispatches (api.md, Drawing; architecture.md, Graphics, Passes and drawing): dispatches refused outside the
// render callback, in this process; then, each in a child stepping an offscreen cog_test_run, dispatches writing a
// storage buffer a later pass reads in its vertex stage and a storage texture it samples, each pass seeing the
// dispatch before it, an indirect dispatch running the workgroups a buffer holds, and dispatches and a storage binding
// refused for what WebGPU would refuse, all read back at probe pixels.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/builtin/lacks.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

TEST(dispatches_outside_the_render_callback_do_nothing_and_set_the_last_error_naming_them) {
    EXPECT_ERROR("gfx_api->dispatch: valid only inside the render callback");
    EXPECT_ERROR("gfx_api->dispatch_indirect: valid only inside the render callback");
    gfx_api->dispatch(1, 1, 1);
    CHECK_EQ_STR("gfx_api->dispatch: valid only inside the render callback", core_api->get_last_error());
    gfx_api->dispatch_indirect((cog_gfx_buffer){}, 0);
    CHECK_EQ_STR("gfx_api->dispatch_indirect: valid only inside the render callback", core_api->get_last_error());
}

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Runs body offscreen in a 20 by 20 target, failing the child if cog_test_run does.
static void run_offscreen(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {20, 20}}, body, nullptr));
}

// Steps while pipeline reads PENDING, as its shader is preprocessed in the background, reflected and compiled: false
// if the engine quits first.
static bool settle(cog_gfx_pipeline pipeline) {
    while (gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

static cog_gfx_pipeline compute_pipeline(const char *wgsl, const char *entry) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
    return gfx_api->pipeline_create(core_api->new_resource_id(), &(cog_gfx_pipeline_desc){.shader = shader, .compute = entry});
}

// A pipeline from wgsl's vs and fs, into the screen format, with no vertex buffers: its vertices come from its
// bindings.
static cog_gfx_pipeline render_pipeline(const char *wgsl) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
    return gfx_api->pipeline_create(core_api->new_resource_id(), &(cog_gfx_pipeline_desc){
                                                               .shader = shader,
                                                               .vertex = "vs",
                                                               .fragment = "fs",
                                                               .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
                                                           });
}

// A rectangle in clip space, its corners top left (x0, y0) and bottom right (x1, y1), and a colour.
typedef struct rect {
    float x0, y0, x1, y1;
    cog_vec4 color;
} rect;

// The pixels of a 20 by 20 target from column x and row y, a w by h block of them, as a rect.
static rect pixels(int32_t x, int32_t y, int32_t w, int32_t h, cog_vec4 color) {
    return (rect){-1 + x / 10.0f, 1 - y / 10.0f, -1 + (x + w) / 10.0f, 1 - (y + h) / 10.0f, color};
}

// Clear black, and the colours below, in BGRA order, as the target reads them.
#define BLACK {0, 0, 0, 255}
#define RED {0, 0, 255, 255}
#define GREEN {0, 255, 0, 255}
#define WHITE {255, 255, 255, 255}

static void pass_begin(cog_gfx_texture target, bool keep) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 0, 1}, .keep = keep}});
}

// The corners of a rectangle's two triangles, 6 of them.
#define CORNERS "array(vec2f(0, 0), vec2f(1, 0), vec2f(0, 1), vec2f(1, 0), vec2f(1, 1), vec2f(0, 1))"

// ---- a storage buffer read in the vertex stage and a storage texture sampled, each pass seeing the dispatch before it

// Writes a rectangle's 6 corners into a storage buffer, and its colour into a storage texture's one texel.
static const char write_wgsl[] = "struct Rect { rect: vec4f, color: vec4f }\n"
                                 "@group(0) @binding(0) var<uniform> given: Rect;\n"
                                 "@group(0) @binding(1) var<storage, read_write> corners: array<vec4f, 6>;\n"
                                 "@group(0) @binding(2) var color: texture_storage_2d<rgba8unorm, write>;\n"
                                 "@compute @workgroup_size(6) fn fill(@builtin(local_invocation_index) i: u32) {\n"
                                 "    corners[i] = vec4f(mix(given.rect.xy, given.rect.zw, " CORNERS "[i]), 0, 1);\n"
                                 "    if (i == 0u) { textureStore(color, vec2u(0, 0), given.color); }\n"
                                 "}\n";

// Draws the corners the storage buffer holds, in the colour the texture holds.
static const char read_wgsl[] = "@group(0) @binding(0) var<storage, read> corners: array<vec4f, 6>;\n"
                                "@group(0) @binding(1) var color: texture_2d<f32>;\n"
                                "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
                                "    return corners[i];\n"
                                "}\n"
                                "@fragment fn fs() -> @location(0) vec4f {\n"
                                "    return textureLoad(color, vec2u(0, 0), 0);\n"
                                "}\n";

static struct {
    cog_gfx_pipeline write, read;
    cog_gfx_buffer corners;
    cog_gfx_texture color;
} storage;

// Makes the storage buffer and texture, and the pipelines writing and reading them: false if the engine quits before
// they are ready or failed.
static bool make_storage(void) {
    storage.corners = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, (cog_bytes){nullptr, 96});
    storage.color = gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                                       .format = COG_GFX_FORMAT_RGBA8,
                                                                       .size = {1, 1},
                                                                       .storage = true,
                                                                   });
    storage.write = compute_pipeline(write_wgsl, "fill");
    storage.read = render_pipeline(read_wgsl);
    return settle(storage.write) && settle(storage.read);
}

// Writes rect into the storage buffer and texture with a dispatch, then draws what they hold in a pass, keeping what
// the passes before drew if keep.
static void write_then_draw(cog_gfx_texture target, rect r, bool keep) {
    gfx_api->set_pipeline(storage.write);
    COG_GFX_SET_GROUP(0, {.data = {&r, sizeof r}}, {.buffer = storage.corners}, {.texture = storage.color});
    gfx_api->dispatch(1, 1, 1);
    pass_begin(target, keep);
    gfx_api->set_pipeline(storage.read);
    COG_GFX_SET_GROUP(0, {.buffer = storage.corners}, {.texture = storage.color});
    gfx_api->draw(0, 6, 1);
    gfx_api->pass_end();
}

// Dispatch, pass, dispatch, pass: the left half red, then the right half green, into the same buffer and texture.
static void render_storage(void *, cog_gfx_texture target) {
    if (storage.read.id) {
        write_then_draw(target, pixels(0, 0, 10, 20, (cog_vec4){1, 0, 0, 1}), false);
        write_then_draw(target, pixels(10, 0, 10, 20, (cog_vec4){0, 1, 0, 1}), true);
    } else {
        pass_begin(target, false);
        gfx_api->pass_end();
    }
    probe_read(target);
}

static void dispatching_into_storage(void) {
    CHECK(make_storage());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(storage.write));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(storage.read));
    PROBE({5, 10, RED}, {0, 0, RED}, {9, 19, RED}, {15, 10, GREEN}, {10, 0, GREEN}, {19, 19, GREEN});
}

BODY(dispatching_into_storage)

TEST_CHILD(dispatches_into_storage) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_storage, nullptr);
    run_offscreen(body_dispatching_into_storage);
}

TEST(dispatches_write_a_storage_buffer_a_later_pass_reads_in_its_vertex_stage_and_a_texture_it_samples_in_order) {
    struct test_child child;
    SPAWN(dispatches_into_storage, &child);
    check_child(&child);
}

// ---- an indirect dispatch runs the workgroups its buffer holds

// Each workgroup writes the rectangle of its column, a quarter of the target wide.
static const char columns_wgsl[] = "@group(0) @binding(0) var<storage, read_write> columns: array<vec4f, 4>;\n"
                                   "@compute @workgroup_size(1) fn write(@builtin(workgroup_id) w: vec3u) {\n"
                                   "    let left = -1 + f32(w.x) / 2;\n"
                                   "    columns[w.x] = vec4f(left, 1, left + 0.5, -1);\n"
                                   "}\n";

// Draws each column the storage buffer holds, an instance each, in white; a column never written draws nothing.
static const char draw_columns_wgsl[] =
    "@group(0) @binding(0) var<storage, read> columns: array<vec4f, 4>;\n"
    "@vertex fn vs(@builtin(vertex_index) v: u32, @builtin(instance_index) i: u32) -> @builtin(position) vec4f {\n"
    "    let c = columns[i];\n"
    "    return vec4f(mix(c.xy, c.zw, " CORNERS "[v]), 0, 1);\n"
    "}\n"
    "@fragment fn fs() -> @location(0) vec4f { return vec4f(1); }\n";

static struct {
    cog_gfx_pipeline write, draw;
    cog_gfx_buffer columns, args;
} columns;

static void render_columns(void *, cog_gfx_texture target) {
    if (columns.draw.id) {
        gfx_api->set_pipeline(columns.write);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = columns.columns});
        gfx_api->dispatch_indirect(columns.args, 4);
    }
    pass_begin(target, false);
    if (columns.draw.id) {
        gfx_api->set_pipeline(columns.draw);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = columns.columns});
        gfx_api->draw(0, 6, 4);
    }
    gfx_api->pass_end();
    probe_read(target);
}

static void dispatching_indirect(void) {
    if (!makes_indirect_buffers()) return;
    // 3 by 1 by 1 workgroups at byte 4.
    const uint32_t args[4] = {0, 3, 1, 1};
    columns.args = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDIRECT, COG_BYTES(args));
    columns.columns = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, (cog_bytes){nullptr, 64});
    columns.write = compute_pipeline(columns_wgsl, "write");
    columns.draw = render_pipeline(draw_columns_wgsl);
    CHECK(settle(columns.write) && settle(columns.draw));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(columns.write));
    PROBE({2, 10, WHITE}, {7, 10, WHITE}, {12, 10, WHITE}, {17, 10, BLACK}, {19, 0, BLACK});
}

BODY(dispatching_indirect)

TEST_CHILD(dispatches_indirect) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_columns, nullptr);
    run_offscreen(body_dispatching_indirect);
}

TEST(an_indirect_dispatch_runs_the_workgroups_its_buffer_holds_at_an_offset) {
    struct test_child child;
    SPAWN(dispatches_indirect, &child);
    CHECK_CHILD_OR_SKIP(&child);
}

// ---- dispatches refused for what WebGPU would refuse, the frame's later dispatches and draws still showing

static struct {
    bool tried, indirect; // indirect: the device makes indirect buffers, so the refusals of their arguments are tried
    cog_gfx_buffer storage_only, args;
    cog_gfx_texture plain;
    char errors[12][160];
} refused;

// Keeps the last error, the count's.
static void keep_error(int *count) {
    snprintf(refused.errors[*count], sizeof refused.errors[0], "%s", core_api->get_last_error());
    ++*count;
}

// Tries the refused dispatches once, in the frame PROBE reads, then writes and draws the whole target red.
static void render_refused(void *, cog_gfx_texture target) {
    if (storage.read.id && probe.wanted && !refused.tried) {
        refused.tried = true;
        int count = 0;
        gfx_api->dispatch(1, 1, 1);
        keep_error(&count);
        gfx_api->set_pipeline(storage.read);
        gfx_api->dispatch(1, 1, 1);
        keep_error(&count);
        gfx_api->set_pipeline(storage.write);
        rect r = pixels(0, 0, 20, 20, (cog_vec4){0, 1, 0, 1});
        COG_GFX_SET_GROUP(0, {.data = {&r, sizeof r}}, {.buffer = storage.corners}, {.texture = storage.color});
        gfx_api->dispatch(65536, 1, 1);
        keep_error(&count);
        gfx_api->set_binding((cog_gfx_slot){0, 2}, (cog_gfx_bind){.texture = refused.plain});
        gfx_api->dispatch(1, 1, 1);
        keep_error(&count);
        gfx_api->set_binding((cog_gfx_slot){0, 2}, (cog_gfx_bind){.texture = storage.color});
        gfx_api->dispatch_indirect(refused.storage_only, 0);
        keep_error(&count);
        if (refused.indirect) {
            gfx_api->dispatch_indirect(refused.args, 6);
            keep_error(&count);
            gfx_api->dispatch_indirect(refused.args, 8);
            keep_error(&count);
        }
        pass_begin(target, false);
        gfx_api->dispatch(1, 1, 1);
        keep_error(&count);
        gfx_api->pass_end();
    }
    if (storage.read.id)
        write_then_draw(target, pixels(0, 0, 20, 20, (cog_vec4){1, 0, 0, 1}), false);
    else {
        pass_begin(target, false);
        gfx_api->pass_end();
    }
    probe_read(target);
}

// What the refused dispatches log, in order; those of indirect arguments only where the device makes indirect buffers.
static const struct {
    const char *error;
    bool indirect;
} refusals[] = {
    {"gfx_api->dispatch: no pipeline is set"},
    {"gfx_api->dispatch: the pipeline is a render one, which draws inside passes"},
    {"gfx_api->dispatch: 65536 by 1 by 1 workgroups is more than the 65535 a dispatch takes along each dimension"},
    {"gfx_api->dispatch: the binding \"color\" at group 0, binding 2 is a texture_storage_2d<rgba8unorm,write>, and the "
     "texture bound is not created with storage"},
    {"gfx_api->dispatch_indirect: the buffer lacks COG_GFX_BUFFER_INDIRECT usage"},
    {"gfx_api->dispatch_indirect: offset 6 is not a multiple of 4", true},
    {"gfx_api->dispatch_indirect: the 12 bytes of arguments at offset 8 run past the buffer's 16", true},
    {"gfx_api->dispatch: valid only outside passes: end the pass first"},
};

constexpr int refusal_count = sizeof refusals / sizeof refusals[0];

static void refusing(void) {
    const uint32_t args[4] = {1, 1, 1, 1};
    refused.storage_only = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, COG_BYTES(args));
    refused.indirect = makes_indirect_buffers();
    if (refused.indirect)
        refused.args = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDIRECT, COG_BYTES(args));
    refused.plain = gfx_api->texture_create(core_api->new_resource_id(),
                                            &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {1, 1}});
    CHECK(make_storage());
    PROBE({0, 0, RED}, {10, 10, RED}, {19, 19, RED});
    CHECK(refused.tried);
    int kept = 0;
    for (int i = 0; i < refusal_count; i++)
        if (refused.indirect || !refusals[i].indirect) CHECK_EQ_STR(refusals[i].error, refused.errors[kept++]);
    PROBE({0, 0, RED}, {10, 10, RED}, {19, 19, RED});
}

BODY(refusing)

TEST_CHILD(refuses_dispatches) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_refused, nullptr);
    run_offscreen(body_refusing);
}

TEST(dispatches_without_a_compute_pipeline_inside_a_pass_too_large_or_past_their_arguments_do_nothing_and_log_why) {
    struct test_child child;
    SPAWN(refuses_dispatches, &child);
    char lacking[256];
    cut_lack(&child, lacking, sizeof lacking);
    CHECK_EQ_INT(0, child.exit_code);
    char expected[2048] = "";
    for (int i = 0; i < refusal_count; i++)
        if (!*lacking || !refusals[i].indirect)
            snprintf(expected + strlen(expected), sizeof expected - strlen(expected), "ERROR: %s\n", refusals[i].error);
    CHECK_EQ_STR(expected, after_version(&child));
    if (*lacking) SKIP("%s", lacking);
}

