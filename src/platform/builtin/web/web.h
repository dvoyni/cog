// platform's web private header: what the canvas's window, its cursor and the display share. All are the main
// thread's.

#ifndef COG_PLATFORM_WEB_H
#define COG_PLATFORM_WEB_H

#include "platform/builtin/platform.h"

#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]

// The cursor over the canvas, platform/web/cursor.c's: applies the shape, visibility and lock of the changes given,
// those that are set, and the shape and visibility at the first call, with the changes the canvas opens with; and
// reports whether the canvas holds the pointer lock now.
void cog_web_apply_cursor(const cog_window_changes *changes);
void cog_web_report_cursor_lock(void);

// The display, platform/web/display.c's: reports the screen as measured now.
void cog_web_report_display(void);

// What the browser refused, the reason in cog.js, length bytes, logged as a failure found later of call: "<call>: the
// browser refused <what>: <reason>".
void cog_web_log_refusal(const char *call, const char *what, size_t length);

#endif // COG_PLATFORM_WEB_H
