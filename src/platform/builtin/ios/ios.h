// What iOS's UIKit files in platform/ios/ offer each other, and iOS's tests the part in C. All of it is the main
// thread's.

#ifndef COG_PLATFORM_IOS_H
#define COG_PLATFORM_IOS_H

#include "platform/builtin/platform.h"

// The scene's trips to the background and back, as the scene delegate hears them (architecture.md, Window events and
// lifecycle); each called again before the other does nothing. Entering the background pauses the frames, then
// suspends the loop: under cog_run the suspending frame runs before it returns, inside a background task, since Metal
// refuses GPU work and iOS may suspend the app once it has; in a windowed test the step that pumped the run loop runs
// it. Entering the foreground starts the frames again, the first resuming the loop, so the time the scene takes to
// show counts as time away; a windowed test's next step resumes it.
void cog_ios_enter_background(void);
void cog_ios_enter_foreground(void);

// Runs a frame, as the display link's ticks and the windowless timer do, then, while windowless, sets the timer to
// the time the next frame has something to do.
void cog_ios_run_frame(void);

#ifdef __OBJC__

#import <UIKit/UIKit.h>

// Makes the window over the whole of scene, its root view controller's view hosting a CAMetalLayer at the screen's
// native scale and supporting the orientation changes asked, shows it and reports its state and its screen's: NULL, or
// why it could not.
const char *cog_ios_open_window(UIWindowScene *scene, const cog_window_changes *changes);

// The open window's changes asked since it opened: text input's, and the orientation, which turns the scene where it
// shows another.
void cog_ios_apply_window_changes(const cog_window_changes *changes);

// Reports the display, screen, as it now is: as the loop starts, and as the scene turns.
void cog_ios_report_display(UIScreen *screen);

// The window's view, window.m's, hosting the CAMetalLayer and taking touches; keyboard.m has it take keys.
@interface CogView : UIView
@end

// The window's view; nil before the window opens.
CogView *cog_ios_view(void);

// The CAMetalLayer the window's view hosts, for gfx's surface; NULL before the window opens.
void *cog_ios_metal_layer(void);

// The window's focus, which is the scene's being active: reported at once while the window is open.
void cog_ios_window_focus(bool focused);

// Text input, keyboard.m's. Applies text input's change asked, if any, to the open window: on, the hidden text
// field, emptied and given the kind's traits, becomes the first responder, showing the on-screen keyboard where no
// hardware keyboard is attached; off, its marked text committed, the window's view does, hiding it. Either takes the
// keys. As the window opens, it is applied as asked, off where it was not.
void cog_ios_apply_text_input(const cog_window_changes *changes);

// Makes the responder text input asks for the first responder again, the text field while it is on and the window's
// view while off, as after the view moved to a new view controller, which took the first responder from it.
void cog_ios_take_keys(void);

#endif

#endif // COG_PLATFORM_IOS_H
