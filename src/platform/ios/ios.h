// What iOS's UIKit files in platform/ios/ offer each other, and iOS's tests the part in C. All of it is the main
// thread's.

#ifndef COG_PLATFORM_IOS_H
#define COG_PLATFORM_IOS_H

#include "platform/platform.h"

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
// native scale, shows it and reports its state: NULL, or why it could not.
const char *cog_ios_open_window(UIWindowScene *scene);

// The window's view, window.m's, hosting the CAMetalLayer and taking touches; keyboard.m has it take keys.
@interface CogView : UIView
@end

// The window's view; nil before the window opens.
CogView *cog_ios_view(void);

// The CAMetalLayer the window's view hosts, for gfx's surface; NULL before the window opens.
void *cog_ios_metal_layer(void);

// The window's focus, which is the scene's being active: reported at once while the window is open.
void cog_ios_window_focus(bool focused);

// Text input, keyboard.m's. Applies text input's change asked, if any, to the open window: on, the hidden text view
// becomes the first responder, showing the on-screen keyboard where no hardware keyboard is attached; off, the window's
// view does, hiding it. Either takes the keys. As the window opens, it is applied as asked, off where it was not.
void cog_ios_apply_text_input(const cog_window_changes *changes);

#endif

#endif // COG_PLATFORM_IOS_H
