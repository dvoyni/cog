// cog_run on iOS, which hands the process to UIKit and never returns, the app and scene delegates UIKit looks up by
// name, beside it so a static link brings them along, and cog_test_run (api.md, Main loop, Tests; architecture.md, Main
// loop, Window, Platform code, Entry points and Testing).
//
// cog_run calls UIApplicationMain with cog's app delegate and the process's own arguments. UIKit then connects the
// scene the bundle's scene manifest describes, whose delegate, cog's, keeps it and starts the loop in UIKit's run loop,
// windowless: a run loop timer runs each frame as updates fall due, as the other systems sleep between them. The first
// frame that finds a window setter called opens the window on the scene, with gfx's device and surface, so a setter
// called in main() opens it at the first frame. From then on a CADisplayLink on the main run loop runs the frames, one
// at each of its ticks.
//
// cog_quit stops the frames once the loop has ended, its writes waited for, and UIKit keeps the app.
//
// cog_test_run runs an offscreen test's body directly, touching no UIKit, so a plain executable, as xcrun simctl spawn
// runs, runs it. A windowed test needs an app: cog_test_run hands the process to UIKit as cog_run does, and once the
// scene has connected and UIKit has launched, opens the window with no display link nor timer, waits until UIKit shows
// the scene, and calls the body. Each of its steps pumps the main run loop, as SDL's UIKit main does, before its frame.
// UIKit never gives the process back, so once the body returns the process exits with its code.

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

// A windowed test's body and payload, kept from cog_test_run until the scene connects. body is NULL under cog_run.
static struct {
    cog_test_fn body;
    void *payload;
} windowed_test;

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

// Each frame the screen shows, at its maximum rate, as SDL asks: on ProMotion iPhones, above 60 Hz once the bundle's
// Info.plist sets CADisableMinimumFrameDurationOnPhone.
static void start_display_link(void) {
    display_link = [CADisplayLink displayLinkWithTarget:[CogFrameTarget new] selector:@selector(tick:)];
    float maximum = (float)scene.screen.maximumFramesPerSecond;
    display_link.preferredFrameRateRange = CAFrameRateRangeMake(maximum, maximum, maximum);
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

// The surface's size: the window's, as reported last.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

// cog_test_run's window, whose steps the test paces, with gfx's device and surface unless a test put its own surface in
// place: NULL, or why it could not.
static const char *open_test_window(const cog_window_changes *changes) {
    const char *reason = cog_ios_open_window(scene, changes);
    if (reason) return reason;
    if (cog_hooks.acquire == cog_gfx_acquire_window)
        cog_gfx_open_window(&(cog_gfx_window){.metal_layer = cog_ios_metal_layer(), .pixels = reported_pixels});
    return nullptr;
}

// cog_run's: the window, then the display link in the timer's place.
static const char *open_window(const cog_window_changes *changes) {
    const char *reason = open_test_window(changes);
    if (reason) return reason;
    stop_timer();
    start_display_link();
    return nullptr;
}

// Step 1: the window opened if a setter asked for it.
static void begin_frame(void) {
    cog_window_begin_frame(open_window, cog_ios_apply_window_changes);
}

// Hands UIKit what waits in the main run loop, as SDL's UIKit main does between its frames: the sources ready run, one
// after another, until none is, with no wait for more.
static void pump_run_loop(void) {
    while (CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true) == kCFRunLoopRunHandledSource) {}
}

// A windowed test's step 1: the main run loop pumped, then the window's changes applied.
static void begin_test_frame(void) {
    @autoreleasepool {
        pump_run_loop();
    }
    cog_window_begin_frame(open_test_window, cog_ios_apply_window_changes);
}

// The hooks of the window and its surface, but those a test put in place, with begin as the frames' step 1.
static void use_window_hooks(void (*begin)(void)) {
    cog_hooks.begin_frame = begin;
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_window;
    if (!cog_hooks.present) cog_hooks.present = cog_gfx_present_window;
}

// Whether UIKit shows the scene: in the foreground, active or not.
static bool scene_shown(void) {
    UISceneActivationState state = scene.activationState;
    return state == UISceneActivationStateForegroundActive || state == UISceneActivationStateForegroundInactive;
}

// Runs the main run loop until UIKit shows the scene, since a test's steps would otherwise come before the window can
// be drawn: on a locked screen it waits, with no time limit, for it to be unlocked. Each change of the scene's state
// stops the run loop's run, which wakes the wait to read it.
static void wait_until_shown(void) {
    NSArray<NSNotificationName> *changes = @[ UISceneWillEnterForegroundNotification, UISceneDidActivateNotification ];
    NSMutableArray *observers = [NSMutableArray array];
    for (NSNotificationName change in changes)
        [observers addObject:[NSNotificationCenter.defaultCenter addObserverForName:change
                                                                             object:scene
                                                                              queue:nil
                                                                         usingBlock:^(NSNotification *) {
                                                                           CFRunLoopStop(CFRunLoopGetMain());
                                                                         }]];
    while (!scene_shown()) @autoreleasepool {
            [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:NSDate.distantFuture];
        }
    for (id observer in observers) [NSNotificationCenter.defaultCenter removeObserver:observer];
}

// Calls a test's body, then ends the loop: the body's exit code.
static int run_body(cog_test_fn body, void *payload) {
    int code;
    @autoreleasepool {
        code = cog_test_body(body, payload);
    }
    cog_loop_stop();
    return code;
}

// A windowed test, once UIKit has launched: the window cog_test_run asked for opened before the body, which runs on the
// main thread once UIKit shows it, then the process ended with the body's exit code, as UIKit never gives it back.
static void run_windowed_test(void) {
    cog_loop_start();
    cog_window_begin_frame(open_test_window, cog_ios_apply_window_changes);
    wait_until_shown();
    exit(run_body(windowed_test.body, windowed_test.payload));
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
    if (windowed_test.body) {
        // Once UIKit's launch has run its course and the run loop runs in its default mode again, as SDL calls its
        // main from the launch's end.
        CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopDefaultMode, ^{
          run_windowed_test();
        });
        return;
    }
    cog_ios_report_display(scene.screen);
    cog_loop_start();
    start_timer();
}

// The scene turned, or its screen changed, with the window or without it.
- (void)windowScene:(UIWindowScene *)turned
    didUpdateCoordinateSpace:(id<UICoordinateSpace>)previousCoordinateSpace
        interfaceOrientation:(UIInterfaceOrientation)previousInterfaceOrientation
             traitCollection:(UITraitCollection *)previousTraitCollection {
    if (turned == scene) cog_ios_report_display(scene.screen);
}

@end

// Hands the process to UIKit, with cog's app delegate and the process's own arguments.
[[noreturn]] static void launch_uikit(void) {
    NSString *delegate;
    @autoreleasepool {
        delegate = NSStringFromClass([CogApplicationDelegate class]);
    }
    UIApplicationMain(*_NSGetArgc(), *_NSGetArgv(), nil, delegate);
    // UIKit ends the process itself.
    abort();
}

void cog_run(void) {
    use_window_hooks(begin_frame);
    launch_uikit();
}

int cog_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    if (desc.offscreen) {
        // The offscreen target, unless a test put its own in place; no begin_frame, so no window opens.
        if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_offscreen;
        if (!cog_hooks.present) cog_hooks.present = cog_gfx_present_offscreen;
        cog_loop_start();
        if (cog_hooks.acquire == cog_gfx_acquire_offscreen) cog_gfx_open_offscreen(reported_pixels);
        return run_body(body, payload);
    }
    // UIKit runs an app alone: the main bundle of a plain executable has no identifier.
    if (!NSBundle.mainBundle.bundleIdentifier) {
        cog_fail_at_call("cog_test_run", "a window needs an app: a plain executable, as xcrun simctl spawn runs, runs "
                                         "offscreen tests only");
        return 1;
    }
    windowed_test.body = body;
    windowed_test.payload = payload;
    // The window, asked for as a game's setter in main() asks, opens once the scene has connected.
    cog_set_window_size(desc.size);
    use_window_hooks(begin_test_frame);
    launch_uikit();
}
