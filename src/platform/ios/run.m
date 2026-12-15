// cog_run on iOS, which hands the process to UIKit and never returns, and the app and scene delegates UIKit looks up by
// name, beside it so a static link brings them along (api.md, Main loop; architecture.md, Main loop, Window, Platform
// code and Entry points).
//
// cog_run calls UIApplicationMain with cog's app delegate and the process's own arguments. UIKit then connects the
// scene the bundle's scene manifest describes, whose delegate, cog's, keeps it and starts the loop in UIKit's run loop,
// windowless: a run loop timer runs each frame as updates fall due, as the other systems sleep between them. The first
// frame that finds a window setter called opens the window on the scene, with gfx's device and surface, so a setter
// called in main() opens it at the first frame. From then on a CADisplayLink on the main run loop runs the frames, one
// at each of its ticks.
//
// cog_quit stops the frames once the loop has ended, its writes waited for, and UIKit keeps the app.

#import <QuartzCore/CADisplayLink.h>
#import <UIKit/UIKit.h>

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/ios/ios.h"
#include "platform/platform.h"
#include "cog.h"

#include <crt_externs.h>
#include <math.h>

// The windowless frames' timer's interval, longer than any run: a timer that repeats stays valid, so each frame sets
// when it fires next, where one that does not would end at its first firing.
constexpr CFTimeInterval windowless_interval = 1e9;

// The scene UIKit connected, which the window opens on; nil until the scene delegate hears of it.
static UIWindowScene *scene;

// What runs the frames: the timer while windowless, then the display link.
static CFRunLoopTimerRef timer;
static CADisplayLink *display_link;

static void run_frame(void);

// The display link's target.
@interface CogFrameTarget : NSObject
@end

@implementation CogFrameTarget

- (void)tick:(CADisplayLink *)link {
    run_frame();
}

@end

static void timer_fired(CFRunLoopTimerRef, void *) {
    run_frame();
}

// Starts the windowless frames' timer, its first frame at once.
static void start_timer(void) {
    timer = CFRunLoopTimerCreate(nullptr, CFAbsoluteTimeGetCurrent(), windowless_interval, 0, 0, timer_fired, nullptr);
    CFRunLoopAddTimer(CFRunLoopGetMain(), timer, kCFRunLoopCommonModes);
}

static void stop_timer(void) {
    if (!timer) return;
    CFRunLoopTimerInvalidate(timer);
    CFRelease(timer);
    timer = nullptr;
}

static void start_display_link(void) {
    display_link = [CADisplayLink displayLinkWithTarget:[CogFrameTarget new] selector:@selector(tick:)];
    [display_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}

static void stop_display_link(void) {
    [display_link invalidate];
    display_link = nil;
}

// Runs a frame, then, while windowless, sets the timer to the time the next frame has something to do. Once the loop
// has quit, nothing runs frames.
static void run_frame(void) {
    bool going;
    @autoreleasepool {
        going = cog_loop_frame();
    }
    if (!going) {
        stop_timer();
        stop_display_link();
        cog_loop_stop();
        return;
    }
    if (!timer) return;
    double wait = cog_loop_next_frame_time() - cog_hooks.clock();
    CFRunLoopTimerSetNextFireDate(timer, CFAbsoluteTimeGetCurrent() + fmax(wait, 0));
}

// The changes asked of the open window: title, size, minimum size and resizability do nothing more on iOS, where the
// window is the scene's whole screen.
static void apply_window_changes(const cog_window_changes *) {}

// The surface's size: the window's, as reported last.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

// The window, with gfx's device and surface unless a test put its own surface in place, then the display link in the
// timer's place: NULL, or why it could not.
static const char *open_window(const cog_window_changes *) {
    const char *reason = cog_ios_open_window(scene);
    if (reason) return reason;
    if (cog_hooks.acquire == cog_gfx_acquire_window)
        cog_gfx_open_window(&(cog_gfx_window){.metal_layer = cog_ios_metal_layer(), .pixels = reported_pixels});
    stop_timer();
    start_display_link();
    return nullptr;
}

// Step 1: the window opened if a setter asked for it.
static void begin_frame(void) {
    cog_window_begin_frame(open_window, apply_window_changes);
}

@interface CogApplicationDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation CogApplicationDelegate
@end

// The first scene UIKit connects is the window's, and starts the loop.
@interface CogSceneDelegate : UIResponder <UIWindowSceneDelegate>
@end

@implementation CogSceneDelegate

- (void)scene:(UIScene *)connected
    willConnectToSession:(UISceneSession *)session
                 options:(UISceneConnectionOptions *)options {
    if (scene || ![connected isKindOfClass:[UIWindowScene class]]) return;
    scene = (UIWindowScene *)connected;
    cog_loop_start();
    start_timer();
}

@end

void cog_run(void) {
    cog_hooks.begin_frame = begin_frame;
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_window;
    if (!cog_hooks.present) cog_hooks.present = cog_gfx_present_window;
    NSString *delegate;
    @autoreleasepool {
        delegate = NSStringFromClass([CogApplicationDelegate class]);
    }
    UIApplicationMain(*_NSGetArgc(), *_NSGetArgv(), nil, delegate);
}
