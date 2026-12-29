// Indexed, instanced and indirect draws (api.md, Drawing; architecture.md, Graphics, Passes and drawing): calls refused
// outside the render callback, in this process; then, each in a child stepping an offscreen cog_test_run, quads drawn
// indexed with 16-bit and 32-bit indices, as lists and as strips, sixteen instances placed by a per-instance attribute
// and coloured by instance_index, indirect draws taking their arguments from a buffer at an offset, written by a
// dispatch earlier in the frame or not, and draws refused for what WebGPU would refuse, all read back at probe pixels.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/builtin/lacks.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

TEST(indexed_and_indirect_calls_outside_the_render_callback_do_nothing_and_set_the_last_error_naming_them) {
    EXPECT_ERROR("gfx_api->set_index_buffer: valid only inside the render callback");
    EXPECT_ERROR("gfx_api->draw_indexed: valid only inside the render callback");
    EXPECT_ERROR("gfx_api->draw_indirect: valid only inside the render callback");
    EXPECT_ERROR("gfx_api->draw_indexed_indirect: valid only inside the render callback");
    gfx_api->set_index_buffer((cog_gfx_buffer){}, COG_GFX_INDEX_U16);
    CHECK_EQ_STR("gfx_api->set_index_buffer: valid only inside the render callback", core_api->get_last_error());
    gfx_api->draw_indexed(0, 6, 0, 1);
    CHECK_EQ_STR("gfx_api->draw_indexed: valid only inside the render callback", core_api->get_last_error());
    gfx_api->draw_indirect((cog_gfx_buffer){}, 0);
    CHECK_EQ_STR("gfx_api->draw_indirect: valid only inside the render callback", core_api->get_last_error());
    gfx_api->draw_indexed_indirect((cog_gfx_buffer){}, 0);
    CHECK_EQ_STR("gfx_api->draw_indexed_indirect: valid only inside the render callback", core_api->get_last_error());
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
    while (gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

// Positions of two floats at location 0, in one colour a data binding gives.
static const char plain_wgsl[] = "@group(0) @binding(0) var<uniform> color: vec4f;\n"
                                 "@vertex fn vs(@location(0) p: vec2f) -> @builtin(position) vec4f {\n"
                                 "    return vec4f(p, 0, 1);\n"
                                 "}\n"
                                 "@fragment fn fs() -> @location(0) vec4f { return color; }\n";

// A pipeline of plain_wgsl's shader drawing primitive, positions of two floats in vertex buffer slot 0.
static cog_gfx_pipeline_desc plain_desc(cog_gfx_shader shader, cog_gfx_primitive primitive) {
    return (cog_gfx_pipeline_desc){
        .shader = shader,
        .vertex = "vs",
        .fragment = "fs",
        .buffers[0] = {.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}},
        .primitive = primitive,
        .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
    };
}

static cog_gfx_pipeline plain_pipeline(cog_gfx_shader shader, cog_gfx_primitive primitive) {
    cog_gfx_pipeline_desc desc = plain_desc(shader, primitive);
    return gfx_api->pipeline_create(core_api->new_resource_id(), &desc);
}

static void set_color(cog_vec4 color) {
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = {&color, sizeof color}});
}

// The corners of a square of a 20 by 20 target, 8 pixels from (x, y) to (x + 8, y + 8), in clip space: top left, top
// right, bottom right, bottom left, two floats each.
static void corners(int32_t x, int32_t y, float *at) {
    float left = -1 + x / 10.0f, right = -1 + (x + 8) / 10.0f, top = 1 - y / 10.0f, bottom = 1 - (y + 8) / 10.0f;
    const float c[] = {left, top, right, top, right, bottom, left, bottom};
    memcpy(at, c, sizeof c);
}

// The squares of a 20 by 20 target's quadrants, 1 pixel in from each quadrant's top left: top left, top right, bottom
// left, bottom right.
static const int32_t quadrant_x[] = {1, 11, 1, 11}, quadrant_y[] = {1, 1, 11, 11};

static void quadrant_corners(float corners_of[4][8]) {
    for (int q = 0; q < 4; q++) corners(quadrant_x[q], quadrant_y[q], corners_of[q]);
}

// Clear black, and the colours below, in BGRA order, as the target reads them.
#define BLACK {0, 0, 0, 255}
#define RED {0, 0, 255, 255}
#define GREEN {0, 255, 0, 255}
#define BLUE {255, 0, 0, 255}
#define WHITE {255, 255, 255, 255}

static void pass_begin(cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 0, 1}}});
}

// ---- a quad indexed as a list and as a strip, with 16-bit and 32-bit indices

static struct {
    cog_gfx_pipeline list, strip;
    cog_gfx_buffer vertices, u16, u32;
} indexed;

// Each quadrant's square: the top ones a list's two triangles of 16-bit then 32-bit indices, red and green; the
// bottom ones strips of 16-bit then 32-bit indices, blue and white. Each index buffer holds a list's 6 indices, then
// a strip's 4, with one between them in the 16-bit one, whose 22 bytes then end off a multiple of 4.
static void render_indexed(void *, cog_gfx_texture target) {
    pass_begin(target);
    if (indexed.list.id) {
        gfx_api->set_vertex_buffers(&indexed.vertices, 1);
        gfx_api->set_pipeline(indexed.list);
        gfx_api->set_index_buffer(indexed.u16, COG_GFX_INDEX_U16);
        set_color((cog_vec4){1, 0, 0, 1});
        gfx_api->draw_indexed(0, 6, 0, 1);
        gfx_api->set_index_buffer(indexed.u32, COG_GFX_INDEX_U32);
        set_color((cog_vec4){0, 1, 0, 1});
        gfx_api->draw_indexed(0, 6, 0, 1);
        gfx_api->set_pipeline(indexed.strip);
        gfx_api->set_index_buffer(indexed.u16, COG_GFX_INDEX_U16);
        set_color((cog_vec4){0, 0, 1, 1});
        gfx_api->draw_indexed(7, 4, 0, 1);
        gfx_api->set_index_buffer(indexed.u32, COG_GFX_INDEX_U32);
        set_color((cog_vec4){1, 1, 1, 1});
        gfx_api->draw_indexed(6, 4, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

static void drawing_indexed(void) {
    float vertices[4][8];
    quadrant_corners(vertices);
    // A list's corners top left, top right, bottom right, then top left, bottom right, bottom left; a strip's top
    // left, top right, bottom left, bottom right.
    const uint16_t u16[] = {0, 1, 2, 0, 2, 3, 0, 8, 9, 11, 10};
    const uint32_t u32[] = {4, 5, 6, 4, 6, 7, 12, 13, 15, 14};
    indexed.vertices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
    indexed.u16 = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDEX, COG_BYTES(u16));
    indexed.u32 = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDEX, COG_BYTES(u32));
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), plain_wgsl, nullptr, 0);
    indexed.strip = plain_pipeline(shader, COG_GFX_TRIANGLE_STRIP);
    indexed.list = plain_pipeline(shader, COG_GFX_TRIANGLES);
    CHECK(settle(indexed.list) && settle(indexed.strip));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(indexed.strip));
    // Each square's centre and two opposite corners, one in each of its triangles, and clear between them.
    PROBE({5, 5, RED}, {2, 7, RED}, {7, 2, RED}, {14, 5, GREEN}, {12, 7, GREEN}, {17, 2, GREEN}, {5, 14, BLUE},
          {2, 17, BLUE}, {7, 12, BLUE}, {14, 14, WHITE}, {12, 17, WHITE}, {17, 12, WHITE}, {0, 0, BLACK},
          {10, 10, BLACK}, {19, 19, BLACK}, {9, 5, BLACK});
}

BODY(drawing_indexed)

TEST_CHILD(draws_indexed) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_indexed, nullptr);
    run_offscreen((cog_size){20, 20}, body_drawing_indexed);
}

TEST(quads_drawn_indexed_with_16_and_32_bit_indices_as_lists_and_as_strips_each_show_whole_in_their_quadrant) {
    struct test_child child;
    SPAWN(draws_indexed, &child);
    check_child(&child);
}

// ---- sixteen instances placed by a per-instance attribute and coloured by instance_index, over two draws

// A square's corners in vertex buffer slot 0, moved by an offset per instance in slot 1; coloured by its instance's
// column and row in a 4 by 4 grid, each a third of the way along red and green.
static const char instanced_wgsl[] =
    "struct Out { @builtin(position) position: vec4f, @location(0) color: vec4f }\n"
    "@vertex fn vs(@builtin(instance_index) i: u32, @location(0) corner: vec2f, @location(1) offset: vec2f) -> Out {\n"
    "    return Out(vec4f(corner + offset, 0, 1), vec4f(f32(i % 4u) / 3, f32(i / 4u) / 3, 1, 1));\n"
    "}\n"
    "@fragment fn fs(in: Out) -> @location(0) vec4f { return in.color; }\n";

static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_buffer buffers[2], indices;
} instanced;

static void render_instanced(void *, cog_gfx_texture target) {
    pass_begin(target);
    if (instanced.pipeline.id) {
        gfx_api->set_pipeline(instanced.pipeline);
        gfx_api->set_vertex_buffers(instanced.buffers, 2);
        // The first ten, then the rest indexed, each draw from its own first instance over the same buffers.
        gfx_api->draw(0, 6, 0, 10);
        gfx_api->set_index_buffer(instanced.indices, COG_GFX_INDEX_U16);
        gfx_api->draw_indexed(0, 6, 10, 6);
    }
    gfx_api->pass_end();
    probe_read(target);
}

static void drawing_instances(void) {
    // A 6 pixel square of a 40 by 40 target, 2 pixels in from its top left, as two triangles.
    const float square[] = {-0.9f, 0.9f, -0.6f, 0.9f, -0.6f, 0.6f, -0.9f, 0.9f, -0.6f, 0.6f, -0.9f, 0.6f};
    // Instance i in the 10 pixel cell of column i % 4 and row i / 4.
    float offsets[16][2];
    for (int i = 0; i < 16; i++) {
        offsets[i][0] = (float)(i % 4) / 2;
        offsets[i][1] = -(float)(i / 4) / 2;
    }
    instanced.buffers[0] = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(square));
    instanced.buffers[1] = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(offsets));
    static const uint16_t indices[] = {0, 1, 2, 3, 4, 5};
    instanced.indices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDEX, COG_BYTES(indices));
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), instanced_wgsl, nullptr, 0);
    instanced.pipeline = gfx_api->pipeline_create(
        core_api->new_resource_id(),
        &(cog_gfx_pipeline_desc){
            .shader = shader,
            .vertex = "vs",
            .fragment = "fs",
            .buffers = {{.stride = 8, .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0}}},
                        {.stride = 8, .per_instance = true, .attributes = {{1, COG_GFX_VERTEX_FLOAT32X2, 0}}}},
            .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
        });
    CHECK(settle(instanced.pipeline));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(instanced.pipeline));
    // Each instance's centre in its colour, within one step, and clear at the corner of its cell.
    probe_point points[32];
    for (int i = 0; i < 16; i++) {
        int32_t x = i % 4 * 10, y = i / 4 * 10;
        points[2 * i] = (probe_point){x + 5, y + 5, {255, srgb_byte(y / 30.0), srgb_byte(x / 30.0), 255}, 1};
        points[2 * i + 1] = (probe_point){x, y, BLACK};
    }
    CHECK(probe_check(points, 32, __FILE__, __LINE__));
}

BODY(drawing_instances)

TEST_CHILD(draws_instances) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_instanced, nullptr);
    run_offscreen((cog_size){40, 40}, body_drawing_instances);
}

TEST(sixteen_instances_of_a_quad_placed_by_a_per_instance_attribute_show_by_instance_index_from_each_draws_first) {
    struct test_child child;
    SPAWN(draws_instances, &child);
    check_child(&child);
}

// ---- indirect draws, from a buffer at an offset and from one a dispatch writes earlier in the frame

// Writes the arguments of a draw of 6 vertices from 12, at byte 16, and of an indexed draw of 6 indices from vertex
// 18, at byte 32; or clears them.
static const char arguments_wgsl[] = "@group(0) @binding(0) var<storage, read_write> args: array<u32, 16>;\n"
                                     "@compute @workgroup_size(1) fn write() {\n"
                                     "    args[4] = 6u; args[5] = 1u; args[6] = 12u; args[7] = 0u;\n"
                                     "    args[8] = 6u; args[9] = 1u; args[10] = 0u; args[11] = 18u; args[12] = 0u;\n"
                                     "}\n"
                                     "@compute @workgroup_size(1) fn clear() {\n"
                                     "    for (var i = 4u; i < 13u; i++) { args[i] = 0u; }\n"
                                     "}\n";

static struct {
    cog_gfx_pipeline draw, write, clear;
    cog_gfx_buffer vertices, indices, given, written;
} indirect;

// Writes the arguments into indirect.written with a dispatch, draws from the given ones and the written, each the
// square of a quadrant, then clears the written, so a frame draws them only if its own dispatch wrote them.
static void render_indirect(void *, cog_gfx_texture target) {
    if (indirect.draw.id) {
        gfx_api->set_pipeline(indirect.write);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = indirect.written});
        gfx_api->dispatch(1, 1, 1);
    }
    pass_begin(target);
    if (indirect.draw.id) {
        gfx_api->set_pipeline(indirect.draw);
        gfx_api->set_vertex_buffers(&indirect.vertices, 1);
        gfx_api->set_index_buffer(indirect.indices, COG_GFX_INDEX_U32);
        set_color((cog_vec4){1, 1, 1, 1});
        gfx_api->draw_indirect(indirect.given, 4);
        gfx_api->draw_indexed_indirect(indirect.given, 24);
        gfx_api->draw_indirect(indirect.written, 16);
        gfx_api->draw_indexed_indirect(indirect.written, 32);
    }
    gfx_api->pass_end();
    if (indirect.draw.id) {
        gfx_api->set_pipeline(indirect.clear);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = indirect.written});
        gfx_api->dispatch(1, 1, 1);
    }
    probe_read(target);
}

static void drawing_indirect(void) {
    if (!makes_indirect_buffers()) return;
    // Each quadrant's square as a list of 6 vertices.
    float corners_of[4][8], vertices[4][12];
    quadrant_corners(corners_of);
    static const int list[] = {0, 1, 2, 0, 2, 3};
    for (int q = 0; q < 4; q++)
        for (int v = 0; v < 6; v++) memcpy(&vertices[q][2 * v], &corners_of[q][2 * list[v]], 2 * sizeof(float));
    const uint32_t indices[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    // A draw of the top left square at byte 4, and an indexed one of the top right square's indices at byte 24.
    const uint32_t given[12] = {[1] = 6, 1, 0, 0, [6] = 6, 1, 6, 0, 0};
    indirect.vertices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
    indirect.indices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDEX, COG_BYTES(indices));
    indirect.given = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDIRECT, COG_BYTES(given));
    indirect.written = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDIRECT | COG_GFX_BUFFER_STORAGE,
                                              (cog_bytes){nullptr, 64});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), plain_wgsl, nullptr, 0);
    cog_gfx_shader arguments = gfx_api->shader_create(core_api->new_resource_id(), arguments_wgsl, nullptr, 0);
    indirect.write = gfx_api->pipeline_create(core_api->new_resource_id(),
                                              &(cog_gfx_pipeline_desc){.shader = arguments, .compute = "write"});
    indirect.clear = gfx_api->pipeline_create(core_api->new_resource_id(),
                                              &(cog_gfx_pipeline_desc){.shader = arguments, .compute = "clear"});
    indirect.draw = plain_pipeline(shader, COG_GFX_TRIANGLES);
    CHECK(settle(indirect.draw) && settle(indirect.write) && settle(indirect.clear));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(indirect.write));
    PROBE({5, 5, WHITE}, {2, 7, WHITE}, {14, 5, WHITE}, {17, 2, WHITE}, {5, 14, WHITE}, {7, 12, WHITE},
          {14, 14, WHITE}, {12, 17, WHITE}, {0, 0, BLACK}, {10, 10, BLACK}, {19, 19, BLACK});
}

BODY(drawing_indirect)

TEST_CHILD(draws_indirect) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_indirect, nullptr);
    run_offscreen((cog_size){20, 20}, body_drawing_indirect);
}

TEST(indirect_draws_indexed_and_not_take_their_counts_at_an_offset_and_arguments_a_dispatch_wrote_that_frame) {
    struct test_child child;
    SPAWN(draws_indirect, &child);
    CHECK_CHILD_OR_SKIP(&child);
}

// ---- draws refused for what WebGPU would refuse, the frame's later draws still showing

static struct {
    cog_gfx_pipeline list, compute, instanced; // instanced: the list's, its positions per instance
    cog_gfx_pipeline shared; // the list's, one position for all
    cog_gfx_buffer half_position, corners, square, indices, three_indices, vertex_only, args;
    bool tried, indirect; // indirect: the device makes indirect buffers, so the refusals of their arguments are tried
    char errors[13][160];
} refused;

// Keeps the last error, the count's.
static void keep_error(int *count) {
    snprintf(refused.errors[*count], sizeof refused.errors[0], "%s", core_api->get_last_error());
    ++*count;
}

// Tries the refused draws once, in the frame PROBE reads, then draws the whole target's square, red, indexed.
static void render_refused(void *, cog_gfx_texture target) {
    bool trying = refused.list.id && probe.wanted && !refused.tried;
    int count = 0;
    if (trying) {
        refused.tried = true;
        gfx_api->draw_indexed(0, 6, 0, 1);
        keep_error(&count);
        // Set outside a pass, a compute pipeline is checked by the pass's draws.
        gfx_api->set_pipeline(refused.compute);
    }
    pass_begin(target);
    if (trying) {
        gfx_api->draw(0, 6, 0, 1);
        keep_error(&count);
        gfx_api->set_pipeline(refused.list);
        gfx_api->set_vertex_buffers(&refused.corners, 1);
        set_color((cog_vec4){0, 1, 0, 1});
        gfx_api->draw(0, 6, 0, 1);
        keep_error(&count);
        gfx_api->set_pipeline(refused.instanced);
        gfx_api->draw(0, 3, 2, 3);
        keep_error(&count);
        gfx_api->set_pipeline(refused.shared);
        gfx_api->set_vertex_buffers(&refused.half_position, 1);
        gfx_api->draw(0, 3, 0, 1);
        keep_error(&count);
        gfx_api->set_pipeline(refused.list);
        gfx_api->draw_indexed(0, 6, 0, 1);
        keep_error(&count);
        gfx_api->set_index_buffer(refused.vertex_only, COG_GFX_INDEX_U16);
        gfx_api->draw_indexed(0, 6, 0, 1);
        keep_error(&count);
        gfx_api->set_index_buffer(refused.indices, COG_GFX_INDEX_U16);
        gfx_api->draw_indexed(4, 6, 0, 1);
        keep_error(&count);
        gfx_api->set_index_buffer(refused.three_indices, COG_GFX_INDEX_U16);
        gfx_api->draw_indexed(0, 5, 0, 1);
        keep_error(&count);
        gfx_api->draw_indirect(refused.vertex_only, 0);
        keep_error(&count);
    }
    if (trying && refused.indirect) {
        gfx_api->draw_indirect(refused.args, 2);
        keep_error(&count);
        gfx_api->draw_indexed_indirect(refused.args, 0);
        keep_error(&count);
        gfx_api->draw_indirect(refused.args, 4);
        keep_error(&count);
    }
    if (refused.list.id) {
        gfx_api->set_pipeline(refused.list);
        gfx_api->set_vertex_buffers(&refused.square, 1);
        gfx_api->set_index_buffer(refused.indices, COG_GFX_INDEX_U16);
        set_color((cog_vec4){1, 0, 0, 1});
        gfx_api->draw_indexed(0, 6, 0, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

// What the refused draws log, in order; those of indirect arguments only where the device makes indirect buffers.
static const struct {
    const char *error;
    bool indirect;
} refusals[] = {
    {"gfx_api->draw_indexed: valid only inside a pass: begin one first"},
    {"gfx_api->draw: the pipeline is a compute one, which is set and dispatched outside passes"},
    {"gfx_api->draw: the vertex buffer in slot 0 holds 4 vertices, and the draw reads 6"},
    {"gfx_api->draw: the vertex buffer in slot 0 holds 4 instances, and the draw reads 5"},
    {"gfx_api->draw: the vertex buffer in slot 0 holds 0 elements, and the draw reads 1"},
    {"gfx_api->draw_indexed: no index buffer is set"},
    {"gfx_api->draw_indexed: the index buffer set lacks COG_GFX_BUFFER_INDEX usage"},
    {"gfx_api->draw_indexed: the draw reads indices 4 to 9, past the 6 the index buffer holds"},
    // A buffer of 6 bytes is made of 8, as the GPU counts it.
    {"gfx_api->draw_indexed: the draw reads indices 0 to 4, past the 4 the index buffer holds"},
    {"gfx_api->draw_indirect: the buffer lacks COG_GFX_BUFFER_INDIRECT usage"},
    {"gfx_api->draw_indirect: offset 2 is not a multiple of 4", true},
    {"gfx_api->draw_indexed_indirect: the 20 bytes of arguments at offset 0 run past the buffer's 16", true},
    {"gfx_api->draw_indirect: the 16 bytes of arguments at offset 4 run past the buffer's 16", true},
};

constexpr int refusal_count = sizeof refusals / sizeof refusals[0];

static void refusing(void) {
    // Four corners, which the refused draw of 6 vertices reads past; and the whole target's square.
    float corners_of[8];
    corners(1, 1, corners_of);
    const float square[] = {-1, 1, 1, 1, 1, -1, -1, -1};
    const uint16_t indices[] = {0, 1, 2, 0, 2, 3};
    const uint32_t args[4] = {6, 1, 0, 0};
    refused.corners = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(corners_of));
    refused.half_position =
        gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, (cog_bytes){corners_of, 4});
    refused.square = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(square));
    refused.indices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDEX, COG_BYTES(indices));
    refused.three_indices =
        gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDEX, (cog_bytes){indices, 6});
    refused.vertex_only = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(args));
    refused.indirect = makes_indirect_buffers();
    if (refused.indirect)
        refused.args = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDIRECT, COG_BYTES(args));
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), plain_wgsl, nullptr, 0);
    cog_gfx_shader arguments = gfx_api->shader_create(core_api->new_resource_id(), arguments_wgsl, nullptr, 0);
    refused.compute = gfx_api->pipeline_create(core_api->new_resource_id(),
                                               &(cog_gfx_pipeline_desc){.shader = arguments, .compute = "write"});
    refused.list = plain_pipeline(shader, COG_GFX_TRIANGLES);
    cog_gfx_pipeline_desc instanced_desc = plain_desc(shader, COG_GFX_TRIANGLES);
    instanced_desc.buffers[0].per_instance = true;
    refused.instanced = gfx_api->pipeline_create(core_api->new_resource_id(), &instanced_desc);
    cog_gfx_pipeline_desc shared_desc = plain_desc(shader, COG_GFX_TRIANGLES);
    shared_desc.buffers[0].per_draw = true;
    refused.shared = gfx_api->pipeline_create(core_api->new_resource_id(), &shared_desc);
    CHECK(settle(refused.list) && settle(refused.compute) && settle(refused.instanced) && settle(refused.shared));
    PROBE({0, 0, RED}, {10, 10, RED}, {19, 19, RED});
    CHECK(refused.tried);
    int kept = 0;
    for (int i = 0; i < refusal_count; i++)
        if (refused.indirect || !refusals[i].indirect) CHECK_EQ_STR(refusals[i].error, refused.errors[kept++]);
    // The next frames draw as before.
    PROBE({0, 0, RED}, {10, 10, RED}, {19, 19, RED});
}

BODY(refusing)

TEST_CHILD(refuses_indexed_draws) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_refused, nullptr);
    run_offscreen((cog_size){20, 20}, body_refusing);
}

TEST(draws_outside_a_pass_of_a_compute_pipeline_past_their_buffers_or_without_their_usages_do_nothing_and_log_why) {
    struct test_child child;
    SPAWN(refuses_indexed_draws, &child);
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
