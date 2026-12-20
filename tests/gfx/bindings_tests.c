// Bindings (api.md, Drawing; architecture.md, Graphics, Bindings): binding calls refused outside the render callback,
// in this process; then, each in a child stepping an offscreen cog_test_run, a group set once serving draws with two
// pipelines and gone in the next pass, a thousand draws each with its own data, bind groups cached by layout and
// objects and dropped with them, draws and binds refused for what WebGPU would refuse, and textures of every type,
// multisampled, depth and storage drawing where their declarations match them and refused where they don't.

#include "gfx/gfx.h"
#include "gfx/gpu.h"
#include "cog.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

TEST(binding_calls_outside_the_render_callback_do_nothing_and_set_the_last_error_naming_them) {
    EXPECT_ERROR("cog_gfx_set_binding: valid only inside the render callback");
    EXPECT_ERROR("cog_gfx_set_group: valid only inside the render callback");
    cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = {"data", 4}});
    CHECK_EQ_STR("cog_gfx_set_binding: valid only inside the render callback", core_api->get_last_error());
    COG_GFX_SET_GROUP(0, {.data = {"data", 4}});
    CHECK_EQ_STR("cog_gfx_set_group: valid only inside the render callback", core_api->get_last_error());
}

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Runs body offscreen in a target of size, failing the child if cog_test_run does.
static void run_offscreen(cog_size size, cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = size}, body, nullptr));
}

// Steps while pipeline reads PENDING, as its shader is preprocessed in the background, reflected and compiled: false
// if the engine quits first.
static bool settle(cog_gfx_pipeline pipeline) {
    while (cog_gfx_pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!cog_test_step()) return false;
    return true;
}

// A pipeline from a new shader of wgsl, its vertex entry point vs and fragment entry point fragment, into the screen
// format, with no vertex buffers: its vertices come from its bindings.
static cog_gfx_pipeline make_pipeline(const char *wgsl, const char *fragment) {
    cog_gfx_shader shader = cog_gfx_shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
    return cog_gfx_pipeline_create(core_api->new_resource_id(), &(cog_gfx_pipeline_desc){
                                                              .shader = shader,
                                                              .vertex = "vs",
                                                              .fragment = fragment,
                                                              .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
                                                          });
}

// A rectangle in clip space, its corners top left (x0, y0) and bottom right (x1, y1), and a colour.
typedef struct quad {
    float x0, y0, x1, y1;
    cog_vec4 color;
} quad;

// The corners of a rectangle, as a quad's uniform struct gives them, drawn as two triangles of 6 vertices.
#define RECT_VS                                                                                                        \
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"                                    \
    "    let corner = array(vec2f(0, 0), vec2f(1, 0), vec2f(0, 1), vec2f(1, 0), vec2f(1, 1), vec2f(0, 1))[i];\n"     \
    "    return vec4f(mix(quad.rect.xy, quad.rect.zw, corner), 0, 1);\n"                                              \
    "}\n"

// A rectangle in its colour, both from its uniform struct.
static const char rect_wgsl[] = "struct Quad { rect: vec4f, color: vec4f }\n"
                                "@group(0) @binding(0) var<uniform> quad: Quad;\n" RECT_VS
                                "@fragment fn fs() -> @location(0) vec4f { return quad.color; }\n";

// The pixels of a target of width by height, from column x and row y, a w by h block of them, as a quad's rectangle.
static quad pixels(int32_t width, int32_t height, int32_t x, int32_t y, int32_t w, int32_t h, cog_vec4 color) {
    return (quad){-1 + 2.0f * x / width, 1 - 2.0f * y / height, -1 + 2.0f * (x + w) / width,
                  1 - 2.0f * (y + h) / height, color};
}

static cog_bytes quad_bytes(const quad *q) {
    return (cog_bytes){q, sizeof *q};
}

// Clear black, and the colours below, in BGRA order, as the target reads them.
#define BLACK {0, 0, 0, 255}
#define RED {0, 0, 255, 255}
#define GREEN {0, 255, 0, 255}
#define BLUE {255, 0, 0, 255}
#define WHITE {255, 255, 255, 255}
#define CYAN {255, 255, 0, 255}
#define MAGENTA {255, 0, 255, 255}

static void pass_begin(cog_gfx_texture target, bool keep) {
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 0, 1}, .keep = keep}});
}

// ---- group 0 set once serves two pipelines, and is gone in the next pass

// A texture sampled over a rectangle given in group 1; tinted, or inverted.
static const char sampled_wgsl[] = "struct Quad { rect: vec4f, color: vec4f }\n"
                                   "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
                                   "@group(0) @binding(1) var nearest: sampler;\n"
                                   "@group(1) @binding(0) var<uniform> quad: Quad;\n" RECT_VS
                                   "@fragment fn fs() -> @location(0) vec4f {\n"
                                   "    return textureSample(picture, nearest, vec2f(0.5)) * quad.color;\n"
                                   "}\n"
                                   "@fragment fn fs_inverted() -> @location(0) vec4f {\n"
                                   "    return vec4f(1 - textureSample(picture, nearest, vec2f(0.5)).rgb, 1);\n"
                                   "}\n";

static struct {
    cog_gfx_pipeline plain, inverted;
    cog_gfx_texture red;
    cog_gfx_sampler nearest;
    bool tried_missing;
    char missing[128];
} shared;

// Sets group 0 once, then draws the left half with one pipeline and the right with the other; then, once, a pass that
// keeps them draws the middle without group 0.
static void render_shared(void *, cog_gfx_texture target) {
    pass_begin(target, false);
    COG_GFX_SET_GROUP(0, {.texture = shared.red}, {.sampler = shared.nearest});
    quad left = pixels(20, 20, 0, 0, 10, 20, (cog_vec4){1, 1, 1, 1});
    quad right = pixels(20, 20, 10, 0, 10, 20, (cog_vec4){});
    cog_gfx_set_pipeline(shared.plain);
    cog_gfx_set_binding((cog_gfx_slot){1, 0}, (cog_gfx_bind){.data = quad_bytes(&left)});
    cog_gfx_draw(0, 6, 1);
    cog_gfx_set_pipeline(shared.inverted);
    cog_gfx_set_binding((cog_gfx_slot){1, 0}, (cog_gfx_bind){.data = quad_bytes(&right)});
    cog_gfx_draw(0, 6, 1);
    cog_gfx_pass_end();
    if (probe.wanted && !shared.tried_missing) {
        shared.tried_missing = true;
        pass_begin(target, true);
        quad middle = pixels(20, 20, 5, 5, 10, 10, (cog_vec4){1, 1, 1, 1});
        cog_gfx_set_pipeline(shared.plain);
        cog_gfx_set_binding((cog_gfx_slot){1, 0}, (cog_gfx_bind){.data = quad_bytes(&middle)});
        cog_gfx_draw(0, 6, 1);
        snprintf(shared.missing, sizeof shared.missing, "%s", core_api->get_last_error());
        cog_gfx_pass_end();
    }
    probe_read(target);
}

static void sharing_a_group(void) {
    shared.plain = make_pipeline(sampled_wgsl, "fs");
    shared.inverted = make_pipeline(sampled_wgsl, "fs_inverted");
    shared.red = cog_gfx_texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                                   .format = COG_GFX_FORMAT_RGBA8,
                                                                   .size = {1, 1},
                                                                   .data = {(uint8_t[]){255, 0, 0, 255}, 4},
                                                               });
    shared.nearest = cog_gfx_sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){});
    CHECK(settle(shared.plain) && settle(shared.inverted));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(shared.inverted));
    // Red on the left, its inverse on the right, and the middle drawn without group 0 left as they were.
    PROBE({2, 10, RED}, {7, 10, RED}, {12, 10, CYAN}, {17, 10, CYAN});
    CHECK(shared.tried_missing);
    CHECK_EQ_STR("cog_gfx_draw: the binding \"picture\" at group 0, binding 0 is not set", shared.missing);
}

BODY(sharing_a_group)

TEST_CHILD(shares_a_group) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_shared, nullptr);
    run_offscreen((cog_size){20, 20}, body_sharing_a_group);
}

TEST(a_group_set_once_serves_draws_with_two_pipelines_and_a_draw_in_the_next_pass_without_it_logs_the_missing_binding) {
    struct test_child child;
    SPAWN(shares_a_group, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_gfx_draw: the binding \"picture\" at group 0, binding 0 is not set\n",
                 after_version(&child));
}

// ---- a thousand draws, each with its own data

constexpr int32_t many_width = 40, many_height = 25, many = many_width * many_height;

static cog_gfx_pipeline many_pipeline;
static uint32_t many_blocks;

// The bytes draw i writes, red and green: distinct for each, and 8 apart, so each reads back exactly within 1.
static void many_bytes(int32_t i, uint8_t *red, uint8_t *green) {
    *red = (uint8_t)(i % 32 * 8);
    *green = (uint8_t)(i / 32 * 8);
}

// The linear value whose sRGB encoding is byte.
static float linear(uint8_t byte) {
    double encoded = byte / 255.0;
    return (float)(encoded <= 0.04045 ? encoded / 12.92 : pow((encoded + 0.055) / 1.055, 2.4));
}

// Each pixel drawn by a draw of its own, its colour in its data.
static void render_many(void *, cog_gfx_texture target) {
    pass_begin(target, false);
    cog_gfx_set_pipeline(many_pipeline);
    for (int32_t i = 0; i < many; i++) {
        uint8_t red, green;
        many_bytes(i, &red, &green);
        quad q = pixels(many_width, many_height, i % many_width, i / many_width, 1, 1,
                        (cog_vec4){linear(red), linear(green), 0, 1});
        cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = quad_bytes(&q)});
        cog_gfx_draw(0, 6, 1);
    }
    cog_gfx_pass_end();
    many_blocks = cog_gfx_uniform_block_count();
    probe_read(target);
}

static void drawing_many(void) {
    many_pipeline = make_pipeline(rect_wgsl, "fs");
    CHECK(settle(many_pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(many_pipeline));
    static probe_point points[many];
    for (int32_t i = 0; i < many; i++) {
        uint8_t red, green;
        many_bytes(i, &red, &green);
        points[i] = (probe_point){i % many_width, i / many_width, {0, green, red, 255}, 1};
    }
    CHECK(probe_check(points, many, __FILE__, __LINE__));
    // Each draw's data takes 256 bytes of a 64 KiB block.
    CHECK(many_blocks >= (uint32_t)many * cog_gfx_uniform_alignment / cog_gfx_uniform_block_size);
}

BODY(drawing_many)

TEST_CHILD(draws_many) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_many, nullptr);
    run_offscreen((cog_size){many_width, many_height}, body_drawing_many);
}

TEST(a_thousand_draws_in_a_frame_each_with_its_own_data_show_their_own_values_past_the_first_uniform_block) {
    struct test_child child;
    SPAWN(draws_many, &child);
    check_child(&child);
}

// ---- bind groups cached by layout and objects, and dropped with them

// A texture sampled, tinted, over a rectangle: all of it in group 0.
static const char tinted_wgsl[] = "struct Quad { rect: vec4f, color: vec4f }\n"
                                  "@group(0) @binding(0) var picture: texture_2d<f32>;\n"
                                  "@group(0) @binding(1) var nearest: sampler;\n"
                                  "@group(0) @binding(2) var<uniform> quad: Quad;\n" RECT_VS
                                  "@fragment fn fs() -> @location(0) vec4f {\n"
                                  "    return textureSample(picture, nearest, vec2f(0.5)) * quad.color;\n"
                                  "}\n";

static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_texture white, green;
    cog_gfx_sampler nearest;
    bool measured, released;
    // The bind groups cached in the measured frame: once the pipeline's are dropped, then after each step; and in the
    // frame after it, before it draws.
    uint32_t dropped, after_one, after_two, after_green, after_destroy, after_replace, after_redraw, after_release;
} cached;

static cog_gfx_texture one_texel(const uint8_t rgba[4]) {
    return cog_gfx_texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                             .format = COG_GFX_FORMAT_RGBA8,
                                                             .size = {1, 1},
                                                             .data = {rgba, 4},
                                                         });
}

// Replaces texture's GPU object with one of rgba.
static void replace(cog_gfx_texture texture, const uint8_t rgba[4]) {
    cog_resource_state state;
    cog_gfx_object *object = core_api->resource_object(texture.id, &cog_gfx_texture_resource, "replace", &state, nullptr);
    CHECK(object && state == COG_RESOURCE_READY);
    object->data = rgba;
    cog_gfx_unmake(object);
    char why[cog_gfx_why_size];
    CHECK(cog_gfx_make(object, why));
    object->data = nullptr;
}

// The top left quadrant tinted white and the top right magenta, from the white texture. Once, in the frame PROBE
// reads, with the pipeline's bind groups dropped first and counted after each step: the bottom left from the green
// texture, white; the green texture destroyed; the white one's GPU object replaced, red, and the top left drawn again.
// They are counted once more in the next frame, before it draws, once the green texture's release has run.
static void render_cached(void *, cog_gfx_texture target) {
    pass_begin(target, false);
    if (cog_gfx_pipeline_get_state(cached.pipeline) == COG_RESOURCE_READY) {
        if (cached.measured && !cached.released) {
            cached.released = true;
            cached.after_release = cog_gfx_bind_group_count();
        }
        bool measure = probe.wanted && !cached.measured;
        if (measure) {
            cached.measured = true;
            cog_gfx_bind_groups_forget_layout(cog_gfx_pipeline_ready(cached.pipeline, "render_cached")->gpu->groups[0]);
            cached.dropped = cog_gfx_bind_group_count();
        }
        quad top_left = pixels(20, 20, 0, 0, 10, 10, (cog_vec4){1, 1, 1, 1});
        quad top_right = pixels(20, 20, 10, 0, 10, 10, (cog_vec4){1, 0, 1, 1});
        quad bottom_left = pixels(20, 20, 0, 10, 10, 10, (cog_vec4){1, 1, 1, 1});
        cog_gfx_set_pipeline(cached.pipeline);
        COG_GFX_SET_GROUP(0, {.texture = cached.white}, {.sampler = cached.nearest}, {.data = quad_bytes(&top_left)});
        cog_gfx_draw(0, 6, 1);
        cached.after_one = cog_gfx_bind_group_count();
        cog_gfx_set_binding((cog_gfx_slot){0, 2}, (cog_gfx_bind){.data = quad_bytes(&top_right)});
        cog_gfx_draw(0, 6, 1);
        if (measure) {
            cached.after_two = cog_gfx_bind_group_count();
            COG_GFX_SET_GROUP(0, {.texture = cached.green}, {}, {.data = quad_bytes(&bottom_left)});
            cog_gfx_draw(0, 6, 1);
            cached.after_green = cog_gfx_bind_group_count();
            // Inside the render callback, the destroy applies to the handle at once, and its GPU object goes at step 2
            // of the next frame, once this frame's commands, which use it, are submitted.
            cog_gfx_texture_destroy(cached.green);
            cached.after_destroy = cog_gfx_bind_group_count();
            replace(cached.white, (uint8_t[]){255, 0, 0, 255});
            cached.after_replace = cog_gfx_bind_group_count();
            COG_GFX_SET_GROUP(0, {.texture = cached.white}, {}, {.data = quad_bytes(&top_left)});
            cog_gfx_draw(0, 6, 1);
            cached.after_redraw = cog_gfx_bind_group_count();
        }
    }
    cog_gfx_pass_end();
    probe_read(target);
}

static void caching_groups(void) {
    cached.pipeline = make_pipeline(tinted_wgsl, "fs");
    cached.white = one_texel((uint8_t[]){255, 255, 255, 255});
    cached.green = one_texel((uint8_t[]){0, 255, 0, 255});
    cached.nearest = cog_gfx_sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){});
    CHECK(settle(cached.pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(cached.pipeline));
    // The top left drawn white, then red over it once replaced; the top right before the replacing, magenta.
    PROBE({5, 5, RED}, {15, 5, MAGENTA}, {5, 15, GREEN}, {15, 15, BLACK});
    CHECK(cached.measured);
    CHECK_EQ_UINT(0, cached.dropped);
    // Two draws differing only in data share one bind group; the other texture makes a second.
    CHECK_EQ_UINT(1, cached.after_one);
    CHECK_EQ_UINT(1, cached.after_two);
    CHECK_EQ_UINT(2, cached.after_green);
    // Replacing the white texture's GPU object drops the bind group holding it at once, and the next draw makes one with
    // the new. Destroying the green one keeps the bind group holding it until its GPU object goes, at the next frame's
    // step 2.
    CHECK_EQ_UINT(2, cached.after_destroy);
    CHECK_EQ_UINT(1, cached.after_replace);
    CHECK_EQ_UINT(2, cached.after_redraw);
    // The next frames draw from the new one, and the green texture's bind group went with its release.
    PROBE({5, 5, RED}, {15, 5, RED}, {5, 15, BLACK});
    CHECK(cached.released);
    CHECK_EQ_UINT(1, cached.after_release);
}

BODY(caching_groups)

TEST_CHILD(caches_groups) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_cached, nullptr);
    run_offscreen((cog_size){20, 20}, body_caching_groups);
}

TEST(draws_differing_in_data_share_a_bind_group_another_texture_makes_one_and_destroying_or_replacing_it_drops_it) {
    struct test_child child;
    SPAWN(caches_groups, &child);
    check_child(&child);
}

// ---- draws and binds refused for what WebGPU would refuse; later draws still show

static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_buffer colors, vertex_only;
    cog_gfx_texture texture;
    cog_gfx_buffer stale;
    bool tried;
    char wrong_kind[160], no_usage[160], misaligned[160], two_set[128], too_large[128], group_two_set[128],
        after_zero[128], stale_error[96];
} refused;

// The colours buffer: its first 256 bytes unused, then the right half's quad, green.
static uint8_t colors[512];

// Tries the refused draws and binds once, in the frame PROBE reads, then draws the left half from data, blue, and the
// right half from the colours buffer at offset 256, green.
static void render_refused(void *, cog_gfx_texture target) {
    pass_begin(target, false);
    if (cog_gfx_pipeline_get_state(refused.pipeline) == COG_RESOURCE_READY) {
        cog_gfx_set_pipeline(refused.pipeline);
        quad left = pixels(20, 20, 0, 0, 10, 20, (cog_vec4){0, 0, 1, 1});
        if (probe.wanted && !refused.tried) {
            refused.tried = true;
            cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = refused.texture});
            cog_gfx_draw(0, 6, 1);
            snprintf(refused.wrong_kind, sizeof refused.wrong_kind, "%s", core_api->get_last_error());
            cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = refused.vertex_only});
            cog_gfx_draw(0, 6, 1);
            snprintf(refused.no_usage, sizeof refused.no_usage, "%s", core_api->get_last_error());
            cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = refused.colors, .offset = 16});
            cog_gfx_draw(0, 6, 1);
            snprintf(refused.misaligned, sizeof refused.misaligned, "%s", core_api->get_last_error());

            // Refused binds leave the left half's data set.
            cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = quad_bytes(&left)});
            cog_gfx_set_binding((cog_gfx_slot){0, 0},
                                (cog_gfx_bind){.buffer = refused.colors, .data = quad_bytes(&left)});
            snprintf(refused.two_set, sizeof refused.two_set, "%s", core_api->get_last_error());
            static uint8_t large[cog_gfx_max_uniform_size + 1];
            cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = {large, sizeof large}});
            snprintf(refused.too_large, sizeof refused.too_large, "%s", core_api->get_last_error());
            COG_GFX_SET_GROUP(0, {.buffer = refused.colors, .offset = 256},
                              {.texture = refused.texture, .sampler = {1}});
            snprintf(refused.group_two_set, sizeof refused.group_two_set, "%s", core_api->get_last_error());
            cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){});
            COG_GFX_SET_GROUP(0, {});
            snprintf(refused.after_zero, sizeof refused.after_zero, "%s", core_api->get_last_error());
            cog_gfx_draw(0, 6, 1);
            cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = refused.stale});
            snprintf(refused.stale_error, sizeof refused.stale_error, "%s", core_api->get_last_error());
        } else {
            cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = quad_bytes(&left)});
            cog_gfx_draw(0, 6, 1);
        }
        cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = refused.colors, .offset = 256});
        cog_gfx_draw(0, 6, 1);
    }
    cog_gfx_pass_end();
    probe_read(target);
}

static void refusing(void) {
    refused.pipeline = make_pipeline(rect_wgsl, "fs");
    quad right = pixels(20, 20, 10, 0, 10, 20, (cog_vec4){0, 1, 0, 1});
    memcpy(colors + 256, &right, sizeof right);
    refused.colors = cog_gfx_buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_UNIFORM, COG_BYTES(colors));
    refused.vertex_only = cog_gfx_buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(colors));
    refused.texture = cog_gfx_texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                                        .format = COG_GFX_FORMAT_RGBA8,
                                                                        .size = {1, 1},
                                                                        .data = {(uint8_t[]){0, 0, 0, 255}, 4},
                                                                    });
    refused.stale = cog_gfx_buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_UNIFORM, COG_BYTES(colors));
    cog_gfx_buffer_destroy(refused.stale);
    CHECK(settle(refused.pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(refused.pipeline));
    PROBE({5, 10, BLUE}, {15, 10, GREEN});
    CHECK(refused.tried);
    CHECK_EQ_STR("cog_gfx_draw: the binding \"quad\" at group 0, binding 0 takes a buffer or data, not a texture",
                 refused.wrong_kind);
    CHECK_EQ_STR("cog_gfx_draw: the binding \"quad\" at group 0, binding 0 is a uniform buffer, and the buffer bound "
                 "lacks COG_GFX_BUFFER_UNIFORM usage",
                 refused.no_usage);
    CHECK_EQ_STR("cog_gfx_draw: the binding \"quad\" at group 0, binding 0 has a range at offset 16, not a multiple "
                 "of 256",
                 refused.misaligned);
    CHECK_EQ_STR("cog_gfx_set_binding: bind sets more than one of buffer, texture, sampler and data", refused.two_set);
    CHECK_EQ_STR("cog_gfx_set_binding: bind.data is 65537 bytes, more than the 65536 a uniform binding holds",
                 refused.too_large);
    CHECK_EQ_STR("cog_gfx_set_group: binds[1] sets more than one of buffer, texture, sampler and data",
                 refused.group_two_set);
    // Handle 0 alone is ignored silently, leaving the last error as it was.
    CHECK_EQ_STR(refused.group_two_set, refused.after_zero);
    char expected[96];
    snprintf(expected, sizeof expected, "cog_gfx_set_binding: resource 0x%016llx is stale",
             (unsigned long long)refused.stale.id);
    CHECK_EQ_STR(expected, refused.stale_error);
    // The next frames draw both halves as before.
    PROBE({5, 10, BLUE}, {15, 10, GREEN});
}

BODY(refusing)

TEST_CHILD(refuses_bindings) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_refused, nullptr);
    run_offscreen((cog_size){20, 20}, body_refusing);
    printf("stale 0x%016llx\n", (unsigned long long)refused.stale.id);
}

TEST(draws_with_a_binding_webgpu_would_refuse_and_binds_setting_two_or_too_much_data_do_nothing_and_log_why) {
    struct test_child child;
    SPAWN(refuses_bindings, &child);
    CHECK_EQ_INT(0, child.exit_code);
    unsigned long long stale = 0;
    const char *at = strstr(child.output, "stale 0x");
    CHECK(at && sscanf(at, "stale 0x%llx", &stale) == 1);
    char expected[1024];
    snprintf(expected, sizeof expected,
             "ERROR: cog_gfx_draw: the binding \"quad\" at group 0, binding 0 takes a buffer or data, not a texture\n"
             "ERROR: cog_gfx_draw: the binding \"quad\" at group 0, binding 0 is a uniform buffer, and the buffer "
             "bound lacks COG_GFX_BUFFER_UNIFORM usage\n"
             "ERROR: cog_gfx_draw: the binding \"quad\" at group 0, binding 0 has a range at offset 16, not a "
             "multiple of 256\n"
             "ERROR: cog_gfx_set_binding: bind sets more than one of buffer, texture, sampler and data\n"
             "ERROR: cog_gfx_set_binding: bind.data is 65537 bytes, more than the 65536 a uniform binding holds\n"
             "ERROR: cog_gfx_set_group: binds[1] sets more than one of buffer, texture, sampler and data\n"
             "ERROR: cog_gfx_set_binding: resource 0x%016llx is stale\n"
             "stale 0x%016llx\n",
             stale, stale);
    CHECK_EQ_STR(expected, after_version(&child));
}

// ---- textures of every type, multisampled, depth and storage, bound to declarations matching them or not

// Each kind of texture declaration, read at its first texel: red from the 2D texture, green from the array's layer 1,
// blue from the cube's +X face, and alpha from the 3D texture's slice 1; the multisampled and depth textures read 0,
// and the storage texture is written.
static const char typed_wgsl[] =
    "@group(0) @binding(0) var flat: texture_2d<f32>;\n"
    "@group(0) @binding(1) var layered: texture_2d_array<f32>;\n"
    "@group(0) @binding(2) var cube: texture_cube<f32>;\n"
    "@group(0) @binding(3) var volume: texture_3d<f32>;\n"
    "@group(0) @binding(4) var samples: texture_multisampled_2d<f32>;\n"
    "@group(0) @binding(5) var depth: texture_depth_2d;\n"
    "@group(0) @binding(6) var written: texture_storage_2d<rgba8unorm, write>;\n"
    "@group(0) @binding(7) var nearest: sampler;\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
    "    return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2 - 1, 0, 1);\n"
    "}\n"
    "@fragment fn fs() -> @location(0) vec4f {\n"
    "    textureStore(written, vec2i(0), vec4f(1));\n"
    "    let zero = textureLoad(samples, vec2i(0), 0).r + textureLoad(depth, vec2i(0), 0);\n"
    "    return vec4f(textureLoad(flat, vec2i(0), 0).r, textureLoad(layered, vec2i(0), 1, 0).g,\n"
    "                 textureSampleLevel(cube, nearest, vec3f(1, 0, 0), 0).b,\n"
    "                 textureLoad(volume, vec3i(0, 0, 1), 0).a) + zero;\n"
    "}\n";

static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_bind binds[8];
    cog_gfx_texture plain, target;
    bool tried;
    char errors[4][192];
} typed;

// Draws the whole target with every binding matching; in the frame PROBE reads, first tries once each mismatch: the
// 2D texture as the cube, the 2D texture as the multisampled one, a render target without storage as the storage one,
// and a colour render target as the depth one.
static void render_typed(void *, cog_gfx_texture target) {
    pass_begin(target, false);
    if (cog_gfx_pipeline_get_state(typed.pipeline) == COG_RESOURCE_READY) {
        cog_gfx_set_pipeline(typed.pipeline);
        if (probe.wanted && !typed.tried) {
            typed.tried = true;
            const struct {
                uint32_t binding;
                cog_gfx_texture texture;
            } wrong[] = {{2, typed.plain}, {4, typed.plain}, {6, typed.target}, {5, typed.target}};
            for (int i = 0; i < 4; i++) {
                cog_gfx_set_group(0, typed.binds, 8);
                cog_gfx_set_binding((cog_gfx_slot){0, wrong[i].binding}, (cog_gfx_bind){.texture = wrong[i].texture});
                cog_gfx_draw(0, 3, 1);
                snprintf(typed.errors[i], sizeof typed.errors[i], "%s", core_api->get_last_error());
            }
        }
        cog_gfx_set_group(0, typed.binds, 8);
        cog_gfx_draw(0, 3, 1);
    }
    cog_gfx_pass_end();
    probe_read(target);
}

// A texture of desc, in a new handle.
static cog_gfx_texture texture_of(cog_gfx_texture_desc desc) {
    return cog_gfx_texture_create(core_api->new_resource_id(), &desc);
}

static void binding_types(void) {
    static const uint8_t red[] = {255, 0, 0, 255};
    static const uint8_t layers[] = {0, 0, 0, 255, 0, 255, 0, 255};
    static const uint8_t faces[] = {0, 0, 255, 255, 0, 0, 0, 255, 0, 0, 0, 255,
                                    0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255};
    static const uint8_t slices[] = {0, 0, 0, 0, 0, 0, 0, 255};
    typed.pipeline = make_pipeline(typed_wgsl, "fs");
    cog_gfx_format rgba8 = COG_GFX_FORMAT_RGBA8;
    typed.plain = texture_of((cog_gfx_texture_desc){.format = rgba8, .size = {1, 1}, .data = COG_BYTES(red)});
    typed.target = texture_of((cog_gfx_texture_desc){.format = rgba8, .size = {1, 1}, .render_target = true});
    cog_gfx_bind *b = typed.binds;
    b[0].texture = typed.plain;
    b[1].texture = texture_of((cog_gfx_texture_desc){
        .type = COG_GFX_TEXTURE_2D_ARRAY, .format = rgba8, .size = {1, 1}, .layers = 2, .data = COG_BYTES(layers)});
    b[2].texture = texture_of(
        (cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_CUBE, .format = rgba8, .size = {1, 1}, .data = COG_BYTES(faces)});
    b[3].texture = texture_of((cog_gfx_texture_desc){
        .type = COG_GFX_TEXTURE_3D, .format = rgba8, .size = {1, 1}, .layers = 2, .data = COG_BYTES(slices)});
    b[4].texture =
        texture_of((cog_gfx_texture_desc){.format = rgba8, .size = {1, 1}, .samples = 4, .render_target = true});
    b[5].texture = texture_of(
        (cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F, .size = {1, 1}, .render_target = true});
    b[6].texture = texture_of((cog_gfx_texture_desc){.format = rgba8, .size = {1, 1}, .storage = true});
    b[7].sampler = cog_gfx_sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){
                                                                     .filter = COG_GFX_FILTER_NEAREST,
                                                                     .mip_filter = COG_GFX_FILTER_NEAREST,
                                                                 });
    CHECK(settle(typed.pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(typed.pipeline));
    // Every binding matching, the draw covers the target in red, green and blue at full alpha.
    PROBE({0, 0, WHITE}, {19, 19, WHITE});
    CHECK(typed.tried);
    static const char *const expected[] = {
        "cog_gfx_draw: the binding \"cube\" at group 0, binding 2 is a texture_cube<f32>, and the texture bound is 2D",
        "cog_gfx_draw: the binding \"samples\" at group 0, binding 4 is a texture_multisampled_2d<f32>, and the "
        "texture bound is not multisampled",
        "cog_gfx_draw: the binding \"written\" at group 0, binding 6 is a texture_storage_2d<rgba8unorm,write>, and "
        "the texture bound is not created with storage",
        "cog_gfx_draw: the binding \"depth\" at group 0, binding 5 is a texture_depth_2d, and the texture bound is "
        "RGBA8",
    };
    for (int i = 0; i < 4; i++) CHECK_EQ_STR(expected[i], typed.errors[i]);
}

BODY(binding_types)

TEST_CHILD(binds_texture_types) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_typed, nullptr);
    run_offscreen((cog_size){20, 20}, body_binding_types);
}

TEST(textures_of_every_type_multisampled_depth_and_storage_draw_where_declared_so_and_each_mismatch_logs_why) {
    struct test_child child;
    SPAWN(binds_texture_types, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR(
        "ERROR: cog_gfx_draw: the binding \"cube\" at group 0, binding 2 is a texture_cube<f32>, and the texture "
        "bound is 2D\n"
        "ERROR: cog_gfx_draw: the binding \"samples\" at group 0, binding 4 is a texture_multisampled_2d<f32>, and "
        "the texture bound is not multisampled\n"
        "ERROR: cog_gfx_draw: the binding \"written\" at group 0, binding 6 is a "
        "texture_storage_2d<rgba8unorm,write>, and the texture bound is not created with storage\n"
        "ERROR: cog_gfx_draw: the binding \"depth\" at group 0, binding 5 is a texture_depth_2d, and the texture "
        "bound is RGBA8\n",
        after_version(&child));
}

