// Stand-ins a ui test puts in place of gfx's text calls, text input's calls and platform's info, by wrapping
// cog_gfx_api, cog_text_input_api and cog_platform_api in a child, as a game's plugin wraps an api (architecture.md,
// Plugins): ui reaches the three through the registry, so it calls each stand-in set here, and the wrapped
// implementation's own call for each left NULL, but for the platform info, which says Linux then, so that the keys a
// test presses are the same on every system. A child composes on headless with them by test_compose_headless.

#pragma once

#include "test.h"

#include "cog.h"

// The stand-ins, set before the child composes: each takes its call's place in the wrappers, NULL keeping the wrapped
// implementation's, but for get_platform_info, whose NULL is test_stand_ins_get_linux_info. A test of another system's
// habits sets it to name that system.
static struct test_stand_ins {
    cog_gfx_text_info (*text_get_info)(cog_gfx_text text);
    void (*text_update)(cog_gfx_text text, const char *string, const cog_gfx_text_style *style);
    void (*set_text_input)(cog_text_input kind);
    void (*set_text_input_area)(cog_rect area, float caret_x);
    cog_platform_info (*get_platform_info)(void);
} test_stand_ins;

static cog_gfx_api test_stand_ins_gfx_api;
static cog_platform_api test_stand_ins_platform_api;
static cog_text_input_api test_stand_ins_text_input_api;

static cog_platform_info test_stand_ins_get_linux_info(void) {
    return (cog_platform_info){.platform = COG_PLATFORM_LINUX, .os_name = "Linux"};
}

// The API constructors: current with the stand-ins set in their calls' places, at current's version.
static void *test_stand_ins_gfx(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    test_stand_ins_gfx_api = *(const cog_gfx_api *)current;
    if (test_stand_ins.text_get_info) test_stand_ins_gfx_api.text_get_info = test_stand_ins.text_get_info;
    if (test_stand_ins.text_update) test_stand_ins_gfx_api.text_update = test_stand_ins.text_update;
    return &test_stand_ins_gfx_api;
}

static void *test_stand_ins_platform(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    test_stand_ins_platform_api = *(const cog_platform_api *)current;
    test_stand_ins_platform_api.get_platform_info =
        test_stand_ins.get_platform_info ? test_stand_ins.get_platform_info : test_stand_ins_get_linux_info;
    return &test_stand_ins_platform_api;
}

static void *test_stand_ins_text_input(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    test_stand_ins_text_input_api = *(const cog_text_input_api *)current;
    if (test_stand_ins.set_text_input) test_stand_ins_text_input_api.set_text_input = test_stand_ins.set_text_input;
    if (test_stand_ins.set_text_input_area)
        test_stand_ins_text_input_api.set_text_input_area = test_stand_ins.set_text_input_area;
    return &test_stand_ins_text_input_api;
}

// A child's composition after what it registered already, test_register_headless's at least: the stand-ins' gfx,
// platform and text input over what is there, and the apis filled.
static inline void test_compose_stand_ins(void) {
    cog_api_register(COG_GFX_API, test_stand_ins_gfx, nullptr);
    cog_api_register(COG_PLATFORM_API, test_stand_ins_platform, nullptr);
    cog_api_register(COG_TEXT_INPUT_API, test_stand_ins_text_input, nullptr);
    test_get_apis();
}

// A child's whole composition on headless platform, gfx, network and audio: the stand-ins over them, and the apis
// filled.
static inline void test_compose_headless(void) {
    test_register_headless();
    test_compose_stand_ins();
}
