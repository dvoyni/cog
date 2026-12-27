// Buffers (api.md, Buffers; architecture.md, Graphics, Resources, and Errors): updates refused for their range and
// handle 0 ignored, in this process; then, each in a child stepping an offscreen cog_test_run, a zero-filled uniform
// buffer drawing black, buffers of every usage and of two serving one draw as its vertex and uniform buffer, one of
// every usage serving a draw as its vertex, index, uniform and storage buffer, with INDIRECT where the device makes
// indirect buffers alone, and where it does not, an INDIRECT one failing and indirect draws refusing one of every
// usage, updates from a background job and inside the render callback, gets that load on first use, destroys right
// after a draw and before any render, and updates to a buffer still loading or reloading held until its loader's data.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static const float red[4] = {1, 0, 0, 1};

// ---- updates refused, and handle 0, with no device

static const char refusing[] = "an update refused";

TEST(an_update_past_the_end_or_off_4_bytes_does_nothing_sets_the_last_error_and_logs_it) {
    EXPECT_ERROR("gfx_api->buffer_update: 16 bytes at 4 end past the 16 of buffer 0x");
    EXPECT_ERROR("gfx_api->buffer_update: offset 2 is not a multiple of 4");
    EXPECT_ERROR("gfx_api->buffer_update: data.size 6 is not a multiple of 4");
    EXPECT_ERROR("gfx_api->buffer_update: data.ptr is NULL");
    cog_gfx_buffer buffer = gfx_api->buffer_create(core_api->new_resource_id(), 0, COG_BYTES(red));
    CHECK(buffer.id != 0);
    char past[96];
    snprintf(past, sizeof past, "gfx_api->buffer_update: 16 bytes at 4 end past the 16 of buffer 0x%016llx",
             (unsigned long long)buffer.id);
    gfx_api->buffer_update(buffer, 4, COG_BYTES(red));
    CHECK_EQ_STR(past, core_api->get_last_error());
    gfx_api->buffer_update(buffer, 2, (cog_bytes){refusing, 4});
    CHECK_EQ_STR("gfx_api->buffer_update: offset 2 is not a multiple of 4", core_api->get_last_error());
    gfx_api->buffer_update(buffer, 0, (cog_bytes){refusing, 6});
    CHECK_EQ_STR("gfx_api->buffer_update: data.size 6 is not a multiple of 4", core_api->get_last_error());
    gfx_api->buffer_update(buffer, 0, (cog_bytes){nullptr, 4});
    CHECK_EQ_STR("gfx_api->buffer_update: data.ptr is NULL", core_api->get_last_error());
    gfx_api->buffer_destroy(buffer);
}

TEST(a_zero_filled_buffer_is_created_with_no_data_and_buffer_calls_ignore_handle_0_silently) {
    cog_gfx_buffer zeros = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_UNIFORM, (cog_bytes){nullptr, 16});
    CHECK(zeros.id != 0);
    gfx_api->buffer_destroy(zeros);
    gfx_api->buffer_update((cog_gfx_buffer){}, 0, COG_BYTES(red));
    gfx_api->buffer_update((cog_gfx_buffer){}, 3, (cog_bytes){refusing, 5});
    // Silently: the harness fails a test on any error it did not expect.
    gfx_api->buffer_destroy((cog_gfx_buffer){});
}

#include "gfx/builtin/gpu.h"
#include "gfx/builtin/lacks.h"
#include "gfx/resources.h"
#include "gfx/served.h"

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

// A quad's position from a vertex buffer, coloured by the first 16 bytes of a uniform binding, opaque.
static const char colour_wgsl[] = "struct Colour { value: vec4f }\n"
                                  "@group(0) @binding(0) var<uniform> colour: Colour;\n"
                                  "@vertex fn vs(@location(0) position: vec2f) -> @builtin(position) vec4f {\n"
                                  "    return vec4f(position, 0, 1);\n"
                                  "}\n"
                                  "@fragment fn fs() -> @location(0) vec4f {\n"
                                  "    return vec4f(colour.value.rgb, 1);\n"
                                  "}\n";

// Two triangles over the left half of the target, and over its right half.
static const float left[] = {-1, 1, 0, 1, -1, -1, 0, 1, 0, -1, -1, -1};
static const float right[] = {0, 1, 1, 1, 0, -1, 1, 1, 1, -1, 0, -1};

// Colours, linear, as the uniform holds them.
static const float black[4] = {0, 0, 0, 1}, green[4] = {0, 1, 0, 1}, blue[4] = {0, 0, 1, 1};

// The bytes the target reads, in BGRA order: each colour, and the clear around what is drawn.
#define RED {0, 0, 255, 255}
#define GREEN {0, 255, 0, 255}
#define BLUE {255, 0, 0, 255}
#define YELLOW {0, 255, 255, 255}
#define BLACK {0, 0, 0, 255}
#define MAGENTA {255, 0, 255, 255}

// A point in the left half and one in the right.
#define LEFT(colour) {5, 10, colour}
#define RIGHT(colour) {15, 10, colour}

// What the render callback draws: up to two quads, each from its vertex buffer coloured by its uniform buffer's 16
// bytes at its offset; between them, an update of the first's uniform, or its destroy, once.
static struct {
    cog_gfx_pipeline pipeline;
    struct {
        cog_gfx_buffer vertices, uniform;
        uint64_t offset;
    } draws[2];
    uint32_t count;
    cog_bytes between;  // written into the first draw's uniform between the draws, while set
    bool destroy_first; // destroys the first draw's uniform right after its draw, once
    uint32_t released_in_frame;
} drawn;

static void render(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    gfx_api->set_pipeline(drawn.pipeline);
    for (uint32_t i = 0; i < drawn.count; i++) {
        gfx_api->set_vertex_buffers(&drawn.draws[i].vertices, 1);
        gfx_api->set_binding((cog_gfx_slot){0, 0},
                             (cog_gfx_bind){.buffer = drawn.draws[i].uniform, .offset = drawn.draws[i].offset, .size = 16});
        gfx_api->draw(0, 6, 0, 1);
        if (i) continue;
        if (drawn.between.ptr) gfx_api->buffer_update(drawn.draws[0].uniform, 0, drawn.between);
        if (drawn.destroy_first) {
            drawn.destroy_first = false;
            gfx_api->buffer_destroy(drawn.draws[0].uniform);
            drawn.released_in_frame = __atomic_load_n(&cog_gfx_gpu_buffers_released, __ATOMIC_RELAXED);
        }
    }
    gfx_api->pass_end();
    probe_read(target);
}

static cog_gfx_buffer vertex_buffer(const float vertices[12]) {
    return gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, (cog_bytes){vertices, 12 * sizeof(float)});
}

static cog_gfx_buffer uniform_buffer(const float colour[4]) {
    return gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_UNIFORM, (cog_bytes){colour, 16});
}

// Makes the pipeline, and steps while it reads PENDING, as its shader is preprocessed, reflected and compiled, and
// while buffer, if given, does: whether the pipeline is ready, false if the engine quits first.
static bool settle(cog_gfx_buffer buffer) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), colour_wgsl, nullptr, 0);
    drawn.pipeline = gfx_api->pipeline_create(
        core_api->new_resource_id(),
        &(cog_gfx_pipeline_desc){.shader = shader,
                                  .vertex = "vs",
                                  .fragment = "fs",
                                  .buffers[0] = {.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}},
                                  .color[0] = COG_GFX_FORMAT_BGRA8_SRGB});
    while (gfx_api->pipeline_get_state(drawn.pipeline) == COG_RESOURCE_PENDING ||
           (buffer.id && state_of(buffer.id, &cog_gfx_buffer_resource) == COG_RESOURCE_PENDING))
        if (!platform_api->test_step()) return false;
    return gfx_api->pipeline_get_state(drawn.pipeline) == COG_RESOURCE_READY;
}

// ---- a zero-filled uniform buffer

static void drawing_zeros(void) {
    cog_gfx_buffer zeros =
        gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_UNIFORM, (cog_bytes){nullptr, 16});
    drawn.draws[0] = (typeof(drawn.draws[0])){vertex_buffer(left), zeros};
    drawn.count = 1;
    CHECK(settle(zeros));
    PROBE(LEFT(BLACK), RIGHT(MAGENTA));
}

BODY(drawing_zeros)

TEST_CHILD(draws_a_zero_filled_uniform) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    run_offscreen(body_drawing_zeros);
}

TEST(a_zero_filled_uniform_buffer_draws_its_colour_as_black) {
    struct test_child child;
    SPAWN(draws_a_zero_filled_uniform, &child);
    check_child(&child);
}

// ---- one buffer as a draw's vertex and uniform buffer

// A buffer of usage holding vertices from 0 and colour at 256, where a uniform binding may start.
static cog_gfx_buffer vertex_and_uniform(uint32_t usage, const float vertices[12], const float colour[4]) {
    uint8_t bytes[256 + 16] = {};
    memcpy(bytes, vertices, 12 * sizeof(float));
    memcpy(bytes + 256, colour, 16);
    return gfx_api->buffer_create(core_api->new_resource_id(), usage, COG_BYTES(bytes));
}

static void drawing_from_one_buffer(void) {
    cog_gfx_buffer all = vertex_and_uniform(COG_GFX_BUFFER_ALL, left, green);
    cog_gfx_buffer two = vertex_and_uniform(COG_GFX_BUFFER_VERTEX | COG_GFX_BUFFER_UNIFORM, right, blue);
    drawn.draws[0] = (typeof(drawn.draws[0])){all, all, 256};
    drawn.draws[1] = (typeof(drawn.draws[1])){two, two, 256};
    drawn.count = 2;
    CHECK(settle(two));
    PROBE(LEFT(GREEN), RIGHT(BLUE));
}

BODY(drawing_from_one_buffer)

TEST_CHILD(draws_from_one_buffer) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    run_offscreen(body_drawing_from_one_buffer);
}

TEST(a_buffer_of_every_usage_and_a_vertex_and_uniform_one_each_serve_a_draw_as_its_vertex_and_uniform_buffer) {
    struct test_child child;
    SPAWN(draws_from_one_buffer, &child);
    check_child(&child);
}

// ---- one buffer of every usage the device has, as a draw's vertex, index, uniform and storage buffer

// A quad's position from a vertex buffer, coloured by the sum of a uniform binding's colour and a storage binding's,
// opaque.
static const char summed_wgsl[] = "struct Colour { value: vec4f }\n"
                                  "@group(0) @binding(0) var<uniform> given: Colour;\n"
                                  "@group(0) @binding(1) var<storage, read> stored: Colour;\n"
                                  "@vertex fn vs(@location(0) position: vec2f) -> @builtin(position) vec4f {\n"
                                  "    return vec4f(position, 0, 1);\n"
                                  "}\n"
                                  "@fragment fn fs() -> @location(0) vec4f {\n"
                                  "    return vec4f(given.value.rgb + stored.value.rgb, 1);\n"
                                  "}\n";

// The target's corners, and the two triangles over them.
static const float corners[] = {-1, 1, 1, 1, -1, -1, 1, -1};
static const uint16_t corner_indices[] = {0, 1, 2, 2, 1, 3};

// Green and blue summed, as the target reads it.
#define CYAN {255, 255, 0, 255}

// What the render callback draws: the quad over the whole target from the buffer of every usage, indexed, and once
// asked, an indirect draw from it too.
static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_buffer all;
    bool indirect;
} summed;

static void render_summed(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    gfx_api->set_pipeline(summed.pipeline);
    gfx_api->set_vertex_buffers(&summed.all, 1);
    gfx_api->set_index_buffer(summed.all, COG_GFX_INDEX_U16);
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = summed.all, .offset = 256, .size = 16});
    gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.buffer = summed.all, .offset = 512, .size = 16});
    gfx_api->draw_indexed(16, 6, 0, 1);
    if (summed.indirect) {
        summed.indirect = false;
        gfx_api->draw_indexed_indirect(summed.all, 0);
    }
    gfx_api->pass_end();
    probe_read(target);
}

// A buffer of every usage holding the corners from 0, their indices from 32, so from index 16, green at 256 and blue
// at 512, each where a binding may start; made, and its pipeline with it: whether both are ready, false if the engine
// quits first.
static bool settle_summed(void) {
    uint8_t bytes[512 + 16] = {};
    memcpy(bytes, corners, sizeof corners);
    memcpy(bytes + 32, corner_indices, sizeof corner_indices);
    memcpy(bytes + 256, green, 16);
    memcpy(bytes + 512, blue, 16);
    summed.all = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_ALL, COG_BYTES(bytes));
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), summed_wgsl, nullptr, 0);
    summed.pipeline = gfx_api->pipeline_create(
        core_api->new_resource_id(),
        &(cog_gfx_pipeline_desc){.shader = shader,
                                  .vertex = "vs",
                                  .fragment = "fs",
                                  .buffers[0] = {.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}},
                                  .color[0] = COG_GFX_FORMAT_BGRA8_SRGB});
    while (gfx_api->pipeline_get_state(summed.pipeline) == COG_RESOURCE_PENDING ||
           state_of(summed.all.id, &cog_gfx_buffer_resource) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return gfx_api->pipeline_get_state(summed.pipeline) == COG_RESOURCE_READY &&
           state_of(summed.all.id, &cog_gfx_buffer_resource) == COG_RESOURCE_READY;
}

// The buffer serves the draw on every device; INDIRECT is among its GPU buffer's usages, and gfx's record of them,
// where the device makes indirect buffers alone.
static void serving_every_usage(void) {
    CHECK(settle_summed());
    PROBE(LEFT(CYAN), RIGHT(CYAN));
    const cog_gfx_object *buffer =
        core_api->resource_object(summed.all.id, &cog_gfx_buffer_resource, "test", nullptr, nullptr);
    bool indirect = device_makes_indirect_buffers();
    CHECK_EQ_INT(indirect, (wgpuBufferGetUsage(buffer->gpu) & WGPUBufferUsage_Indirect) != 0);
    CHECK_EQ_INT(indirect, (buffer->usage & COG_GFX_BUFFER_INDIRECT) != 0);
}

BODY(serving_every_usage)

TEST_CHILD(serves_every_usage_from_one_buffer) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_summed, nullptr);
    run_offscreen(body_serving_every_usage);
}

TEST(a_buffer_of_every_usage_serves_a_draw_as_vertex_index_uniform_and_storage_buffer_with_indirect_if_the_device_has) {
    struct test_child child;
    SPAWN(serves_every_usage_from_one_buffer, &child);
    check_child(&child);
}

// ---- an indirect buffer, and an indirect draw from one of every usage, where the device lacks indirect buffers

// What the child prints where the device makes indirect buffers, as it then refuses neither.
static const char makes_indirect[] = "the device makes indirect buffers\n";

// The indirect buffer fails, and the indirect draw from the buffer of every usage is refused, while its indexed draw
// goes on: the test reads what they log.
static void refusing_indirect(void) {
    if (device_makes_indirect_buffers()) {
        printf("%s", makes_indirect);
        return;
    }
    const uint32_t args[5] = {6, 1, 16, 0, 0};
    cog_gfx_buffer indirect = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDIRECT, COG_BYTES(args));
    CHECK(settle_summed());
    while (state_of(indirect.id, &cog_gfx_buffer_resource) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, state_of(indirect.id, &cog_gfx_buffer_resource));
    summed.indirect = true;
    PROBE(LEFT(CYAN), RIGHT(CYAN));
}

BODY(refusing_indirect)

TEST_CHILD(refuses_indirect_without_indirect_buffers) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_summed, nullptr);
    run_offscreen(body_refusing_indirect);
}

TEST(an_indirect_buffer_fails_and_one_of_every_usage_draws_but_not_indirectly_where_the_device_lacks_indirect_buffers) {
    struct test_child child;
    SPAWN(refuses_indirect_without_indirect_buffers, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    if (strcmp(output, makes_indirect) == 0) SKIP("the device makes indirect buffers, so it refuses neither");
    // The indirect buffer's failure, logged with its handle and the device's reason, then the draw's refusal.
    static const char failed[] = "ERROR: buffer 0x",
                      refused[] = "ERROR: gfx_api->draw_indexed_indirect: the buffer lacks COG_GFX_BUFFER_INDIRECT "
                                  "usage\n";
    size_t length = strlen(output);
    CHECK(strncmp(output, failed, strlen(failed)) == 0);
    CHECK(strstr(output, "INDIRECT_EXECUTION") != nullptr);
    CHECK(length > strlen(refused) && strcmp(output + length - strlen(refused), refused) == 0);
}

// ---- an update from a background job

static bool update_to_green(void *payload, uint32_t) {
    gfx_api->buffer_update(*(cog_gfx_buffer *)payload, 0, (cog_bytes){green, 16});
    return true;
}

static void updating_from_a_job(void) {
    cog_gfx_buffer colour = uniform_buffer(red);
    drawn.draws[0] = (typeof(drawn.draws[0])){vertex_buffer(left), colour};
    drawn.count = 1;
    CHECK(settle(colour));
    PROBE(LEFT(RED));
    run_job(update_to_green, &colour, 1);
    // The next render's.
    PROBE(LEFT(GREEN), RIGHT(MAGENTA));
}

BODY(updating_from_a_job)

TEST_CHILD(updates_from_a_job) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    run_offscreen(body_updating_from_a_job);
}

TEST(an_update_from_a_background_job_shows_in_the_next_render) {
    struct test_child child;
    SPAWN(updates_from_a_job, &child);
    check_child(&child);
}

// ---- an update between two draws inside the render callback

static void updating_between_draws(void) {
    cog_gfx_buffer colour = uniform_buffer(red);
    drawn.draws[0] = (typeof(drawn.draws[0])){vertex_buffer(left), colour};
    drawn.draws[1] = (typeof(drawn.draws[1])){vertex_buffer(right), colour};
    drawn.count = 2;
    CHECK(settle(colour));
    PROBE(LEFT(RED), RIGHT(RED));
    drawn.between = (cog_bytes){blue, 16};
    PROBE(LEFT(BLUE), RIGHT(BLUE));
}

BODY(updating_between_draws)

TEST_CHILD(updates_between_draws) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    run_offscreen(body_updating_between_draws);
}

TEST(an_update_between_two_draws_in_the_render_callback_shows_its_contents_in_both) {
    struct test_child child;
    SPAWN(updates_between_draws, &child);
    check_child(&child);
}

// ---- gets

static const char colour_id[] = "gen/colour", sampler_id[] = "gen/sampler";

// The buffer's data: green, at every load.
static void load_colour(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->buffer_create(res, COG_GFX_BUFFER_UNIFORM, (cog_bytes){green, 16});
}

static void load_sampler(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->sampler_create(res, &(cog_gfx_sampler_desc){});
}

// Steps until the file system holds a read.
static void step_until_read(void) {
    while (!held_count()) CHECK(platform_api->test_step());
}

static void step_until_ready(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
}

static void getting(void) {
    serve(FILES({colour_id, "colour"}), true);
    cog_gfx_buffer colour = gfx_api->buffer_get(colour_id);
    CHECK_EQ_UINT(core_api->resource_id(colour_id).id, colour.id);
    drawn.draws[0] = (typeof(drawn.draws[0])){vertex_buffer(left), colour};
    drawn.count = 1;
    CHECK(settle((cog_gfx_buffer){}));
    // Drawing nothing, and logging nothing, until the loader has created it.
    step_until_read();
    PROBE(LEFT(MAGENTA));
    answer_held();
    step_until_ready(colour_id);
    PROBE(LEFT(GREEN));
    // Unloaded, it draws nothing; got again, it loads into the same handle.
    core_api->resources_unload((const char *[]){colour_id}, 1);
    PROBE(LEFT(MAGENTA));
    CHECK_EQ_UINT(colour.id, gfx_api->buffer_get(colour_id).id);
    step_until_read();
    answer_held();
    step_until_ready(colour_id);
    PROBE(LEFT(GREEN));
    // An id holding a sampler.
    gfx_api->sampler_get(sampler_id);
    step_until_ready(sampler_id);
    CHECK_EQ_UINT(0, gfx_api->buffer_get(sampler_id).id);
}

BODY(getting)

TEST_CHILD(gets_a_buffer) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register(colour_id, COG_LOADER_READ_FILE, load_colour, nullptr);
    core_api->loader_register(sampler_id, 0, load_sampler, nullptr);
    platform_api->on_render(render, nullptr);
    run_offscreen(body_getting);
}

TEST(a_get_gives_a_handle_at_once_drawing_nothing_until_loaded_the_same_once_loaded_again_and_0_for_another_type) {
    struct test_child child;
    SPAWN(gets_a_buffer, &child);
    CHECK_EQ_INT(0, child.exit_code);
    char refused[160];
    snprintf(refused, sizeof refused, "ERROR: gfx_api->buffer_get: \"%s\" holds a sampler, not a buffer\n", sampler_id);
    CHECK_EQ_STR(refused, after_version(&child));
}

// ---- destroys

static void destroying(void) {
    // Before any render: never made.
    uint32_t made = __atomic_load_n(&cog_gfx_gpu_buffers_made, __ATOMIC_RELAXED);
    gfx_api->buffer_destroy(uniform_buffer(red));
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(made, __atomic_load_n(&cog_gfx_gpu_buffers_made, __ATOMIC_RELAXED));
    // Right after a draw that used it: the draw stands, and its GPU buffer goes at step 2 of the next frame.
    cog_gfx_buffer colour = uniform_buffer(red);
    drawn.draws[0] = (typeof(drawn.draws[0])){vertex_buffer(left), colour};
    drawn.count = 1;
    CHECK(settle(colour));
    uint32_t released = __atomic_load_n(&cog_gfx_gpu_buffers_released, __ATOMIC_RELAXED);
    drawn.destroy_first = true;
    PROBE(LEFT(RED), RIGHT(MAGENTA));
    CHECK_EQ_UINT(released, drawn.released_in_frame);
    CHECK_EQ_UINT(released, __atomic_load_n(&cog_gfx_gpu_buffers_released, __ATOMIC_RELAXED));
    // Later uses: nothing drawn, each logged as stale.
    PROBE(LEFT(MAGENTA));
    CHECK_EQ_UINT(released + 1, __atomic_load_n(&cog_gfx_gpu_buffers_released, __ATOMIC_RELAXED));
    gfx_api->buffer_update(colour, 0, (cog_bytes){green, 16});
    gfx_api->buffer_destroy(colour);
}

BODY(destroying)

TEST_CHILD(destroys_buffers) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    run_offscreen(body_destroying);
}

TEST(a_buffer_destroyed_right_after_a_draw_leaves_it_drawn_goes_after_the_frame_and_its_handle_goes_stale) {
    struct test_child child;
    SPAWN(destroys_buffers, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *logs = after_version(&child);
    static const char *const stale[] = {"gfx_api->set_binding", "gfx_api->buffer_update", "gfx_api->buffer_destroy"};
    for (size_t i = 0; i < sizeof stale / sizeof stale[0]; i++) {
        char expected[64];
        snprintf(expected, sizeof expected, "ERROR: %s: resource 0x", stale[i]);
        CHECK(strstr(logs, expected));
    }
    CHECK(strstr(logs, " is stale\n"));
}

// ---- updates held while loading and reloading

static const char held_id[] = "gen/held";

// The buffer's data: black, at every load.
static void load_held(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->buffer_create(res, COG_GFX_BUFFER_UNIFORM, (cog_bytes){black, 16});
}

static void holding(void) {
    serve(FILES({held_id, "colour"}), true);
    cog_gfx_buffer colour = gfx_api->buffer_get(held_id);
    drawn.draws[0] = (typeof(drawn.draws[0])){vertex_buffer(left), colour};
    drawn.count = 1;
    CHECK(settle((cog_gfx_buffer){}));
    step_until_read();
    // Into a handle holding nothing yet: red, then green over its second float, in order, over the loader's black.
    gfx_api->buffer_update(colour, 0, (cog_bytes){red, 16});
    gfx_api->buffer_update(colour, 4, (cog_bytes){&green[1], 4});
    answer_held();
    step_until_ready(held_id);
    PROBE(LEFT(YELLOW));
    // Lost, as with the device, and reloading: blue waits for the reload's black.
    core_api->resource_lost(colour.id, core_api->resource_object(colour.id, &cog_gfx_buffer_resource, "test", nullptr, nullptr));
    core_api->resource_reload(held_id);
    gfx_api->buffer_update(colour, 8, (cog_bytes){&blue[2], 4});
    step_until_read();
    answer_held();
    step_until_ready(held_id);
    PROBE(LEFT(BLUE));
}

BODY(holding)

TEST_CHILD(updates_a_loading_buffer) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register(held_id, COG_LOADER_READ_FILE, load_held, nullptr);
    platform_api->on_render(render, nullptr);
    run_offscreen(body_holding);
}

TEST(updates_to_a_buffer_still_loading_or_reloading_are_held_and_applied_after_its_loaders_data_in_order) {
    struct test_child child;
    SPAWN(updates_a_loading_buffer, &child);
    check_child(&child);
}

