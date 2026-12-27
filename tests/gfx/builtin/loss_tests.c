// Device loss (api.md, Handles and formats, Tests; architecture.md, Resources, Device loss; Window events and
// lifecycle; Testing): each in a child stepping a cog_test_run, offscreen but for the window's own test,
// platform_api->test_lose_device losing the device at the next step, from the body or a worker's job; a loader's texture,
// sampler, buffer, shader, and render and compute pipelines requested again into their handles and drawing again;
// unmanaged ones lost until gfx_api->on_lost creates them again into their handles; the event once, before the update,
// with no frame rendered for the loss; an id holding only CPU data not requested again; a readback pending at the loss
// failing; a texture's and a buffer's updates lost with the device, and one made again in gfx_api->on_lost kept over
// its reload; bindings with a data binding, a pass into a render target, an indexed strip, an indirect draw from
// dispatched arguments and an image decoding across the loss, each drawing or landing again; an atlas written as the
// device is lost; a render target following the screen, made again at the screen's size; the window's surface
// configured again; and no device made again ending the process with 1.

#include "core/builtin/core.h"
#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"
#include "gfx/images.h"
#include "gfx/builtin/lacks.h"
#include "gfx/resources.h"
#include "gfx/served.h"
#include "platform_calls.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static const char quad_wgsl[] = "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
                                "@group(0) @binding(1) var nearest: sampler;\n"
                                "struct Out { @builtin(position) position: vec4f, @location(0) uv: vec2f }\n"
                                "@vertex fn vs(@location(0) position: vec2f, @location(1) uv: vec2f) -> Out {\n"
                                "    return Out(vec4f(position, 0, 1), uv);\n"
                                "}\n"
                                "@fragment fn fs(in: Out) -> @location(0) vec4f {\n"
                                "    return textureSample(picture, nearest, in.uv);\n"
                                "}\n"
                                "@compute @workgroup_size(1) fn cs() {}\n";

// The quad: two triangles over the middle half of a 20 by 20 target, each side of its texels 5 pixels, top left first.
static const float vertices[] = {
    -0.5f, 0.5f, 0, 0, 0.5f, 0.5f, 1, 0, -0.5f, -0.5f, 0, 1,
    0.5f, 0.5f, 1, 0, 0.5f, -0.5f, 1, 1, -0.5f, -0.5f, 0, 1,
};

// A 2 by 2 RGBA8 texture: red, green on top, blue, yellow below.
static const uint8_t texels[] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 0, 255};

static const cog_gfx_texture_desc texels_desc = {
    .format = COG_GFX_FORMAT_RGBA8,
    .size = {2, 2},
    .data = {texels, sizeof texels},
};

static const cog_gfx_sampler_desc nearest = {
    .filter = COG_GFX_FILTER_NEAREST,
    .mip_filter = COG_GFX_FILTER_NEAREST,
    .address = COG_GFX_ADDRESS_CLAMP,
};

static cog_gfx_pipeline_desc quad_desc(cog_gfx_shader shader) {
    return (cog_gfx_pipeline_desc){
        .shader = shader,
        .vertex = "vs",
        .fragment = "fs",
        .buffers[0] = {.stride = 16,
                       .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}, {1, COG_GFX_VERTEX_FLOAT32X2, 8}}},
        .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
    };
}

// What the render callback draws: the quad from these handles, cleared magenta around it.
static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_buffer vertices;
    cog_gfx_texture texture;
    cog_gfx_sampler sampler;
    cog_gfx_shader shader;
} quad;

// Appends letter to heard, a string of 64 bytes, while it has room.
static void hear(char heard[64], char letter) {
    size_t at = strlen(heard);
    if (at + 1 < 64) heard[at] = letter;
}

// The calls made in order, a letter each: U for an update, L for the lost event, R for a render. On the web, where the
// new device comes after some steps, however many, updates one after another are one U.
static char calls[64];

static void call(char letter) {
#if defined(__wasm__)
    const size_t length = strlen(calls);
    if (letter == 'U' && length && calls[length - 1] == 'U') return;
#endif
    hear(calls, letter);
}

static void render_quad(void *, cog_gfx_texture target) {
    call('R');
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (quad.pipeline.id) {
        gfx_api->set_pipeline(quad.pipeline);
        gfx_api->set_vertex_buffers(&quad.vertices, 1);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = quad.texture});
        gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.sampler = quad.sampler});
        gfx_api->draw(0, 6, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

static void update(void *) {
    call('U');
}

static void lost(void *);

// Runs body with render, offscreen in a 20 by 20 target or in a 320 by 240 window, hearing the updates and the lost
// event, failing the child if cog_test_run does.
static void run_with(cog_render_fn render, cog_test_fn body, bool windowed) {
    platform_api->on_render(render, nullptr);
    platform_api->on_update(update, nullptr);
    gfx_api->on_lost(lost, nullptr);
    cog_test_desc desc = {.offscreen = !windowed, .size = windowed ? (cog_size){320, 240} : (cog_size){20, 20}};
    CHECK_EQ_INT(0, cog_test_run(&desc, body, nullptr));
}

static void run_offscreen(cog_test_fn body) {
    run_with(render_quad, body, false);
}

#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Clear magenta, in BGRA order, as the target reads it.
#define MAGENTA {255, 0, 255, 255}

#define ALL_CLEAR {7, 7, MAGENTA}, {12, 7, MAGENTA}, {7, 12, MAGENTA}, {12, 12, MAGENTA}, {0, 0, MAGENTA}

// Each texel's colour at its quadrant's centre, in BGRA order, and the clear colour around the quad.
#define QUAD_DRAWN                                                                                                     \
    {7, 7, {0, 0, 255, 255}}, {12, 7, {0, 255, 0, 255}}, {7, 12, {255, 0, 0, 255}}, {12, 12, {0, 255, 255, 255}},     \
        {0, 0, MAGENTA}

// Steps while pipeline reads PENDING: false if the engine quits first.
static bool settle(cog_gfx_pipeline pipeline) {
    while (gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

// The lost event's calls, and what it then does.
static uint32_t losses;
static void (*on_lost)(void);

static void lost(void *) {
    call('L');
    losses++;
    if (on_lost) on_lost();
}

// Loses the device, and steps until its lost event has come, however many steps the new device takes: natively the
// step after the loss's, on the web some later. False if the engine quits first.
static bool lose_and_wait(void) {
    uint32_t before = losses;
    platform_api->test_lose_device();
    while (losses == before)
        if (!platform_api->test_step()) return false;
    return true;
}

// ---- a loader's resources requested again into their handles

// The loader's calls, and the work its reload holds open until the body lets it go, so the reload is seen in flight.
static struct {
    uint32_t calls;
    uint64_t res;
    bool reload;
    cog_resource_request *held;
} loader;

static void load_quad(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool reload) {
    loader.calls++;
    loader.res = res.id;
    loader.reload = reload;
    if (reload) loader.held = cog_resource_work_hold();
    cog_gfx_shader shader = gfx_api->shader_create(core_api->resource_id("loss/quad#shader"), quad_wgsl, nullptr, 0);
    gfx_api->texture_create(core_api->resource_id("loss/quad#texture"), &texels_desc);
    gfx_api->sampler_create(core_api->resource_id("loss/quad#sampler"), &nearest);
    gfx_api->buffer_create(core_api->resource_id("loss/quad#vertices"), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
    cog_gfx_pipeline_desc desc = quad_desc(shader);
    gfx_api->pipeline_create(res, &desc);
    cog_gfx_pipeline_desc compute = {.shader = shader, .compute = "cs"};
    gfx_api->pipeline_create(core_api->resource_id("loss/quad#compute"), &compute);
}

// The progress events heard: L for loading, D for done, a run of loading events heard as one L. Each update while an id
// loads sends one, however many steps the device takes to answer, so a letter each would fill the string and the next
// done event would go unheard.
static char progress[64];

static void heard_progress(void *, bool loading, float) {
    size_t length = strlen(progress);
    if (!loading || !length || progress[length - 1] != 'L') hear(progress, loading ? 'L' : 'D');
}

// How many done events were heard.
static int heard_done(void) {
    int count = 0;
    for (const char *c = progress; *c; c++) count += *c == 'D';
    return count;
}

// Whether heard is loading then done, count times over.
static bool loaded_then_done(const char *heard, int count) {
    for (int i = 0; i < count; i++) {
        if (heard[0] != 'L' || heard[1] != 'D') return false;
        heard += 2;
    }
    return !*heard;
}

// Steps until id reads READY: false if the engine quits first.
static bool settle_id(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

static void reloading_a_loaders_resources(void) {
    core_api->loader_register("loss/quad", 0, load_quad, nullptr);
    core_api->on_resource_progress(heard_progress, nullptr);
    const char *id = "loss/quad";
    core_api->resources_load(&id, 1);
    quad.pipeline.id = core_api->resource_id(id).id;
    quad.shader.id = core_api->resource_id("loss/quad#shader").id;
    quad.texture.id = core_api->resource_id("loss/quad#texture").id;
    quad.sampler.id = core_api->resource_id("loss/quad#sampler").id;
    quad.vertices.id = core_api->resource_id("loss/quad#vertices").id;
    CHECK(settle_id(id));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
    PROBE(QUAD_DRAWN);
    CHECK_EQ_UINT(1, loader.calls);
    CHECK(!loader.reload);

    // The done event is heard at the next update. Whether a loading event came before it depends on whether an update
    // ran while the first load was in flight, so only the reload's events, which the held read makes certain, are read.
    while (heard_done() < 1) CHECK(platform_api->test_step());
    size_t first_load = strlen(progress);
    // The lost event comes after the loss has asked for the reload, which then reads PENDING until it is let go.
    CHECK(lose_and_wait());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state(id));
    while (!loader.held) CHECK(platform_api->test_step());
    // An update sees the reload in flight before it is let go.
    CHECK(platform_api->test_step());
    cog_resource_work_done(loader.held);
    CHECK(settle_id(id));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
    PROBE(QUAD_DRAWN);
    CHECK_EQ_UINT(2, loader.calls);
    CHECK(loader.reload);
    CHECK_EQ_UINT(quad.pipeline.id, loader.res);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(quad.shader));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(quad.texture));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(gfx_api->pipeline_get("loss/quad#compute")));
    // Loading while it reloads, then done.
    while (heard_done() < 2) CHECK(platform_api->test_step());
    CHECK(loaded_then_done(progress + first_load, 1));
    CHECK_EQ_UINT(1, losses);
}

BODY(reloading_a_loaders_resources)

TEST_CHILD(reloads_a_loaders_resources) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_reloading_a_loaders_resources);
}

TEST(a_loaders_texture_sampler_buffer_shader_and_pipeline_keep_their_handles_and_draw_again_after_a_loss) {
    struct test_child child;
    SPAWN(reloads_a_loaders_resources, &child);
    check_child(&child);
}

// ---- unmanaged resources lost until the lost event creates them again

// The shader the quad is made from.
static const char *quad_source = quad_wgsl;

// Creates the quad's resources into their handles, new ones at first.
static void make_unmanaged(void) {
    if (!quad.shader.id) {
        quad.shader.id = core_api->new_resource_id().id;
        quad.pipeline.id = core_api->new_resource_id().id;
        quad.texture.id = core_api->new_resource_id().id;
        quad.sampler.id = core_api->new_resource_id().id;
        quad.vertices.id = core_api->new_resource_id().id;
    }
    gfx_api->shader_create((cog_resource){quad.shader.id}, quad_source, nullptr, 0);
    cog_gfx_pipeline_desc desc = quad_desc(quad.shader);
    gfx_api->pipeline_create((cog_resource){quad.pipeline.id}, &desc);
    gfx_api->texture_create((cog_resource){quad.texture.id}, &texels_desc);
    gfx_api->sampler_create((cog_resource){quad.sampler.id}, &nearest);
    gfx_api->buffer_create((cog_resource){quad.vertices.id}, COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
}

static void making_unmanaged_ones_again(void) {
    make_unmanaged();
    CHECK(settle(quad.pipeline));
    PROBE(QUAD_DRAWN);

    // Not made again: drawn with, they draw nothing, silently, and stay lost.
    CHECK(lose_and_wait());
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, losses);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->pipeline_get_state(quad.pipeline));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(quad.texture));
    PROBE(ALL_CLEAR);

    // Made again by the lost event, into the same handles, they draw again.
    cog_gfx_pipeline before = quad.pipeline;
    on_lost = make_unmanaged;
    CHECK(lose_and_wait());
    CHECK(settle(quad.pipeline));
    CHECK_EQ_UINT(2, losses);
    CHECK_EQ_UINT(before.id, quad.pipeline.id);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(quad.pipeline));
    PROBE(QUAD_DRAWN);

    // Made again, each is live: a second create into its handle is refused, as for any live resource.
    CHECK_EQ_UINT(0, gfx_api->texture_create((cog_resource){quad.texture.id}, &texels_desc).id);
    CHECK(strstr(core_api->get_last_error(), "holds a texture already"));
}

BODY(making_unmanaged_ones_again)

TEST_CHILD(makes_unmanaged_ones_again) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_making_unmanaged_ones_again);
}

TEST(unmanaged_resources_draw_nothing_after_a_loss_until_the_lost_event_creates_them_again_into_their_handles) {
    struct test_child child;
    SPAWN(makes_unmanaged_ones_again, &child);
    const char *output = after_version(&child);
    CHECK_EQ_INT(0, child.exit_code);
    // The refused create alone is logged.
    CHECK(strstr(output, "ERROR: gfx_api->texture_create: ") == output);
    const char *end = strstr(output, " holds a texture already\n");
    CHECK(end);
    CHECK_EQ_STR("", end + strlen(" holds a texture already\n"));
}

// ---- a readback pending at the loss

static struct {
    bool wanted;
    cog_gfx_readback readback;
} reading;

static void render_reading(void *, cog_gfx_texture target) {
    render_quad(nullptr, target);
    if (!reading.wanted) return;
    reading.wanted = false;
    reading.readback = gfx_api->read_texture(target, nullptr);
}

static void failing_a_pending_readback(void) {
    make_unmanaged();
    CHECK(settle(quad.pipeline));
    // Its copy held back unmapped, the readback is still pending as the device is lost.
    cog_gfx_readbacks_held = true;
    reading.wanted = true;
    // A frame asked for and closed before it is drawn is not copied, as the one staging buffer below shows.
    gfx_api->readback_close(gfx_api->read_frame());
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_GFX_READBACK_PENDING, gfx_api->readback_poll(reading.readback));
    CHECK_EQ_UINT(1, cog_gfx_staging_buffer_count());
    // And a frame asked for that none has drawn yet.
    cog_gfx_readback frame_readback = gfx_api->read_frame();
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_GFX_READBACK_FAILED, gfx_api->readback_poll(reading.readback));
    CHECK_EQ_UINT(0, cog_gfx_staging_buffer_count());
    CHECK_EQ_UINT(0, gfx_api->readback_get_data(reading.readback).size);
    gfx_api->readback_close(reading.readback);
    CHECK_EQ_INT(COG_GFX_READBACK_FAILED, gfx_api->readback_poll(frame_readback));
    gfx_api->readback_close(frame_readback);
}

BODY(failing_a_pending_readback)

TEST_CHILD(fails_a_pending_readback) {
    test_register_builtins();
    test_get_apis();
    run_with(render_reading, body_failing_a_pending_readback, false);
}

TEST(a_readback_pending_at_the_loss_reads_failed_and_logs_nothing) {
    struct test_child child;
    SPAWN(fails_a_pending_readback, &child);
    check_child(&child);
}

// ---- the lost event: once, before the update, with no frame rendered for the loss

static void calling_the_lost_event_once(void) {
    make_unmanaged();
    CHECK(settle(quad.pipeline));
    on_lost = make_unmanaged;
    memset(calls, 0, sizeof calls);
    CHECK(lose_and_wait());
    // The loss's steps update and render nothing until the new device has come, natively the loss's own alone; the next
    // delivers the event before its update, then renders.
    CHECK_EQ_STR("ULUR", calls);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, losses);
}

BODY(calling_the_lost_event_once)

TEST_CHILD(calls_the_lost_event_once) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_calling_the_lost_event_once);
}

TEST(the_lost_event_is_called_once_before_the_next_update_and_no_frame_renders_for_the_loss) {
    struct test_child child;
    SPAWN(calls_the_lost_event_once, &child);
    check_child(&child);
}

// ---- a loss asked for from a worker's job

static bool lose_from_job(void *, uint32_t) {
    platform_api->test_lose_device();
    return true;
}

static void losing_from_a_job(void) {
    make_unmanaged();
    CHECK(settle(quad.pipeline));
    on_lost = make_unmanaged;
    // Where there are workers, one runs it, the main thread waiting on its being done.
    cog_job job = core_api->job_run(lose_from_job, nullptr, 1, COG_JOB_HIGH);
    if (core_api->job_get_worker_count())
        while (!core_api->job_is_done(job)) {}
    else
        core_api->job_wait(job);
    core_api->job_release(job);
    while (!losses) CHECK(platform_api->test_step());
    CHECK(settle(quad.pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(quad.pipeline));
    PROBE(QUAD_DRAWN);
    CHECK_EQ_UINT(1, losses);
}

BODY(losing_from_a_job)

TEST_CHILD(loses_from_a_job) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_losing_from_a_job);
}

TEST(a_loss_asked_for_from_a_job_on_a_worker_loses_the_device_at_the_next_step) {
    struct test_child child;
    SPAWN(loses_from_a_job, &child);
    check_child(&child);
}

// ---- an id holding only CPU data is not requested again

static uint32_t data_loads;

static void load_data(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    data_loads++;
    core_api->data_create(res, COG_BYTES(texels));
}

static void keeping_cpu_data(void) {
    core_api->loader_register("loss/data", 0, load_data, nullptr);
    const char *id = "loss/data";
    core_api->resources_load(&id, 1);
    CHECK(settle_id(id));
    platform_api->test_lose_device();
    // The new device comes at once natively, some steps later on the web.
    while (losses < 1) CHECK(platform_api->test_step());
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, losses);
    CHECK_EQ_UINT(1, data_loads);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
    cog_bytes data = core_api->data_get(id);
    CHECK_EQ_UINT(sizeof texels, data.size);
    CHECK(memcmp(data.ptr, texels, sizeof texels) == 0);
}

BODY(keeping_cpu_data)

TEST_CHILD(keeps_cpu_data) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_keeping_cpu_data);
}

TEST(an_id_holding_only_cpu_data_is_not_requested_again_after_a_loss) {
    struct test_child child;
    SPAWN(keeps_cpu_data, &child);
    check_child(&child);
}

// ---- a managed texture's updates: lost with the device, and one made again in the lost event kept over its reload

static const uint8_t white[16] = {255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255};
static const uint8_t green[16] = {0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255};

static void load_picture(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->texture_create(res, &texels_desc);
}

// The picture's handle, and its read: asked for, then started by the render callback.
static struct {
    cog_gfx_texture texture;
    bool wanted;
    cog_gfx_readback readback;
} picture;

static void render_picture(void *, cog_gfx_texture) {
    if (!picture.wanted) return;
    picture.wanted = false;
    picture.readback = gfx_api->read_texture(picture.texture, nullptr);
}

// Whether the picture reads back size bytes of expected, read at the next render.
static bool picture_reads_bytes(const uint8_t *expected, size_t size) {
    picture.wanted = true;
    while (picture.wanted || gfx_api->readback_poll(picture.readback) == COG_GFX_READBACK_PENDING)
        if (!platform_api->test_step()) return false;
    cog_bytes data = gfx_api->readback_get_data(picture.readback);
    bool same = data.size == size && memcmp(data.ptr, expected, size) == 0;
    gfx_api->readback_close(picture.readback);
    return same;
}

// Whether the picture, 2 by 2 texels, reads back expected.
static bool picture_reads(const uint8_t expected[16]) {
    return picture_reads_bytes(expected, 16);
}

static void update_green(void) {
    gfx_api->texture_update(picture.texture, nullptr, COG_BYTES(green));
}

static void updating_a_reloading_texture(void) {
    serve(FILES({"loss/picture", "-"}), false);
    core_api->loader_register("loss/picture", COG_LOADER_READ_FILE, load_picture, nullptr);
    picture.texture = gfx_api->texture_get("loss/picture");
    CHECK(settle_id("loss/picture"));
    CHECK(picture_reads(texels));
    gfx_api->texture_update(picture.texture, nullptr, COG_BYTES(white));
    CHECK(picture_reads(white));

    // Its update is lost with the device: it comes back as its loader makes it.
    CHECK(lose_and_wait());
    CHECK(settle_id("loss/picture"));
    CHECK(picture_reads(texels));

    // Updated in the lost event while its reload's file is still read, the update is held, and lands after its data.
    gfx_api->texture_update(picture.texture, nullptr, COG_BYTES(white));
    CHECK(picture_reads(white));
    served.later = true;
    on_lost = update_green;
    platform_api->test_lose_device();
    while (losses < 2 || !held_count()) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("loss/picture"));
    answer_held();
    CHECK(settle_id("loss/picture"));
    CHECK(picture_reads(green));
}

BODY(updating_a_reloading_texture)

TEST_CHILD(updates_a_reloading_texture) {
    test_register_builtins();
    test_get_apis();
    run_with(render_picture, body_updating_a_reloading_texture, false);
}

TEST(a_managed_textures_update_is_lost_with_the_device_and_one_made_in_the_lost_event_lands_after_its_reload) {
    struct test_child child;
    SPAWN(updates_a_reloading_texture, &child);
    check_child(&child);
}

// ---- no device made again

static void failing_to_make_the_device_again(void) {
    make_unmanaged();
    CHECK(settle(quad.pipeline));
    cog_gfx_device_failure = "forced by a test";
    platform_api->test_lose_device();
    platform_api->test_step();
#if defined(__wasm__)
    // The web asks for the device once the new adapter has come, some steps later.
    while (platform_api->test_step()) {}
#endif
    CHECK(!"the step asking for the device again returned");
}

BODY(failing_to_make_the_device_again)

TEST_CHILD(fails_to_make_the_device_again) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_failing_to_make_the_device_again);
}

TEST(a_lost_device_that_cannot_be_made_again_logs_why_and_exits_with_1) {
    struct test_child child;
    SPAWN(fails_to_make_the_device_again, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_run: the lost GPU device cannot be made again: forced by a test\n", after_version(&child));
}

// ---- the window's surface configured again on the new device

static cog_vec4 window_clear;

static void render_window(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = window_clear}});
    gfx_api->pass_end();
    probe_read(target);
}

// A 320 by 240 window has at least as many pixels at any scale.
#define WINDOW_CLEARED(r, g, b)                                                                                        \
    {0, 0, {SCREEN_BYTES(r, g, b)}}, {319, 239, {SCREEN_BYTES(r, g, b)}}, {160, 120, {SCREEN_BYTES(r, g, b)}}

static void presenting_the_window_again(void) {
    window_clear = (cog_vec4){1, 0, 0, 1};
    PROBE(WINDOW_CLEARED(255, 0, 0));
    CHECK(lose_and_wait());
    window_clear = (cog_vec4){0, 1, 0, 1};
    PROBE(WINDOW_CLEARED(0, 255, 0));
    CHECK_EQ_UINT(1, losses);
}

BODY(presenting_the_window_again)

TEST_CHILD(presents_the_window_again) {
    test_register_builtins();
    test_get_apis();
    run_with(render_window, body_presenting_the_window_again, true);
}

TEST(a_windows_surface_is_configured_again_on_the_new_device_and_presents_after_a_loss) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN_DRAWN(presents_the_window_again, &child);
    check_child(&child);
}

// ---- bindings, a data binding among them, drawing again: the uniform memory and the cached bind groups made again

// The quad's texture times a tint, a data binding of group 1.
static const char tinted_wgsl[] = "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
                                  "@group(0) @binding(1) var nearest: sampler;\n"
                                  "@group(1) @binding(0) var<uniform> tint: vec4f;\n"
                                  "struct Out { @builtin(position) position: vec4f, @location(0) uv: vec2f }\n"
                                  "@vertex fn vs(@location(0) position: vec2f, @location(1) uv: vec2f) -> Out {\n"
                                  "    return Out(vec4f(position, 0, 1), uv);\n"
                                  "}\n"
                                  "@fragment fn fs(in: Out) -> @location(0) vec4f {\n"
                                  "    return textureSample(picture, nearest, in.uv) * tint;\n"
                                  "}\n";

// Draws the quad tinted without red, its bindings set before its pipeline.
static void render_tinted(void *, cog_gfx_texture target) {
    static const float no_red[4] = {0, 1, 1, 1};
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = quad.texture});
    gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.sampler = quad.sampler});
    gfx_api->set_binding((cog_gfx_slot){1, 0}, (cog_gfx_bind){.data = COG_BYTES(no_red)});
    gfx_api->set_pipeline(quad.pipeline);
    gfx_api->set_vertex_buffers(&quad.vertices, 1);
    gfx_api->draw(0, 6, 0, 1);
    gfx_api->pass_end();
    probe_read(target);
}

// Red gone: black, green on top, blue, green below, in BGRA order.
#define TINTED                                                                                                         \
    {7, 7, {0, 0, 0, 255}}, {12, 7, {0, 255, 0, 255}}, {7, 12, {255, 0, 0, 255}}, {12, 12, {0, 255, 0, 255}},         \
        {0, 0, MAGENTA}

static void drawing_bindings_again(void) {
    quad_source = tinted_wgsl;
    on_lost = make_unmanaged;
    make_unmanaged();
    CHECK(settle(quad.pipeline));
    PROBE(TINTED);
    CHECK(cog_gfx_uniform_block_count() > 0);
    CHECK(cog_gfx_bind_group_count() > 0);
    // Uniform blocks or bind groups of the old device drawn with would log the device's errors, which fail the child.
    CHECK(lose_and_wait());
    CHECK(settle(quad.pipeline));
    PROBE(TINTED);
}

BODY(drawing_bindings_again)

TEST_CHILD(draws_bindings_again) {
    test_register_builtins();
    test_get_apis();
    run_with(render_tinted, body_drawing_bindings_again, false);
}

TEST(bindings_set_before_the_pipeline_a_data_binding_among_them_draw_again_after_a_loss) {
    struct test_child child;
    SPAWN(draws_bindings_again, &child);
    check_child(&child);
}

// ---- a pass onto a lost render target draws nothing, silently, until it is made again

static const cog_gfx_texture_desc target_desc = {.format = COG_GFX_FORMAT_RGBA8, .size = {2, 2}, .render_target = true};

static void make_target(void) {
    gfx_api->texture_create((cog_resource){picture.texture.id}, &target_desc);
}

// Clears the picture, a render target, to green in a pass of its own, then reads it as render_picture does.
static void render_into_target(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = picture.texture, .clear = {0, 1, 0, 1}}});
    gfx_api->pass_end();
    render_picture(nullptr, target);
}

static void passing_into_a_lost_target(void) {
    picture.texture.id = core_api->new_resource_id().id;
    make_target();
    CHECK(picture_reads(green));
    CHECK(lose_and_wait());
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(picture.texture));
    on_lost = make_target;
    CHECK(lose_and_wait());
    while (gfx_api->texture_get_state(picture.texture) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(picture_reads(green));
    CHECK_EQ_UINT(2, losses);
}

BODY(passing_into_a_lost_target)

TEST_CHILD(passes_into_a_lost_target) {
    test_register_builtins();
    test_get_apis();
    run_with(render_into_target, body_passing_into_a_lost_target, false);
}

TEST(a_pass_into_a_lost_render_target_draws_nothing_silently_until_the_lost_event_makes_it_again) {
    struct test_child child;
    SPAWN(passes_into_a_lost_target, &child);
    check_child(&child);
}

// ---- an indexed strip, index and indirect buffers, and a dispatch writing the arguments, drawing again

// A colour from a data binding.
static const char strip_wgsl[] = "@group(0) @binding(0) var<uniform> color: vec4f;\n"
                                 "@vertex fn vs(@location(0) p: vec2f) -> @builtin(position) vec4f {\n"
                                 "    return vec4f(p, 0, 1);\n"
                                 "}\n"
                                 "@fragment fn fs() -> @location(0) vec4f { return color; }\n";

// The arguments of a draw of 4 vertices from vertex 4, written by a dispatch.
static const char arguments_wgsl[] = "@group(0) @binding(0) var<storage, read_write> args: array<u32, 4>;\n"
                                     "@compute @workgroup_size(1) fn write() {\n"
                                     "    args[0] = 4u; args[1] = 1u; args[2] = 4u; args[3] = 0u;\n"
                                     "}\n";

// Strips of the left half, then of the right half: top left, top right, bottom left, bottom right.
static const float halves[] = {-1, 1, 0, 1, -1, -1, 0, -1, 0, 1, 1, 1, 0, -1, 1, -1};
static const uint16_t strip_indices[] = {0, 1, 2, 3};

// Whether the device makes indirect buffers: where it lacks them, the indexed strip alone is drawn, with no arguments
// buffer, dispatch or indirect draw.
static bool strip_draws_indirect;

static void load_strip(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->resource_id("loss/strip#shader"), strip_wgsl, nullptr, 0);
    gfx_api->buffer_create(core_api->resource_id("loss/strip#vertices"), COG_GFX_BUFFER_VERTEX, COG_BYTES(halves));
    gfx_api->buffer_create(core_api->resource_id("loss/strip#indices"), COG_GFX_BUFFER_INDEX, COG_BYTES(strip_indices));
    if (strip_draws_indirect)
        gfx_api->buffer_create(core_api->resource_id("loss/strip#arguments"),
                               COG_GFX_BUFFER_INDIRECT | COG_GFX_BUFFER_STORAGE, (cog_bytes){nullptr, 16});
    gfx_api->pipeline_create(res, &(cog_gfx_pipeline_desc){
                                      .shader = shader,
                                      .vertex = "vs",
                                      .fragment = "fs",
                                      .buffers[0] = {.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}},
                                      .primitive = COG_GFX_TRIANGLE_STRIP,
                                      .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
                                  });
    cog_gfx_shader arguments =
        gfx_api->shader_create(core_api->resource_id("loss/strip#arguments_shader"), arguments_wgsl, nullptr, 0);
    gfx_api->pipeline_create(core_api->resource_id("loss/strip#write"),
                             &(cog_gfx_pipeline_desc){.shader = arguments, .compute = "write"});
}

static void set_color(cog_vec4 color) {
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = {&color, sizeof color}});
}

// The dispatch writes the arguments; the left half is drawn red as an indexed strip, the right half green as a strip
// whose arguments the dispatch wrote.
static void render_strips(void *, cog_gfx_texture target) {
    cog_gfx_buffer vertices = {core_api->resource_id("loss/strip#vertices").id};
    cog_gfx_buffer arguments = {core_api->resource_id("loss/strip#arguments").id};
    if (strip_draws_indirect) {
        gfx_api->set_pipeline((cog_gfx_pipeline){core_api->resource_id("loss/strip#write").id});
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = arguments});
        gfx_api->dispatch(1, 1, 1);
    }
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    gfx_api->set_pipeline((cog_gfx_pipeline){core_api->resource_id("loss/strip").id});
    gfx_api->set_vertex_buffers(&vertices, 1);
    gfx_api->set_index_buffer((cog_gfx_buffer){core_api->resource_id("loss/strip#indices").id}, COG_GFX_INDEX_U16);
    set_color((cog_vec4){1, 0, 0, 1});
    gfx_api->draw_indexed(0, 4, 0, 1);
    if (strip_draws_indirect) {
        set_color((cog_vec4){0, 1, 0, 1});
        gfx_api->draw_indirect(arguments, 0);
    }
    gfx_api->pass_end();
    probe_read(target);
}

// The left half red, and the right half green, or the clear where the device lacks indirect buffers.
#define HALVES {5, 10, {0, 0, 255, 255}}, right_half()

static probe_point right_half(void) {
    return strip_draws_indirect ? (probe_point){15, 10, {0, 255, 0, 255}} : (probe_point){15, 10, {255, 0, 255, 255}};
}

static void drawing_strips_again(void) {
    strip_draws_indirect = makes_indirect_buffers();
    core_api->loader_register("loss/strip", 0, load_strip, nullptr);
    const char *id = "loss/strip";
    core_api->resources_load(&id, 1);
    CHECK(settle_id(id));
    PROBE(HALVES);
    CHECK(lose_and_wait());
    CHECK(settle_id(id));
    PROBE(HALVES);
    CHECK_EQ_UINT(1, losses);
}

BODY(drawing_strips_again)

TEST_CHILD(draws_strips_again) {
    test_register_builtins();
    test_get_apis();
    run_with(render_strips, body_drawing_strips_again, false);
}

TEST(an_indexed_strip_and_an_indirect_draw_a_dispatch_wrote_the_arguments_of_draw_again_after_a_loss) {
    struct test_child child;
    SPAWN(draws_strips_again, &child);
    CHECK_CHILD_OR_SKIP(&child);
}

// ---- an image texture decoding across a loss: uploaded and its mips made on the new device

// rgba_png's 4 by 4 RGBA bytes, which run 1, 4, 7, ... as i * 3 + 1.
static void rgba_png_bytes(uint8_t bytes[64]) {
    for (int i = 0; i < 64; i++) bytes[i] = (uint8_t)(i * 3 + 1);
}

static void decoding_across_a_loss(void) {
    uint8_t expected[64];
    rgba_png_bytes(expected);
    // Decoded, uploaded and its mips made on the first device, whose mip objects a loss then releases.
    picture.texture = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(rgba_png),
                                                    &(cog_gfx_image_desc){.linear = true});
    while (gfx_api->texture_get_state(picture.texture) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(picture_reads_bytes(expected, sizeof expected));
    // Decoding while the device is lost, it lands on the new one.
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    picture.texture = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(rgba_png),
                                                    &(cog_gfx_image_desc){.linear = true});
    CHECK(lose_and_wait());
    CHECK_EQ_UINT(1, losses);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(picture.texture));
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    while (gfx_api->texture_get_state(picture.texture) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(picture.texture));
    CHECK(picture_reads_bytes(expected, sizeof expected));
}

BODY(decoding_across_a_loss)

TEST_CHILD(decodes_across_a_loss) {
    test_register_builtins();
    test_get_apis();
    run_with(render_picture, body_decoding_across_a_loss, false);
}

TEST(an_image_decoding_at_a_loss_is_uploaded_with_its_mips_on_the_new_device) {
    struct test_child child;
    SPAWN(decodes_across_a_loss, &child);
    check_child(&child);
}

// ---- a managed buffer's updates: lost with the device, and one made again in the lost event kept over its reload

static const uint32_t loaded[4] = {1, 2, 3, 4}, updated_once[4] = {5, 6, 7, 8}, updated_in_lost[4] = {9, 10, 11, 12};

static void load_numbers(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->buffer_create(res, COG_GFX_BUFFER_STORAGE, COG_BYTES(loaded));
}

// The numbers' buffer, and its read: asked for, then started by the render callback.
static struct {
    cog_gfx_buffer buffer;
    bool wanted;
    cog_gfx_readback readback;
} numbers;

static void render_numbers(void *, cog_gfx_texture) {
    if (!numbers.wanted) return;
    numbers.wanted = false;
    numbers.readback = gfx_api->read_buffer(numbers.buffer, 0, sizeof loaded);
}

// Whether the buffer reads back expected, read at the next render.
static bool numbers_read(const uint32_t expected[4]) {
    numbers.wanted = true;
    while (numbers.wanted || gfx_api->readback_poll(numbers.readback) == COG_GFX_READBACK_PENDING)
        if (!platform_api->test_step()) return false;
    cog_bytes data = gfx_api->readback_get_data(numbers.readback);
    bool same = data.size == sizeof loaded && memcmp(data.ptr, expected, sizeof loaded) == 0;
    gfx_api->readback_close(numbers.readback);
    return same;
}

static void update_numbers_in_lost(void) {
    gfx_api->buffer_update(numbers.buffer, 0, COG_BYTES(updated_in_lost));
}

static void updating_a_reloading_buffer(void) {
    serve(FILES({"loss/numbers", "-"}), false);
    core_api->loader_register("loss/numbers", COG_LOADER_READ_FILE, load_numbers, nullptr);
    numbers.buffer = gfx_api->buffer_get("loss/numbers");
    CHECK(settle_id("loss/numbers"));
    CHECK(numbers_read(loaded));
    gfx_api->buffer_update(numbers.buffer, 0, COG_BYTES(updated_once));
    CHECK(numbers_read(updated_once));

    // Its update is lost with the device: it comes back as its loader makes it.
    CHECK(lose_and_wait());
    CHECK(settle_id("loss/numbers"));
    CHECK(numbers_read(loaded));

    // Updated in the lost event while its reload's file is still read, the update is held, and lands after its data.
    gfx_api->buffer_update(numbers.buffer, 0, COG_BYTES(updated_once));
    CHECK(numbers_read(updated_once));
    served.later = true;
    on_lost = update_numbers_in_lost;
    platform_api->test_lose_device();
    while (losses < 2 || !held_count()) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("loss/numbers"));
    answer_held();
    CHECK(settle_id("loss/numbers"));
    CHECK(numbers_read(updated_in_lost));
}

BODY(updating_a_reloading_buffer)

TEST_CHILD(updates_a_reloading_buffer) {
    test_register_builtins();
    test_get_apis();
    run_with(render_numbers, body_updating_a_reloading_buffer, false);
}

TEST(a_managed_buffers_update_is_lost_with_the_device_and_one_made_in_the_lost_event_lands_after_its_reload) {
    struct test_child child;
    SPAWN(updates_a_reloading_buffer, &child);
    check_child(&child);
}

// ---- an atlas's layer written in the step its device is lost: no mips generated for the texture the loss released

static void writing_an_atlas_as_the_device_is_lost(void) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64, .mips = 3});
    uint8_t pixels[4 * 4 * 4];
    memset(pixels, 200, sizeof pixels);
    gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
    while (!cog_gfx_layer_mips_generated[0]) CHECK(platform_api->test_step());
    uint32_t generated = cog_gfx_layer_mips_generated[0];
    // Written at step 2 of the step whose acquire takes the loss, before any end of frame generates its mips.
    gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
    CHECK(lose_and_wait());
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, losses);
    CHECK_EQ_UINT(generated, cog_gfx_layer_mips_generated[0]);
}

BODY(writing_an_atlas_as_the_device_is_lost)

TEST_CHILD(writes_an_atlas_as_the_device_is_lost) {
    test_register_builtins();
    test_get_apis();
    run_with(render_picture, body_writing_an_atlas_as_the_device_is_lost, false);
}

TEST(an_atlas_layer_written_in_the_step_the_device_is_lost_has_no_mips_generated_on_the_released_texture) {
    struct test_child child;
    SPAWN(writes_an_atlas_as_the_device_is_lost, &child);
    check_child(&child);
}

// ---- a texture following the screen: lost with the device, followed no more, made again at the screen's size now

static cog_gfx_texture following;

static void make_following(void) {
    if (!following.id) following.id = core_api->new_resource_id().id;
    gfx_api->texture_create((cog_resource){following.id}, &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8,
                                                                                .screen_scale = 0.5f,
                                                                                .render_target = true});
}

// Whether the texture following the screen settles ready at w by h.
static bool following_is(int32_t w, int32_t h) {
    while (gfx_api->texture_get_state(following) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    cog_size size = gfx_api->texture_get_size(following);
    return gfx_api->texture_get_state(following) == COG_RESOURCE_READY && size.w == w && size.h == h;
}

static void making_a_screen_sized_target_again(void) {
    make_following();
    CHECK(following_is(10, 10));

    // Lost and not made again, it follows the screen no more: a resize makes nothing on the new device.
    platform_api->test_lose_device();
    while (losses < 1) CHECK(platform_api->test_step());
    uint32_t remakes = cog_gfx_screen_remakes;
    platform_api->test_window_resize((cog_size){40, 30});
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(remakes, cog_gfx_screen_remakes);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(following));

    // Made again by the lost event into its handle, it is the screen's size now, and follows it from then on alone.
    on_lost = make_following;
    platform_api->test_lose_device();
    while (losses < 2) CHECK(platform_api->test_step());
    CHECK(following_is(20, 15));
    platform_api->test_window_resize((cog_size){60, 40});
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(remakes + 1, cog_gfx_screen_remakes);
    CHECK(following_is(30, 20));
}

BODY(making_a_screen_sized_target_again)

TEST_CHILD(makes_a_screen_sized_target_again) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_making_a_screen_sized_target_again);
}

TEST(a_screen_sized_target_lost_follows_the_screen_no_more_and_made_again_in_the_lost_event_is_the_screens_size_now) {
    struct test_child child;
    SPAWN(makes_a_screen_sized_target_again, &child);
    check_child(&child);
}

// ---- gfx reaching platform through the registry

// Unmanaged resources made, their uploads queued, a texture of no size refused, a screen-sized target following the
// target, and a loss's event recorded, all through the counting platform.
static void reaching_a_counting_platform(void) {
    make_unmanaged();
    CHECK(settle(quad.pipeline));
    CHECK(TEST_PLATFORM_CALLS(loop_queue) > 0);
    int64_t checked = TEST_PLATFORM_CALLS(size_ok);
    CHECK(TEST_PLATFORM_CALLS(size_ok) > 0);
    gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {0, 4}});
    CHECK_EQ_INT(checked + 1, TEST_PLATFORM_CALLS(size_ok));
    cog_gfx_texture following = gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
        .format = COG_GFX_FORMAT_RGBA8, .render_target = true});
    CHECK(following.id);
    CHECK(platform_api->test_step());
    CHECK(TEST_PLATFORM_CALLS(window_reported_size) > 0);
    CHECK_EQ_INT(0, TEST_PLATFORM_CALLS(event_record));
    on_lost = make_unmanaged;
    CHECK(lose_and_wait());
    CHECK_EQ_INT(1, TEST_PLATFORM_CALLS(event_record));
    CHECK_EQ_UINT(1, losses);
}

BODY(reaching_a_counting_platform)

TEST_CHILD(reaches_a_counting_platform) {
    test_compose_counting_platform();
    run_offscreen(body_reaching_a_counting_platform);
}

TEST(a_platform_wrapped_after_the_builtins_sees_gfxs_queued_work_size_checks_screen_size_and_lost_event_reach_it) {
    struct test_child child;
    SPAWN(reaches_a_counting_platform, &child);
    const char *output = after_version(&child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(output, "ERROR: gfx_api->texture_create: {0, 4}: a side is 0 or less\n") == output);
}
