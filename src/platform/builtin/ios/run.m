// cog_run on iOS, builtin platform's run, which hands the process to UIKit and never returns, the app and scene
// delegates UIKit looks up by name, beside it so a static link brings them along with builtin platform's struct, which
// names run, and cog_test_run, its test_run (api.md, Main loop, Tests; architecture.md, Main loop, Window, Platform
// code, Entry points and Testing).
//
// cog_run calls UIApplicationMain with cog's app delegate and the process's own arguments. UIKit then connects the
// scene the bundle's scene manifest describes, whose delegate, cog's, keeps it and starts the loop in UIKit's run loop,
// windowless: a run loop timer runs each frame as updates fall due, as the other systems sleep between them. The first
// frame that finds a window setter called opens the window on the scene, with gfx's device and surface, so a setter
// called in main() opens it at the first frame. From then on a CADisplayLink on the main run loop runs the frames, one
// at each of its ticks.
//
// UIKit's lifecycle drives the loop's (architecture.md, Window events and lifecycle). The scene's resigning active, as
// for a call's banner, Control Center or the app switcher, is a focus loss, and its becoming active the gain; frames go
// on meanwhile. Its trip to the background suspends the loop, and the first frame after its return resumes it. The app
// delegate hears the memory warning, which the loop delivers at the next update. platform_api->quit does nothing on
// iOS, whose apps never quit themselves, so the frames run as long as the app does.
//
// cog_run follows the GameController framework's gamepads from the loop's start, windowless or not, for the app's
// life: their changes come on the main queue, which UIKit's run loop serves. A test follows none, so a pad connected to
// the Mac never takes a slot the test injects into.
//
// cog_test_run runs an offscreen test's body directly, touching no UIKit, so a plain executable, as xcrun simctl spawn
// runs, runs it. A windowed test needs an app: cog_test_run hands the process to UIKit as cog_run does, and once the
// scene has connected and UIKit has launched, opens the window with no display link nor timer, waits until UIKit shows
// the scene, and calls the body. Each of its steps pumps the main run loop, as SDL's UIKit main does, before its frame.
// UIKit never gives the process back, so once the body returns the process exits with its code.

#import <QuartzCore/CADisplayLink.h>
#import <UIKit/UIKit.h>

#include "core/api.h"
#include "platform/builtin/ios/ios.h"
#include "platform/builtin/platform.h"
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

// Whether the scene is in the background, from the delegate hearing it enter until it hears it enter the foreground:
// no frame runs meanwhile, since Metal refuses GPU work there.
static bool in_background;

// Set as the scene comes back: the next frame resumes the loop, so the time the scene takes to show again, before the
// display link's first tick, counts as time away rather than as updates owed.
static bool resume_at_next_frame;

// The display link's target.
@interface CogFrameTarget : NSObject
@end

@implementation CogFrameTarget

- (void)tick:(CADisplayLink *)link {
    cog_ios_run_frame();
}

@end

static void timer_fired(CFRunLoopTimerRef, void *) {
    cog_ios_run_frame();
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

// The display link: each frame the screen shows, at its maximum rate, as SDL asks, so on ProMotion iPhones above 60 Hz
// once the bundle's Info.plist sets CADisableMinimumFrameDurationOnPhone; paused when it starts in the background, as
// when the suspending frame opens the window.
static void start_display_link(void) {
    display_link = [CADisplayLink displayLinkWithTarget:[CogFrameTarget new] selector:@selector(tick:)];
    float maximum = (float)scene.screen.maximumFramesPerSecond;
    display_link.preferredFrameRateRange = CAFrameRateRangeMake(maximum, maximum, maximum);
    display_link.paused = in_background;
    [display_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}

void cog_ios_run_frame(void) {
    if (resume_at_next_frame) {
        resume_at_next_frame = false;
        cog_loop_resume();
    }
    @autoreleasepool {
        cog_loop_frame();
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
    // Off until asked, so the window's view takes the keys from the start.
    cog_ios_apply_text_input(&(cog_window_changes){.text_input_set = true, .text_input = changes->text_input});
    cog_loop_open_window(&(cog_gfx_window){.metal_layer = cog_ios_metal_layer(), .pixels = reported_pixels});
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
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_window;
    if (!cog_hooks.present) cog_hooks.present = cog_loop_present_window;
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
    cog_device_stop();
    return code;
}

// A windowed test, once UIKit has launched: the window cog_test_run asked for opened before the body, which runs on the
// main thread once UIKit shows it, then the process ended with the body's exit code, as UIKit never gives it back.
static void run_windowed_test(void) {
    cog_loop_start();
    cog_device_start();
    cog_window_begin_frame(open_test_window, cog_ios_apply_window_changes);
    wait_until_shown();
    exit(run_body(windowed_test.body, windowed_test.payload));
}

void cog_ios_enter_background(void) {
    if (in_background) return;
    in_background = true;
    stop_timer();
    display_link.paused = YES;
    cog_loop_suspend();
    if (windowed_test.body) return;
    // iOS's grant ends with the task's end; a nil application, as a plain executable has, begins and ends none.
    UIApplication *application = UIApplication.sharedApplication;
    UIBackgroundTaskIdentifier task = [application beginBackgroundTaskWithName:@"cog: the last update"
                                                             expirationHandler:nil];
    @autoreleasepool {
        cog_loop_frame();
    }
    [application endBackgroundTask:task];
}

void cog_ios_enter_foreground(void) {
    if (!in_background) return;
    in_background = false;
    // A windowed test's steps count time in frames, so none passes before its next step.
    if (windowed_test.body) {
        cog_loop_resume();
        return;
    }
    resume_at_next_frame = true;
    if (display_link)
        display_link.paused = NO;
    else
        start_timer();
}

// The memory warning, at the next update.
@interface CogApplicationDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation CogApplicationDelegate

- (void)applicationDidReceiveMemoryWarning:(UIApplication *)application {
    cog_loop_low_memory();
}

@end

// The first scene UIKit connects is the window's, and starts the loop; its activation and trips to the background
// drive the loop's lifecycle.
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
    cog_device_start();
    cog_apple_gamepads_start();
    start_timer();
}

- (void)sceneWillResignActive:(UIScene *)resigning {
    if (resigning == scene) cog_ios_window_focus(false);
}

- (void)sceneDidBecomeActive:(UIScene *)activated {
    if (activated == scene) cog_ios_window_focus(true);
}

- (void)sceneDidEnterBackground:(UIScene *)leaving {
    if (leaving == scene) cog_ios_enter_background();
}

- (void)sceneWillEnterForeground:(UIScene *)returning {
    if (returning == scene) cog_ios_enter_foreground();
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

void platform_run(void) {
    use_window_hooks(begin_frame);
    launch_uikit();
}

int platform_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    if (desc.offscreen) {
        // The offscreen target, unless a test put its own in place; no begin_frame, so no window opens.
        if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_offscreen;
        if (!cog_hooks.present) cog_hooks.present = cog_loop_present_offscreen;
        cog_loop_start();
        cog_device_start();
        cog_loop_open_offscreen(reported_pixels);
        return run_body(body, payload);
    }
    // UIKit runs an app alone: the main bundle of a plain executable has no identifier.
    if (!NSBundle.mainBundle.bundleIdentifier) {
        core_api->fail_at_call("cog_test_run", "a window needs an app: a plain executable, as xcrun simctl spawn runs, runs "
                                         "offscreen tests only");
        cog_test_end();
        return 1;
    }
    windowed_test.body = body;
    windowed_test.payload = payload;
    // The window, asked for as a game's setter in main() asks, opens once the scene has connected.
    platform_set_window_size(desc.size);
    use_window_hooks(begin_test_frame);
    launch_uikit();
}
