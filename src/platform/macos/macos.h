// What macOS's AppKit files in platform/macos/ offer each other. All of it is the main thread's.

#ifndef COG_PLATFORM_MACOS_H
#define COG_PLATFORM_MACOS_H

#include "cog.h"

#include <stdint.h>

// Makes the window, its view and the view's CAMetalLayer, and brings it forward: NULL, or why it could not.
const char *cog_macos_open_window(void);

// The window's content in pixels now, for gfx's surface.
cog_size cog_macos_window_pixels(void);

// The display the window is on, for the display link.
uint32_t cog_macos_window_display(void);

// Closes the window for good, as cog_run ends.
void cog_macos_close_window_now(void);

#endif // COG_PLATFORM_MACOS_H
