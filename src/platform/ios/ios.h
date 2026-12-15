// What iOS's UIKit files in platform/ios/ offer each other, in Objective-C. All of it is the main thread's.

#ifndef COG_PLATFORM_IOS_H
#define COG_PLATFORM_IOS_H

#import <UIKit/UIKit.h>

#include "platform/platform.h"

// Makes the window over the whole of scene, its root view controller's view hosting a CAMetalLayer at the screen's
// native scale, shows it and reports its state: NULL, or why it could not.
const char *cog_ios_open_window(UIWindowScene *scene);

// The CAMetalLayer the window's view hosts, for gfx's surface; NULL before the window opens.
void *cog_ios_metal_layer(void);

#endif // COG_PLATFORM_IOS_H
