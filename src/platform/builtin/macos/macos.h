// What macOS's AppKit files in platform/macos/ offer each other, in Objective-C. All of it is the main thread's.

#ifndef COG_PLATFORM_MACOS_H
#define COG_PLATFORM_MACOS_H

#import <AppKit/AppKit.h>

#include "platform/builtin/platform.h"

#include <stdint.h>

// Makes the window, its view and the view's CAMetalLayer, with changes applied, and brings it forward: NULL, or why
// it could not. A windowed test run's window floats: above every other application's normal window and on every
// Space, shown without becoming key, and never going fullscreen.
const char *cog_macos_open_window(const cog_window_changes *changes, bool floating);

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

// Closes the window for good, as the loop ends, which takes it off the screen at once; and frees it, once the GPU's
// surface is done with its layer.
void cog_macos_hide_window(void);
void cog_macos_free_window(void);

// The window; nil before it opens and once it closes.
NSWindow *cog_macos_window(void);

// The cursor, cursor.m's. Applies the cursor's changes asked to the open window, holding the lock where it is asked
// and the window has focus as last reported.
void cog_macos_apply_cursor(const cog_window_changes *changes);

// As the window becomes key or stops being key, or closes: holds the lock asked, or lets it go and forgets the ask.
void cog_macos_cursor_focus(bool focused);

// The cursor the content view's cursor rect shows.
NSCursor *cog_macos_cursor_shown(void);

// Whether the lock holds the cursor detached from the mouse.
bool cog_macos_cursor_locked(void);

// The mouse, mouse.m's. Records event where it is the mouse's in the window: a move, a drag, a button or a scroll.
void cog_macos_read_mouse(NSEvent *event);

// Records event where it is a key's going down or up or a change of the modifiers, and gives whether it is kept from
// AppKit: a key's going down or up without ⌘, which no menu item takes, so no responder beeps for it. A key going down
// kept from AppKit goes to the text input system instead, while text input is on.
bool cog_macos_read_key(NSEvent *event);

// Records key going down: the system's repeat where repeat, else a press.
void cog_macos_press_key(cog_key key, bool repeat);

// Reads the current layout's labels, and again whenever the selected input source changes, as the main run loop
// delivers it. Called once, as the engine starts with a window to come.
void cog_macos_follow_layout(void);

// The window's content view, nswindow.m's, hosting the CAMetalLayer; text.m makes it an NSTextInputClient.
@interface CogView : NSView
@end

// Text input, text.m's. Applies text input's change and the candidate area asked, if any, to the open window: on, the
// content view becomes its first responder; off, the window does, committing a composition where one is marked.
void cog_macos_apply_text_input(const cog_window_changes *changes);

// While text input is on, hands event, key going down, which the pump keeps from AppKit, to the text input system
// through the content view's interpretKeyEvents:, reading the key unless the input method takes it, and gives true;
// false while text input is off, reading nothing.
bool cog_macos_type_key(NSEvent *event, cog_key key);

#endif // COG_PLATFORM_MACOS_H
