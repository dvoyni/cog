// What iOS's UIKit files in platform/ios/ offer each other, in Objective-C. All of it is the main thread's.

#ifndef COG_PLATFORM_IOS_H
#define COG_PLATFORM_IOS_H

#import <UIKit/UIKit.h>

#include "platform/platform.h"

// Makes the window over the whole of scene, its root view controller's view hosting a CAMetalLayer at the screen's
// native scale and supporting the orientation changes asked, shows it and reports its state and its screen's: NULL, or
// why it could not.
const char *cog_ios_open_window(UIWindowScene *scene, const cog_window_changes *changes);

// The open window's changes asked since it opened: the orientation, which turns the scene where it shows another.
void cog_ios_apply_window_changes(const cog_window_changes *changes);

// Reports the display, screen, as it now is: as the loop starts, and as the scene turns.
void cog_ios_report_display(UIScreen *screen);

// The CAMetalLayer the window's view hosts, for gfx's surface; NULL before the window opens.
void *cog_ios_metal_layer(void);

#endif // COG_PLATFORM_IOS_H
