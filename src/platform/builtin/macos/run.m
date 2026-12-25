// cog_run on macOS: the main loop on the main thread, windowless until the first window setter, then paced by the
// display link; and cog_test_run, whose steps the test paces (api.md, Main loop, Tests; architecture.md, Main loop,
// Window, Platform code, Entry points and Testing).
//
// While windowless, no NSApplication is made: frames run as updates fall due, sleeping between them, as on the other
// systems. The first frame that finds a setter called makes the application and opens the window. From then on, a
// CVDisplayLink paces the frames, since NSView.displayLink arrives in macOS 14, whose callback only wakes the main
// thread, posting an application-defined event, as GLFW's empty event does. The main thread reads AppKit's events
// itself with nextEventMatchingMask: rather than [NSApp run], so the loop stays cog's. With vsync off no tick is waited
// for: a frame that presented is followed at once, each taking the events waiting as it begins, and after any other, as
// while covered or while an update still runs, the loop sleeps as a windowless one does.
//
// cog_test_run opens a windowed test's window before the body, with no display link, and waits for the window server
// to show it. The test's window floats above every other application's and joins every Space, and the application is
// never activated: the user works in another application meanwhile, and macOS keeps a process started in the
// background from coming forward then, so a window ordered as a game's would open behind theirs, never shown. An
// offscreen test's target touches no AppKit at all, so offscreen the display getters give zeros.
//
// The display getters read the main screen from cog_run's start, and the window's screen from its opening, again
// whenever the window changes screens or the screens' parameters change, when the display link moves to the window's
// display too. The keys' labels are read from the start of cog_run and of a windowed test; an offscreen test keeps
// the US names.
//
// cog_run follows the GameController framework's gamepads, whose changes the main run loop delivers as AppKit's events
// are read. A test follows none, so a pad plugged into the machine never takes a slot the test injects into.
//
// cog_run listens for the system's memory-pressure warnings on a queue of libdispatch's, which windowless frames never
// drain, as the main queue is, and hands each to the loop, which records it at the next frame.

#import <AppKit/AppKit.h>
#import <CoreVideo/CoreVideo.h>

#include "core/api.h"
#include "platform/builtin/macos/macos.h"
#include "platform/builtin/platform.h"
#include "cog.h"

// The subtype of the event the display link posts.
constexpr short tick_subtype = 0x636f;

// How long the main thread waits for a tick before running a frame anyway, so updates go on where the display link
// stops, as while the display sleeps.
constexpr double tick_timeout = 0.1;

// ⌘Q and the Dock's Quit are the close event, as the close button is, rather than ending the process at once: with no
// close callback, they end cog_run as platform_api->quit does. A change of the screens' parameters, such as a display's
// mode, reports the display anew.
@interface CogApplicationDelegate : NSObject <NSApplicationDelegate>
@end

@implementation CogApplicationDelegate

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender {
    cog_event_record((cog_event){COG_EVENT_CLOSE});
    return NSTerminateCancel;
}

- (void)applicationDidChangeScreenParameters:(NSNotification *)notification {
    cog_macos_follow_display();
}

@end

static CogApplicationDelegate *app_delegate;

// The display link, and whether a tick's event waits in the queue, an atomic, so ticks the main thread has not yet
// taken post no more.
static CVDisplayLinkRef display_link;
static bool tick_posted;

// The main menu: the application's menu, with Hide on ⌘H and Quit on ⌘Q.
static NSMenu *main_menu(void) {
    NSMenu *bar = [NSMenu new];
    NSMenuItem *item = [NSMenuItem new];
    [bar addItem:item];
    NSMenu *menu = [NSMenu new];
    NSString *name = NSProcessInfo.processInfo.processName;
    [menu addItemWithTitle:[@"Hide " stringByAppendingString:name] action:@selector(hide:) keyEquivalent:@"h"];
    [menu addItemWithTitle:[@"Quit " stringByAppendingString:name] action:@selector(terminate:) keyEquivalent:@"q"];
    item.submenu = menu;
    return bar;
}

// An ordinary application, with a Dock icon and a menu bar, which a program started from a terminal becomes, brought
// forward unless it is a test run's.
static void make_application(bool bring_forward) {
    [NSApplication sharedApplication];
    NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
    NSApp.mainMenu = main_menu();
    app_delegate = [CogApplicationDelegate new];
    NSApp.delegate = app_delegate;
    [NSApp finishLaunching];
    // AppKit holds back a posted event until its queue has been read once.
    [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:NSDate.distantPast inMode:NSDefaultRunLoopMode dequeue:NO];
    if (!bring_forward) return;
    // As SDL and the Go engine's AppKit host bring a window forward: activate alone, macOS 14's, never activates a
    // process started with no terminal in front, and an inactive application's window cannot go fullscreen. It comes
    // first, since called after activateIgnoringOtherApps: it leaves the application inactive, its window behind the
    // application in front, which never lets it be seen.
    if ([NSApp respondsToSelector:@selector(activate)]) [NSApp activate];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
}

// Wakes the main thread with a tick's event, unless one waits in the queue already. From any thread.
static void post_tick(void) {
    if (__atomic_exchange_n(&tick_posted, true, __ATOMIC_ACQ_REL)) return;
    @autoreleasepool {
        [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                            location:NSZeroPoint
                                       modifierFlags:0
                                           timestamp:0
                                        windowNumber:0
                                             context:nil
                                             subtype:tick_subtype
                                               data1:0
                                               data2:0]
                 atStart:NO];
    }
}

// The display link's callback, on its own thread.
static CVReturn tick(CVDisplayLinkRef, const CVTimeStamp *, const CVTimeStamp *, CVOptionFlags, CVOptionFlags *,
                     void *) {
    post_tick();
    return kCVReturnSuccess;
}

// CVDisplayLink is deprecated from macOS 15, but its successor arrives in macOS 14, after cog's oldest.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

// Starts the display link on the window's display: NULL, or why it could not.
static const char *start_display_link(void) {
    if (CVDisplayLinkCreateWithCGDisplay(cog_macos_window_display(), &display_link) != kCVReturnSuccess)
        return "no display link";
    CVDisplayLinkSetOutputCallback(display_link, tick, nullptr);
    if (CVDisplayLinkStart(display_link) != kCVReturnSuccess) return "the display link does not start";
    return nullptr;
}

void cog_macos_follow_display(void) {
    cog_macos_report_display();
    if (display_link) CVDisplayLinkSetCurrentCGDisplay(display_link, cog_macos_window_display());
}

uint32_t cog_macos_display_link_display(void) {
    return display_link ? CVDisplayLinkGetCurrentCGDisplay(display_link) : 0;
}

static void stop_display_link(void) {
    if (!display_link) return;
    CVDisplayLinkStop(display_link);
    CVDisplayLinkRelease(display_link);
    display_link = nullptr;
}

#pragma clang diagnostic pop

// The memory-pressure warnings' source, while cog_run runs.
static dispatch_source_t memory_warnings;

static void warn_of_low_memory(void *) {
    cog_loop_low_memory();
}

static void start_memory_warnings(void) {
    memory_warnings =
        dispatch_source_create(DISPATCH_SOURCE_TYPE_MEMORYPRESSURE, 0,
                               DISPATCH_MEMORYPRESSURE_WARN | DISPATCH_MEMORYPRESSURE_CRITICAL,
                               dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
    dispatch_source_set_event_handler_f(memory_warnings, warn_of_low_memory);
    dispatch_resume(memory_warnings);
}

static void stop_memory_warnings(void) {
    dispatch_source_cancel(memory_warnings);
    memory_warnings = nil;
}

// The surface's size, the window's or a test's target's: the size reported last.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

// Makes the application and opens the window, a game's or a test run's, with gfx's device and surface unless a test
// put its own surface in place: NULL, or why it could not.
static const char *open_unpaced_window(const cog_window_changes *changes, bool for_test) {
    if (!NSApp) make_application(!for_test);
    const char *reason = cog_macos_open_window(changes, for_test);
    if (reason) return reason;
    cog_macos_report_display();
    cog_loop_open_window(&(cog_gfx_window){.metal_layer = cog_macos_metal_layer(), .pixels = reported_pixels});
    return nullptr;
}

// cog_run's: the window, then its display link.
static const char *open_window(const cog_window_changes *changes) {
    const char *reason = open_unpaced_window(changes, false);
    return reason ? reason : start_display_link();
}

// cog_test_run's: the window, floating, with no display link.
static const char *open_test_window(const cog_window_changes *changes) {
    return open_unpaced_window(changes, true);
}

// The next event in the queue, waiting for one until then, or nil.
static NSEvent *next_event(NSDate *until) {
    return [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until inMode:NSDefaultRunLoopMode dequeue:YES];
}

// Hands AppKit an event, the mouse's recorded first, unless it is a tick, which it takes from the queue instead, or a
// key kept from it, which it records. True for a tick.
static bool handle(NSEvent *event) {
    if (event.type == NSEventTypeApplicationDefined && event.subtype == tick_subtype) {
        __atomic_store_n(&tick_posted, false, __ATOMIC_RELEASE);
        return true;
    }
    cog_macos_read_mouse(event);
    if (!cog_macos_read_key(event)) [NSApp sendEvent:event];
    return false;
}

// Step 1: the window opened if a setter asked for it, the changes asked applied, and the events waiting handed to
// AppKit.
static void begin_frame(void) {
    cog_window_begin_frame(open_window, cog_macos_apply_window_changes);
    if (!cog_window_is_open()) return;
    @autoreleasepool {
        for (NSEvent *event; (event = next_event(NSDate.distantPast));) handle(event);
    }
}

// Hides the window if it opened, as the loop ends, and stops the display link, which has no frame left to pace.
static void hide_window(void) {
    if (!cog_window_is_open()) return;
    stop_display_link();
    cog_macos_hide_window();
}

// The hooks of the window and its surface, but those a test put in place, and the layout's labels.
static void use_window_hooks(void) {
    cog_macos_follow_layout();
    cog_hooks.begin_frame = begin_frame;
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_window;
    if (!cog_hooks.present) cog_hooks.present = cog_loop_present_window;
    cog_hooks.hide_window = hide_window;
}

// Ends the loop: the last update waited for, the window hidden, and what the engine held let go, the window with it if
// it opened.
static void end_loop(void) {
    cog_loop_stop();
    cog_device_stop();
    if (cog_window_is_open()) cog_macos_free_window();
}

// Waits for the display link's next tick, handing AppKit the events that come before it.
static void wait_for_tick(void) {
    NSDate *until = [NSDate dateWithTimeIntervalSinceNow:tick_timeout];
    while (true) @autoreleasepool {
        NSEvent *event = next_event(until);
        if (!event || handle(event)) return;
    }
}

// While the window is open, which it never is without gfx, and vsync on.
static bool is_paced_by_ticks(void) {
    return cog_window_is_open() && cog_loop_gfx_get()->is_vsync_on();
}

void platform_run(void) {
    use_window_hooks();
    cog_macos_report_display();
    start_memory_warnings();
    cog_loop_start();
    cog_device_start();
    cog_apple_gamepads_start();
    while (true) @autoreleasepool {
        if (!cog_loop_frame()) break;
        if (is_paced_by_ticks())
            wait_for_tick();
        else if (!cog_loop_has_presented())
            cog_loop_sleep();
    }
    end_loop();
    cog_apple_gamepads_stop();
    stop_memory_warnings();
}

// Waits until the window server shows the window, handing AppKit its events meanwhile, since a test's steps would
// otherwise come before it and find the window occluded, drawing nothing. AppKit learns it from the window server as
// it reads its events, and each change of the window's occlusion posts a tick to wake the wait. The window floats, so
// only a locked screen, a sleeping display or another floating window, such as another test's, keeps it hidden: with
// no time limit, it waits for them to go.
static void wait_until_shown(void) {
    id observer = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidChangeOcclusionStateNotification
                                                                  object:nil
                                                                   queue:nil
                                                              usingBlock:^(NSNotification *) {
                                                                post_tick();
                                                              }];
    while (!cog_macos_window_shown()) @autoreleasepool {
            handle(next_event(NSDate.distantFuture));
        }
    [NSNotificationCenter.defaultCenter removeObserver:observer];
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
    } else {
        use_window_hooks();
        cog_loop_start();
        cog_device_start();
        platform_set_window_size(desc.size);
        cog_window_begin_frame(open_test_window, cog_macos_apply_window_changes);
        wait_until_shown();
    }
    int code;
    @autoreleasepool {
        code = cog_test_body(body, payload);
    }
    end_loop();
    return code;
}

bool cog_macos_has_application(void) {
    return NSApp != nil;
}

void cog_macos_terminate(void) {
    [NSApp terminate:nil];
}
