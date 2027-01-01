// A gfx wrapper counting some of the calls made of gfx, for a test that composes it after the builtins in a child, as a
// game's plugin wraps an api (architecture.md, Plugins): it wraps the registered gfx and passes every call on, so it sees
// gfx's loaders, scene, ui, cog_test_run's frames and platform's device loss reach gfx through the registry.

#pragma once

#include "test.h"

#include "cog.h"

// The calls the wrapper saw since the child composed it, counted atomically, since loaders run on workers.
static struct test_gfx_calls {
    int64_t texture_create_image, shader_create, font_create, buffer_create, pass_begin, draws, dispatch,
        text_get_offset_at, buffer_create_part, pass_targets, open_offscreen, acquire_offscreen,
        present_offscreen, lose_device;
} test_gfx_calls;

static const cog_gfx_api *test_gfx_calls_wrapped;
static cog_gfx_api test_gfx_calls_api;

#define TEST_GFX_CALLS_COUNT(field) __atomic_add_fetch(&test_gfx_calls.field, 1, __ATOMIC_RELAXED)

static cog_gfx_texture test_gfx_calls_texture_create_image(cog_resource res, cog_bytes file,
                                                             const cog_gfx_image_desc *desc) {
    TEST_GFX_CALLS_COUNT(texture_create_image);
    return test_gfx_calls_wrapped->texture_create_image(res, file, desc);
}

static cog_gfx_shader test_gfx_calls_shader_create(cog_resource res, const char *wgsl, const char *const *defines,
                                                   uint32_t define_count) {
    TEST_GFX_CALLS_COUNT(shader_create);
    return test_gfx_calls_wrapped->shader_create(res, wgsl, defines, define_count);
}

static cog_gfx_font test_gfx_calls_font_create(cog_resource res, cog_bytes file, const cog_gfx_font_desc *desc) {
    TEST_GFX_CALLS_COUNT(font_create);
    return test_gfx_calls_wrapped->font_create(res, file, desc);
}

static cog_gfx_buffer test_gfx_calls_buffer_create(cog_resource res, uint32_t usage, cog_bytes data) {
    TEST_GFX_CALLS_COUNT(buffer_create);
    return test_gfx_calls_wrapped->buffer_create(res, usage, data);
}

static void test_gfx_calls_pass_begin(const cog_gfx_pass *pass) {
    TEST_GFX_CALLS_COUNT(pass_begin);
    test_gfx_calls_wrapped->pass_begin(pass);
}

// draws counts both kinds of direct draws.
static void test_gfx_calls_draw(uint32_t first_vertex, uint32_t vertex_count, uint32_t first_instance,
                                uint32_t instance_count) {
    TEST_GFX_CALLS_COUNT(draws);
    test_gfx_calls_wrapped->draw(first_vertex, vertex_count, first_instance, instance_count);
}

static void test_gfx_calls_draw_indexed(uint32_t first_index, uint32_t index_count, uint32_t first_instance,
                                        uint32_t instance_count) {
    TEST_GFX_CALLS_COUNT(draws);
    test_gfx_calls_wrapped->draw_indexed(first_index, index_count, first_instance, instance_count);
}

static void test_gfx_calls_dispatch(uint32_t x, uint32_t y, uint32_t z) {
    TEST_GFX_CALLS_COUNT(dispatch);
    test_gfx_calls_wrapped->dispatch(x, y, z);
}

static uint32_t test_gfx_calls_text_get_offset_at(cog_gfx_text text, cog_vec2 point) {
    TEST_GFX_CALLS_COUNT(text_get_offset_at);
    return test_gfx_calls_wrapped->text_get_offset_at(text, point);
}

static cog_gfx_buffer test_gfx_calls_buffer_create_part(cog_resource res, uint32_t usage, cog_bytes data) {
    TEST_GFX_CALLS_COUNT(buffer_create_part);
    return test_gfx_calls_wrapped->buffer_create_part(res, usage, data);
}

static cog_gfx_targets test_gfx_calls_pass_targets(void) {
    TEST_GFX_CALLS_COUNT(pass_targets);
    return test_gfx_calls_wrapped->pass_targets();
}

static void test_gfx_calls_open_offscreen(cog_size (*pixels)(void)) {
    TEST_GFX_CALLS_COUNT(open_offscreen);
    test_gfx_calls_wrapped->open_offscreen(pixels);
}

static cog_gfx_texture test_gfx_calls_acquire_offscreen(void) {
    TEST_GFX_CALLS_COUNT(acquire_offscreen);
    return test_gfx_calls_wrapped->acquire_offscreen();
}

static void test_gfx_calls_present_offscreen(void) {
    TEST_GFX_CALLS_COUNT(present_offscreen);
    test_gfx_calls_wrapped->present_offscreen();
}

static void test_gfx_calls_lose_device(void) {
    TEST_GFX_CALLS_COUNT(lose_device);
    test_gfx_calls_wrapped->lose_device();
}

// The API constructor: current with those calls counted, at current's version.
static void *test_gfx_calls_gfx(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    test_gfx_calls_wrapped = (const cog_gfx_api *)current;
    test_gfx_calls_api = *test_gfx_calls_wrapped;
    test_gfx_calls_api.texture_create_image = test_gfx_calls_texture_create_image;
    test_gfx_calls_api.shader_create = test_gfx_calls_shader_create;
    test_gfx_calls_api.font_create = test_gfx_calls_font_create;
    test_gfx_calls_api.buffer_create = test_gfx_calls_buffer_create;
    test_gfx_calls_api.pass_begin = test_gfx_calls_pass_begin;
    test_gfx_calls_api.draw = test_gfx_calls_draw;
    test_gfx_calls_api.draw_indexed = test_gfx_calls_draw_indexed;
    test_gfx_calls_api.dispatch = test_gfx_calls_dispatch;
    test_gfx_calls_api.text_get_offset_at = test_gfx_calls_text_get_offset_at;
    test_gfx_calls_api.buffer_create_part = test_gfx_calls_buffer_create_part;
    test_gfx_calls_api.pass_targets = test_gfx_calls_pass_targets;
    test_gfx_calls_api.open_offscreen = test_gfx_calls_open_offscreen;
    test_gfx_calls_api.acquire_offscreen = test_gfx_calls_acquire_offscreen;
    test_gfx_calls_api.present_offscreen = test_gfx_calls_present_offscreen;
    test_gfx_calls_api.lose_device = test_gfx_calls_lose_device;
    return &test_gfx_calls_api;
}

// A child's composition: the builtins, then the counting gfx, and the apis filled.
static inline void test_compose_counting_gfx(void) {
    test_register_builtins();
    cog_api_register(COG_GFX_API, test_gfx_calls_gfx, nullptr);
    test_get_apis();
}

// How many calls of field the wrapper has seen.
#define TEST_GFX_CALLS(field) __atomic_load_n(&test_gfx_calls.field, __ATOMIC_RELAXED)
