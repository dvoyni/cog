// The bytes gfx holds on the GPU with profiling on (architecture.md, Memory), read through core_api's list alone, each
// child stepping offscreen, whose target is not in them: textures' by their format, size, layers, mips and samples, one
// following the screen as it is resized; buffers', the uniforms' and a readback's among them; an atlas's as it grows;
// each what it was before once destroyed; and through a device loss, less what was lost, until it is made again.

#include "cog.h"
#include "gfx/blocks.h"
#include "gfx/builtin/gpu.h"
#include "metrics.h"
#include "run.h"
#include "test.h"

static cog_render_fn render;

// Runs check as the body, stepping a 64 by 48 target with profiling on.
static void (*check_running)(void);

static int body_running(void *) {
    check_running();
    return 0;
}

static void run_profiling(void (*check)(void)) {
    test_register_builtins();
    cog_core_metrics_register();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    check_running = check;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 48}}, body_running, nullptr));
}

// Steps, then checks the bytes the frame left standing.
static void check_bytes_after_step(uint64_t textures, uint64_t buffers) {
    platform_api->test_step();
    cog_metric_value texture_bytes = find_metric("cog.gfx.texture_bytes");
    cog_metric_value buffer_bytes = find_metric("cog.gfx.buffer_bytes");
    CHECK_EQ_UINT(textures, (uint64_t)texture_bytes.value);
    CHECK_EQ_UINT(buffers, (uint64_t)buffer_bytes.value);
    CHECK(!texture_bytes.name || texture_bytes.stands);
    CHECK(!buffer_bytes.name || buffer_bytes.stands);
}

static void check_texture(cog_gfx_texture_desc desc, uint64_t bytes) {
    cog_gfx_texture texture = gfx_api->texture_create(core_api->new_resource_id(), &desc);
    check_bytes_after_step(bytes, 0);
    gfx_api->texture_destroy(texture);
    check_bytes_after_step(0, 0);
}

static void check_made_textures(void) {
    check_texture((cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {16, 4}, .mips = COG_GFX_ALL_MIPS},
                  4 * (16 * 4 + 8 * 2 + 4 + 2 + 1));
    check_texture((cog_gfx_texture_desc){
                      .type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_R8, .size = {8, 8}, .layers = 3},
                  3 * 8 * 8);
    // A 3D texture's depth halves with its sides.
    check_texture((cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_3D,
                                         .format = COG_GFX_FORMAT_R8,
                                         .size = {8, 8},
                                         .layers = 4,
                                         .mips = COG_GFX_ALL_MIPS},
                  8 * 8 * 4 + 4 * 4 * 2 + 2 * 2 + 1);
    check_texture((cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH24_STENCIL8,
                                         .size = {10, 10},
                                         .samples = 4,
                                         .render_target = true},
                  4 * 4 * 10 * 10);
    // A mip smaller than a block takes a whole one.
    for (uint32_t i = 0; i < compressed_format_count; i++) {
        const compressed_format *format = &compressed_formats[i];
        if (format->block != 4 || !gfx_api->is_format_supported(format->format)) continue;
        check_texture((cog_gfx_texture_desc){.format = format->format, .size = {8, 8}, .mips = COG_GFX_ALL_MIPS},
                      (4 + 1 + 1 + 1) * format->block_bytes);
        break;
    }

    cog_gfx_texture_desc following = {.format = COG_GFX_FORMAT_RGBA8, .render_target = true};
    gfx_api->texture_create(core_api->new_resource_id(), &following);
    check_bytes_after_step(4 * 64 * 48, 0);
    platform_api->test_window_resize((cog_size){20, 30});
    check_bytes_after_step(4 * 20 * 30, 0);
}

TEST_CHILD(makes_textures) {
    run_profiling(check_made_textures);
}

TEST(texture_bytes_are_the_layers_mips_and_samples_of_what_is_made_and_go_as_it_is_destroyed_or_resized) {
    struct test_child child;
    SPAWN(makes_textures, &child);
    check_child(&child);
}

static cog_gfx_buffer read_buffer;
static cog_gfx_readback readback;

static void render_reading(void *, cog_gfx_texture) {
    if (!read_buffer.id || readback.id) return;
    readback = gfx_api->read_buffer(read_buffer, 0, 8);
    static const cog_vec4 white = {1, 1, 1, 1};
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = {&white, sizeof white}});
}

static void check_made_buffers(void) {
    // Rounded up to 4 bytes, as the device has it.
    cog_gfx_buffer buffer =
        gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, (cog_bytes){"0123456789", 10});
    check_bytes_after_step(0, 12);
    // The staging buffer stands until its copy has landed, and the uniforms' block for good.
    cog_gfx_readbacks_held = true;
    read_buffer = buffer;
    check_bytes_after_step(0, 12 + 8 + cog_gfx_uniform_block_size);
    cog_gfx_readbacks_held = false;
    check_bytes_after_step(0, 12 + cog_gfx_uniform_block_size);
    CHECK_EQ_INT(COG_GFX_READBACK_READY, gfx_api->readback_poll(readback));
    gfx_api->buffer_destroy(buffer);
    check_bytes_after_step(0, cog_gfx_uniform_block_size);
}

TEST_CHILD(makes_buffers) {
    render = render_reading;
    run_profiling(check_made_buffers);
}

TEST(buffer_bytes_are_the_buffers_made_with_the_uniforms_and_a_readbacks_until_it_lands) {
    struct test_child child;
    SPAWN(makes_buffers, &child);
    check_child(&child);
}

static cog_gfx_texture lost_texture;
static cog_gfx_buffer lost_buffer;
static bool heard_loss;

static void make_lost(cog_resource texture, cog_resource buffer) {
    cog_gfx_texture_desc desc = {.format = COG_GFX_FORMAT_RGBA8, .size = {4, 4}};
    lost_texture = gfx_api->texture_create(texture, &desc);
    lost_buffer = gfx_api->buffer_create(buffer, COG_GFX_BUFFER_STORAGE, (cog_bytes){"01234567", 8});
}

static void hear_loss(void *) {
    heard_loss = true;
}

static void check_loss(void) {
    // Two pages, each filled by a sprite, the second one's growing the texture.
    static const uint8_t sprite[60 * 60];
    constexpr uint64_t page_bytes = 64 * 64;
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 64});
    gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(sprite), (cog_size){60, 60}, nullptr);
    check_bytes_after_step(page_bytes, 0);
    gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(sprite), (cog_size){60, 60}, nullptr);
    check_bytes_after_step(2 * page_bytes, 0);
    make_lost(core_api->new_resource_id(), core_api->new_resource_id());
    check_bytes_after_step(2 * page_bytes + 64, 8);

    // The atlas is made again with the device, and what the game made once the game makes it.
    gfx_api->on_lost(hear_loss, nullptr);
    platform_api->test_lose_device();
    while (!heard_loss) platform_api->test_step();
    check_bytes_after_step(2 * page_bytes, 0);
    make_lost((cog_resource){lost_texture.id}, (cog_resource){lost_buffer.id});
    check_bytes_after_step(2 * page_bytes + 64, 8);

    gfx_api->texture_destroy(lost_texture);
    gfx_api->buffer_destroy(lost_buffer);
    gfx_api->atlas_destroy(atlas);
    check_bytes_after_step(0, 0);
}

TEST_CHILD(loses_the_device) {
    run_profiling(check_loss);
}

TEST(a_lost_devices_bytes_go_and_come_back_as_its_atlas_and_the_games_own_are_made_again) {
    struct test_child child;
    SPAWN(loses_the_device, &child);
    check_child(&child);
}
