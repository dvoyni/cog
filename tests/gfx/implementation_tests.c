// gfx through its api alone, on each implementation in turn, builtin's and headless's, to check that they agree: the
// target's size and format, followed as the screen is resized, and vsync on, whatever is asked, with no window; passes,
// draws, dispatches and reads drawn silently, or refused with the same errors; and a loss, after which an id's buffer
// reloads into its handle and what the game made waits for the lost event to make it again; and compressed textures,
// taken in whole blocks of their format and refused otherwise (api.md, gfx; architecture.md, Headless gfx and Testing).
// Each runs in a child, stepping offscreen but for the compressed ones, which need no device.

#include "cog.h"
#include "gfx/blocks.h"
#include "gfx/compose.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// Runs check as the body on the gfx register_gfx registers, rendering with render, in a 64 by 48 target.
static void (*check_running)(void);

static int body_running(void *) {
    check_running();
    return 0;
}

static void run_on(void (*register_gfx)(void), cog_render_fn render, void (*check)(void)) {
    compose_with_gfx(register_gfx);
    test_get_apis();
    CHECK_EQ_INT(COG_GFX_FORMAT_NONE, gfx_api->get_screen_format());
    platform_api->on_render(render, nullptr);
    check_running = check;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 48}}, body_running, nullptr));
}

// Makes a RGBA8 texture of desc's other fields.
static cog_gfx_texture create_texture(cog_gfx_texture_desc desc) {
    desc.format = COG_GFX_FORMAT_RGBA8;
    return gfx_api->texture_create(core_api->new_resource_id(), &desc);
}

// ---- The target, and what follows the screen

static struct {
    cog_size target, given; // gfx_api->target_size and the target's own size, in the render callback
    uint32_t renders;
} seen;

static void render_seeing(void *, cog_gfx_texture target) {
    seen.renders++;
    seen.target = gfx_api->target_size();
    seen.given = gfx_api->texture_get_size(target);
    CHECK(gfx_api->rendering());
}

static void check_sizes(int32_t w, int32_t h, cog_gfx_texture half) {
    CHECK_EQ_INT(w, seen.target.w);
    CHECK_EQ_INT(h, seen.target.h);
    CHECK_EQ_INT(w, seen.given.w);
    CHECK_EQ_INT(h, seen.given.h);
    CHECK_EQ_INT(w / 2, gfx_api->texture_get_size(half).w);
    CHECK_EQ_INT(h / 2, gfx_api->texture_get_size(half).h);
}

static void check_target(void) {
    CHECK(gfx_api->has_device());
    cog_gfx_format format = gfx_api->get_screen_format();
    CHECK(format == COG_GFX_FORMAT_BGRA8_SRGB || format == COG_GFX_FORMAT_RGBA8_SRGB);
    CHECK(!gfx_api->rendering());
    CHECK_EQ_INT(0, gfx_api->target_size().w);
    cog_gfx_texture half = create_texture((cog_gfx_texture_desc){.screen_scale = 0.5f, .render_target = true});
    gfx_api->set_vsync(false);
    CHECK(platform_api->test_step());
    CHECK(gfx_api->is_vsync_on());
    CHECK_EQ_UINT(1, seen.renders);
    check_sizes(64, 48, half);
    platform_api->test_window_resize((cog_size){20, 30});
    CHECK(platform_api->test_step());
    check_sizes(20, 30, half);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(3, seen.renders);
}

TEST_CHILD(target_on_builtin) {
    run_on(cog_gfx_builtin_register, render_seeing, check_target);
}

TEST_CHILD(target_on_headless) {
    run_on(cog_gfx_headless_register, render_seeing, check_target);
}

TEST(the_target_and_what_follows_it_have_the_screens_size_on_builtin_and_on_headless) {
    struct test_child child;
    SPAWN(target_on_builtin, &child);
    check_child(&child);
    SPAWN(target_on_headless, &child);
    check_child(&child);
}

// ---- Passes, draws, dispatches and reads

static const char draw_wgsl[] = "@group(0) @binding(0) var<uniform> color: vec4f;\n"
                                "@group(0) @binding(1) var picture: texture_2d<f32>;\n"
                                "@vertex fn vs(@location(0) p: vec2f) -> @builtin(position) vec4f { return vec4f(p, 0, 1); }\n"
                                "@fragment fn fs() -> @location(0) vec4f {\n"
                                "    return color * textureLoad(picture, vec2i(0), 0);\n"
                                "}\n";
static const char dispatch_wgsl[] = "@group(1) @binding(0) var<storage, read_write> counts: array<u32>;\n"
                                    "@compute @workgroup_size(1) fn cs() { counts[0] = 1; }\n";

static struct {
    cog_gfx_pipeline pipeline, compute;
    cog_gfx_buffer vertices, indices, storage;
    cog_gfx_texture picture, target, small;
    bool wanted; // the next render makes the calls
    cog_gfx_readback reads[2];
    cog_gfx_readback_state states[2];
} calls;

static const cog_vec4 white = {1, 1, 1, 1};

// Everything a draw of the pipeline needs, its pipeline apart.
static void set_all(cog_gfx_texture picture) {
    gfx_api->set_vertex_buffers(&calls.vertices, 1);
    gfx_api->set_index_buffer(calls.indices, COG_GFX_INDEX_U16);
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = {&white, sizeof white}});
    gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.texture = picture});
}

// Each call refused logs why, in this order.
static void make_refused_calls(cog_gfx_texture target) {
    gfx_api->pass_end();
    gfx_api->draw(0, 3, 0, 1);
    gfx_api->dispatch(1, 1, 1);
    gfx_api->set_pipeline(calls.pipeline);
    gfx_api->dispatch(1, 1, 1);
    gfx_api->set_pipeline(calls.compute);
    gfx_api->dispatch(1, 1, 1);
    gfx_api->set_group(1, &(cog_gfx_bind){.buffer = calls.storage}, 1);
    gfx_api->dispatch(65536, 1, 1);
    gfx_api->dispatch_indirect(calls.storage, 0);

    gfx_api->pass_begin(nullptr);
    gfx_api->pass_end();
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = calls.picture}});
    gfx_api->pass_end();
    gfx_api->pass_begin(&(cog_gfx_pass){.color = {{.texture = calls.target}, {.texture = calls.small}}});
    gfx_api->pass_end();

    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = calls.target}});
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
    gfx_api->draw(0, 3, 0, 1);
    gfx_api->set_pipeline(calls.compute);
    gfx_api->set_pipeline(calls.pipeline);
    gfx_api->draw(0, 3, 0, 1);
    gfx_api->set_vertex_buffers(&calls.vertices, 1);
    gfx_api->draw(0, 3, 0, 1);
    set_all(calls.target);
    gfx_api->draw(0, 3, 0, 1);
    gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.buffer = calls.storage});
    gfx_api->draw(0, 3, 0, 1);
    set_all(calls.picture);
    gfx_api->draw(1, 3, 0, 1);
    gfx_api->draw_indexed(2, 3, 0, 1);
    gfx_api->draw_indirect(calls.storage, 0);
    gfx_api->draw_indexed_indirect(calls.storage, 0);
    gfx_api->set_index_buffer(calls.vertices, COG_GFX_INDEX_U16);
    gfx_api->draw_indexed(0, 3, 0, 1);
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = {nullptr, 4}});
    gfx_api->set_viewport((cog_rect){0, 0, 33, 32});
    gfx_api->set_scissor((cog_rect){-1, 0, 1, 1});
    gfx_api->dispatch(1, 1, 1);
    CHECK_EQ_UINT(0, gfx_api->read_texture(calls.picture, nullptr).id);
    CHECK_EQ_UINT(0, gfx_api->read_buffer(calls.storage, 0, 4).id);
    gfx_api->pass_end();

    CHECK_EQ_UINT(0, gfx_api->read_texture(calls.picture, &(cog_gfx_texture_region){.mip = 1}).id);
    CHECK_EQ_UINT(0, gfx_api->read_texture(calls.picture, &(cog_gfx_texture_region){.x = 1, .size = {2, 2}}).id);
    CHECK_EQ_UINT(0, gfx_api->read_buffer(calls.storage, 2, 4).id);
    CHECK_EQ_UINT(0, gfx_api->read_buffer(calls.storage, 12, 8).id);
}

static const char refusals[] =
    "ERROR: gfx_api->pass_end: no pass is begun\n"
    "ERROR: gfx_api->draw: valid only inside a pass: begin one first\n"
    "ERROR: gfx_api->dispatch: no pipeline is set\n"
    "ERROR: gfx_api->dispatch: the pipeline is a render one, which draws inside passes\n"
    "ERROR: gfx_api->dispatch: the binding \"counts\" at group 1, binding 0 is not set\n";

// The calls an implementation takes, each logging nothing: two passes, the second left open for the frame's end, draws
// set and not, a dispatch, and two reads.
static void make_good_calls(cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = calls.target}});
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8, gfx_api->pass_targets().color[0]);
    gfx_api->set_pipeline(calls.pipeline);
    set_all(calls.picture);
    gfx_api->set_viewport((cog_rect){0, 0, 32, 32});
    gfx_api->set_scissor((cog_rect){1, 1, 30, 30});
    gfx_api->draw(0, 3, 0, 1);
    gfx_api->draw_indexed(0, 3, 0, 2);
    gfx_api->pass_end();
    CHECK_EQ_INT(COG_GFX_FORMAT_NONE, gfx_api->pass_targets().color[0]);
    gfx_api->set_pipeline(calls.compute);
    gfx_api->set_group(1, &(cog_gfx_bind){.buffer = calls.storage}, 1);
    gfx_api->dispatch(1, 1, 1);
    calls.reads[0] = gfx_api->read_texture(target, nullptr);
    calls.reads[1] = gfx_api->read_buffer(calls.storage, 4, 8);
    for (int i = 0; i < 2; i++) calls.states[i] = gfx_api->readback_poll(calls.reads[i]);
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
}

static void (*make_calls)(cog_gfx_texture target);

static void render_calling(void *, cog_gfx_texture target) {
    if (!calls.wanted) return;
    calls.wanted = false;
    make_calls(target);
}

static bool settle(cog_gfx_pipeline pipeline) {
    while (gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_READY;
}

static void create_all(void) {
    static const float vertices[] = {-1, -1, 1, -1, 0, 1};
    static const uint16_t indices[] = {0, 1, 2, 0};
    static const uint32_t counts[4];
    static const uint8_t pixels[2 * 2 * 4];
    calls.vertices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
    calls.indices =
        gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDEX, (cog_bytes){indices, 6});
    calls.storage = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, COG_BYTES(counts));
    calls.picture = create_texture((cog_gfx_texture_desc){.size = {2, 2}, .data = COG_BYTES(pixels)});
    calls.target = create_texture((cog_gfx_texture_desc){.size = {32, 32}, .render_target = true});
    calls.small = create_texture((cog_gfx_texture_desc){.size = {16, 16}, .render_target = true});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), draw_wgsl, nullptr, 0);
    cog_gfx_shader dispatched = gfx_api->shader_create(core_api->new_resource_id(), dispatch_wgsl, nullptr, 0);
    calls.pipeline = gfx_api->pipeline_create(
        core_api->new_resource_id(),
        &(cog_gfx_pipeline_desc){.shader = shader,
                                 .vertex = "vs",
                                 .fragment = "fs",
                                 .buffers[0] = {.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}},
                                 .color[0] = COG_GFX_FORMAT_RGBA8});
    calls.compute = gfx_api->pipeline_create(core_api->new_resource_id(),
                                             &(cog_gfx_pipeline_desc){.shader = dispatched, .compute = "cs"});
}

static void check_calls(void (*made)(cog_gfx_texture target)) {
    create_all();
    CHECK(settle(calls.pipeline) && settle(calls.compute));
    make_calls = made;
    calls.wanted = true;
    CHECK(platform_api->test_step());
    CHECK(!calls.wanted);
}

static void check_refused_calls(void) {
    check_calls(make_refused_calls);
}

static void check_good_calls(void) {
    check_calls(make_good_calls);
    for (int i = 0; i < 2; i++) {
        CHECK(calls.reads[i].id);
        CHECK_EQ_INT(COG_GFX_READBACK_PENDING, calls.states[i]);
        while (gfx_api->readback_poll(calls.reads[i]) == COG_GFX_READBACK_PENDING) CHECK(platform_api->test_step());
        gfx_api->readback_close(calls.reads[i]);
    }
}

TEST_CHILD(refused_calls_on_builtin) {
    run_on(cog_gfx_builtin_register, render_calling, check_refused_calls);
}

TEST_CHILD(refused_calls_on_headless) {
    run_on(cog_gfx_headless_register, render_calling, check_refused_calls);
}

TEST(passes_draws_dispatches_and_reads_refused_log_the_same_errors_on_builtin_and_on_headless) {
    struct test_child builtin, headless;
    SPAWN(refused_calls_on_builtin, &builtin);
    CHECK_EQ_INT(0, builtin.exit_code);
    CHECK(strstr(after_version(&builtin), refusals) == after_version(&builtin));
    CHECK(strstr(after_version(&builtin), "gfx_api->read_buffer: a range of 8 bytes at 12 runs past the buffer's 16\n"));
    SPAWN(refused_calls_on_headless, &headless);
    CHECK_EQ_INT(0, headless.exit_code);
    CHECK_EQ_STR(after_version(&builtin), after_version(&headless));
}

TEST_CHILD(good_calls_on_builtin) {
    run_on(cog_gfx_builtin_register, render_calling, check_good_calls);
}

TEST_CHILD(good_calls_on_headless) {
    run_on(cog_gfx_headless_register, render_calling, check_good_calls);
}

TEST(passes_draws_dispatches_and_reads_taken_log_nothing_on_builtin_and_on_headless) {
    struct test_child child;
    SPAWN(good_calls_on_builtin, &child);
    check_child(&child);
    SPAWN(good_calls_on_headless, &child);
    check_child(&child);
}

// ---- A loss

static struct {
    uint32_t events, loads, reloads;
    cog_gfx_texture texture; // the game's own, made again by the lost event
} loss;

static void load_buffer(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool reload) {
    loss.loads++;
    loss.reloads += reload;
    gfx_api->buffer_create(res, COG_GFX_BUFFER_STORAGE, (cog_bytes){"0123", 4});
}

static void make_texture(void) {
    if (!loss.texture.id) loss.texture.id = core_api->new_resource_id().id;
    gfx_api->texture_create((cog_resource){loss.texture.id},
                            &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {2, 2}});
}

static void hear_loss(void *) {
    loss.events++;
    make_texture();
}

static void check_loss(void) {
    static const char id[] = "implementation/buffer";
    core_api->loader_register(id, 0, load_buffer, nullptr);
    gfx_api->on_lost(hear_loss, nullptr);
    uint64_t count = 0;
    CHECK(!gfx_api->lost_since(&count));
    make_texture();
    cog_gfx_buffer buffer = gfx_api->buffer_get(id);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(loss.texture));
    gfx_api->lose_device();
    // Taken at a later frame's acquire, after which the texture waits for the event.
    while (!gfx_api->lost_since(&count)) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, loss.events);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(loss.texture));
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, loss.events);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING ||
           gfx_api->texture_get_state(loss.texture) == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(loss.texture));
    CHECK_EQ_UINT(buffer.id, gfx_api->buffer_get(id).id);
    CHECK_EQ_UINT(2, loss.loads);
    CHECK_EQ_UINT(1, loss.reloads);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, loss.events);
    CHECK(!gfx_api->lost_since(&count));
}

static void render_nothing(void *, cog_gfx_texture) {}

TEST_CHILD(loss_on_builtin) {
    run_on(cog_gfx_builtin_register, render_nothing, check_loss);
}

TEST_CHILD(loss_on_headless) {
    run_on(cog_gfx_headless_register, render_nothing, check_loss);
}

TEST(a_lost_device_reloads_an_ids_buffer_and_calls_the_lost_event_once_on_builtin_and_on_headless) {
    struct test_child child;
    SPAWN(loss_on_builtin, &child);
    check_child(&child);
    SPAWN(loss_on_headless, &child);
    check_child(&child);
}

// ---- Compressed formats, in whole blocks of their own

// Whether the call just made was refused with error, saying so if not.
static bool refused_with(const char *call, const char *error) {
    char expected[256];
    snprintf(expected, sizeof expected, "gfx_api->%s: %s", call, error);
    if (!strcmp(expected, core_api->get_last_error())) return true;
    printf("refused with \"%s\", not \"%s\"\n", core_api->get_last_error(), expected);
    return false;
}

// Checks that a texture of desc in format is refused, naming format's name after what, then rest.
static void check_desc_refused(const compressed_format *format, cog_gfx_texture_desc desc, const char *what,
                               const char *rest) {
    char error[160];
    snprintf(error, sizeof error, "%s %s%s", what, format->name, rest);
    desc.format = format->format;
    CHECK_EQ_UINT(0, gfx_api->texture_create(core_api->new_resource_id(), &desc).id);
    CHECK(refused_with("texture_create", error));
}

// Checks that an update of texture's region with size bytes is refused with error.
static void check_update_refused(cog_gfx_texture texture, cog_gfx_texture_region region, size_t size,
                                 const char *error) {
    static const uint8_t bytes[max_blocks_bytes];
    gfx_api->texture_update(texture, &region, (cog_bytes){bytes, size});
    CHECK(refused_with("texture_update", error));
}

// A texture of two blocks by two takes its blocks' data, and mips whose last ends inside a block; sizes, regions and
// data off its blocks are refused, naming them.
static void check_blocks(const compressed_format *format) {
    static const uint8_t bytes[max_blocks_bytes];
    int32_t block = format->block;
    cog_size whole = {2 * block, 2 * block};
    size_t block_bytes = format->block_bytes;
    char error[160], blocks[48], before[256];
    snprintf(before, sizeof before, "%s", core_api->get_last_error());
    snprintf(blocks, sizeof blocks, "%dx%d blocks of %s", (int)block, (int)block, format->name);

    cog_gfx_texture texture = gfx_api->texture_create(
        core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = format->format,
                                                             .size = whole,
                                                             .mips = COG_GFX_ALL_MIPS,
                                                             .data = {bytes, 4 * block_bytes}});
    CHECK(texture.id != 0);
    gfx_api->texture_update(texture, &(cog_gfx_texture_region){.x = block, .y = block, .size = {block, block}},
                            (cog_bytes){bytes, block_bytes});
    gfx_api->texture_update(texture, &(cog_gfx_texture_region){.mip = 2}, (cog_bytes){bytes, block_bytes});
    gfx_api->texture_update(texture, &(cog_gfx_texture_region){.mip = 2, .size = {block, block}},
                            (cog_bytes){bytes, block_bytes});
    // Nothing above failed.
    CHECK_EQ_STR(before, core_api->get_last_error());

    snprintf(error, sizeof error, "region {2, 0, %d, %d} is not whole %s", (int)block, (int)block, blocks);
    check_update_refused(texture, (cog_gfx_texture_region){.x = 2, .size = {block, block}}, block_bytes, error);
    snprintf(error, sizeof error, "region {0, 0, %d, 2} is not whole %s", (int)block, blocks);
    check_update_refused(texture, (cog_gfx_texture_region){.size = {block, 2}}, block_bytes, error);
    snprintf(error, sizeof error, "region {0, 0, %d, %d} is outside mip 2's {%d, %d} in %s", (int)whole.w, (int)whole.h,
             (int)block / 2, (int)block / 2, blocks);
    check_update_refused(texture, (cog_gfx_texture_region){.mip = 2, .size = whole}, 4 * block_bytes, error);
    snprintf(error, sizeof error, "data is 1 bytes, not the %zu of the region's {%d, %d} in %s", 4 * block_bytes,
             (int)whole.w, (int)whole.h, blocks);
    check_update_refused(texture, (cog_gfx_texture_region){}, 1, error);
    gfx_api->texture_generate_mips(texture);
    snprintf(error, sizeof error, "the texture is %s, a compressed format, whose mips are not generated", format->name);
    CHECK(refused_with("texture_generate_mips", error));
    gfx_api->texture_destroy(texture);

    snprintf(error, sizeof error, "size {%d, %d} is not whole %dx%d blocks of", (int)block + 2, (int)block, (int)block,
             (int)block);
    check_desc_refused(format, (cog_gfx_texture_desc){.size = {block + 2, block}}, error, "");
    snprintf(error, sizeof error, "data is 1 bytes, not the %zu of {%d, %d} pixels in %dx%d blocks of", 4 * block_bytes,
             (int)whole.w, (int)whole.h, (int)block, (int)block);
    check_desc_refused(format, (cog_gfx_texture_desc){.size = whole, .data = {bytes, 1}}, error, "");
}

// No render target, storage, multisampled or 3D texture, and no atlas cog packs, is compressed.
static void check_uses(const compressed_format *format) {
    cog_size size = {format->block, format->block};
    check_desc_refused(format, (cog_gfx_texture_desc){.size = size, .render_target = true}, "render_target is set for",
                       ", a compressed format");
    check_desc_refused(format, (cog_gfx_texture_desc){.size = size, .storage = true}, "storage is set for",
                       ", a compressed format");
    check_desc_refused(format, (cog_gfx_texture_desc){.size = size, .samples = 4}, "samples is 4 for",
                       ", a compressed format");
    check_desc_refused(format, (cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_3D, .size = size}, "type is 3D for",
                       ", a compressed format");
    CHECK_EQ_UINT(0, gfx_api->atlas_create(core_api->new_resource_id(),
                                           &(cog_gfx_atlas_desc){.format = format->format}).id);
    CHECK(refused_with("atlas_create", "format is compressed or depth, not uncompressed"));
}

// Checks every compressed format on the gfx register_gfx registers.
static void check_compressed_on(void (*register_gfx)(void)) {
    compose_with_gfx(register_gfx);
    test_get_apis();
    for (uint32_t i = 0; i < compressed_format_count; i++) {
        check_blocks(&compressed_formats[i]);
        check_uses(&compressed_formats[i]);
    }
}

TEST_CHILD(compressed_on_builtin) {
    check_compressed_on(cog_gfx_builtin_register);
}

TEST_CHILD(compressed_on_headless) {
    check_compressed_on(cog_gfx_headless_register);
}

TEST(compressed_textures_take_whole_blocks_of_their_format_and_refuse_all_else_the_same_on_builtin_and_on_headless) {
    struct test_child builtin, headless;
    SPAWN(compressed_on_builtin, &builtin);
    CHECK_EQ_INT(0, builtin.exit_code);
    SPAWN(compressed_on_headless, &headless);
    CHECK_EQ_INT(0, headless.exit_code);
}
