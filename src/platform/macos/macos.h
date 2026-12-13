// What macOS's AppKit files in platform/macos/ offer each other. All of it is the main thread's.

#ifndef COG_PLATFORM_MACOS_H
#define COG_PLATFORM_MACOS_H

#include "platform/platform.h"

#include <stdint.h>

// Makes the window, its view and the view's CAMetalLayer, with changes applied, and brings it forward: NULL, or why
// it could not.
const char *cog_macos_open_window(const cog_window_changes *changes);

// Applies the changes asked since, to the open window.
void cog_macos_apply_window_changes(const cog_window_changes *changes);

// Whether the window server shows the window, some of it visible, as AppKit last heard: wgpu's surface gives no frame
// to draw until it does.
bool cog_macos_window_shown(void);

// The display the window is on, or the main display when it is on none, for the display link.
uint32_t cog_macos_window_display(void);

// Reports the display of the screen the window is on, or of the main screen when there is no window: its frame times
// its backing scale, in pixels, and its maximumFramesPerSecond.
void cog_macos_report_display(void);

// run.m's, when the window may be on another display or a display's mode changed: the display reported anew, and the
// display link, if any, moved to the window's display, so frames follow it.
void cog_macos_follow_display(void);

// Closes the window for good, as cog_run ends.
void cog_macos_close_window_now(void);

#endif // COG_PLATFORM_MACOS_H
