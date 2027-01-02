// The icons a Linux bundle has beside its executable, laid beside the tests' program and removed as its child ends, for
// the X11 and the Wayland window's tests. Included after _DEFAULT_SOURCE is defined, as folders.h is.

#pragma once

#include "folders.h"
#include "test.h"

#include "cog.h"
#include "core/api.h"
#include "gfx/mcp.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

// A PNG of 24 by 24 pixels in RGBA, each 200, 100, 50 and, its alpha, 128.
static const uint8_t translucent_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00,
    0x00, 0x18, 0x00, 0x00, 0x00, 0x18, 0x08, 0x06, 0x00, 0x00, 0x00, 0xe0, 0x77, 0x3d, 0xf8, 0x00, 0x00, 0x00,
    0x25, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0x38, 0x91, 0x62, 0xd4, 0x40, 0x4b, 0xcc, 0x30, 0x6a, 0xc1,
    0xa8, 0x05, 0xa3, 0x16, 0x8c, 0x5a, 0x30, 0x6a, 0xc1, 0xa8, 0x05, 0xa3, 0x16, 0x8c, 0x5a, 0x30, 0x34, 0x2c,
    0x00, 0x00, 0x7c, 0xfc, 0x33, 0xbd, 0x84, 0x0b, 0xe2, 0x31, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44,
    0xae, 0x42, 0x60, 0x82,
};

static inline void remove_icons(void) {
    char icons[path_size];
    snprintf(icons, sizeof icons, "%s/icons", exe_folder);
    remove_tree(icons);
}

static inline void put_icon(int size, cog_bytes png) {
    char path[128];
    snprintf(path, sizeof path, "icons/hicolor/%dx%d/apps/test-platform.png", size, size);
    put_bytes(exe_folder, path, png.ptr, png.size);
}

// A PNG of size by size pixels in RGB, each 10, 20 and 30.
static inline void put_opaque_icon(int size) {
    const size_t byte_count = (size_t)size * (size_t)size * 4;
    uint8_t *pixels = core_api->alloc(byte_count);
    for (size_t i = 0; i < byte_count; i++) pixels[i] = (uint8_t)((i % 4 + 1) * 10);
    cog_bytes png = cog_gfx_encode_png((cog_bytes){pixels, byte_count}, (cog_size){size, size}, false);
    put_icon(size, png);
    core_api->free((void *)png.ptr);
    core_api->free(pixels);
}

// Lays the icons of 16, 24 and 256 pixels, that of 24 translucent, in a folder that the child does not run in.
static inline void put_icons(void) {
    find_exe_folder();
    atexit(remove_icons);
    put_opaque_icon(16);
    put_icon(24, COG_BYTES(translucent_png));
    put_opaque_icon(256);
    go_to("/");
}
