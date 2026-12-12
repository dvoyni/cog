// cog_run on macOS: the main loop on the main thread, windowless until the first window setter, then paced by the
// display link (api.md, Main loop; architecture.md, Main loop, Window, Platform code and Entry points).
//
// While windowless, no NSApplication is made: frames run as updates fall due, sleeping between them, as on the other
// systems. The first frame that finds a setter called makes the application and opens the window. From then on, a
// CVDisplayLink paces the frames, since NSView.displayLink arrives in macOS 14, whose callback only wakes the main
// thread, posting an application-defined event, as GLFW's empty event does. The main thread reads AppKit's events
// itself with nextEventMatchingMask: rather than [NSApp run], so the loop stays cog's.

#import <AppKit/AppKit.h>
#import <CoreVideo/CoreVideo.h>

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/macos/macos.h"
#include "platform/platform.h"
#include "cog.h"

// The subtype of the event the display link posts.
constexpr short tick_subtype = 0x636f;

// How long the main thread waits for a tick before running a frame anyway, so updates go on where the display link
// stops, as while the display sleeps.
constexpr double tick_timeout = 0.1;

// ⌘Q and the Dock's Quit end cog_run as cog_quit does, rather than ending the process at once.
@interface CogApplicationDelegate : NSObject <NSApplicationDelegate>
@end

@implementation CogApplicationDelegate

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender {
    cog_quit();
    return NSTerminateCancel;
}

@end

static CogApplicationDelegate *app_delegate;

// The display link, and whether a tick's event waits in the queue, an atomic, so ticks the main thread has not yet
// taken post no more.
static CVDisplayLinkRef display_link;
static bool tick_posted;

// The main menu: the application's menu, with Quit on ⌘Q.
static NSMenu *main_menu(void) {
    NSMenu *bar = [NSMenu new];
    NSMenuItem *item = [NSMenuItem new];
    [bar addItem:item];
    NSMenu *menu = [NSMenu new];
    [menu addItemWithTitle:[@"Quit " stringByAppendingString:NSProcessInfo.processInfo.processName]
                    action:@selector(terminate:)
             keyEquivalent:@"q"];
    item.submenu = menu;
    return bar;
}

// An ordinary application, with a Dock icon and a menu bar, which a program started from a terminal becomes, brought
// forward.
static void make_application(void) {
    [NSApplication sharedApplication];
    NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
    NSApp.mainMenu = main_menu();
    app_delegate = [CogApplicationDelegate new];
    NSApp.delegate = app_delegate;
    [NSApp finishLaunching];
    // AppKit holds back a posted event until its queue has been read once.
    [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:NSDate.distantPast inMode:NSDefaultRunLoopMode dequeue:NO];
    // As SDL and the Go engine's AppKit host bring a window forward: activate alone, macOS 14's, never activates a
    // process started with no terminal in front, and an inactive application's window cannot go fullscreen.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
    if ([NSApp respondsToSelector:@selector(activate)]) [NSApp activate];
}

// The display link's callback, on its own thread: wakes the main thread.
static CVReturn tick(CVDisplayLinkRef, const CVTimeStamp *, const CVTimeStamp *, CVOptionFlags, CVOptionFlags *,
                     void *) {
    if (__atomic_exchange_n(&tick_posted, true, __ATOMIC_ACQ_REL)) return kCVReturnSuccess;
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

static void stop_display_link(void) {
    CVDisplayLinkStop(display_link);
    CVDisplayLinkRelease(display_link);
}

#pragma clang diagnostic pop

// Makes the application, opens the window, with gfx's device and surface unless a test put its own surface in place,
// and starts its display link: NULL, or why it could not.
static const char *open_window(const cog_window_changes *changes) {
    if (!NSApp) make_application();
    const char *reason = cog_macos_open_window(changes);
    if (reason) return reason;
    if (cog_hooks.acquire == cog_gfx_acquire_window)
        cog_gfx_open_window(&(cog_gfx_window){.metal_layer = cog_macos_metal_layer(), .pixels = cog_macos_window_pixels});
    return start_display_link();
}

// The next event in the queue, waiting for one until then, or nil.
static NSEvent *next_event(NSDate *until) {
    return [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until inMode:NSDefaultRunLoopMode dequeue:YES];
}

// Hands AppKit an event, unless it is a tick, which it takes from the queue instead. True for a tick.
static bool handle(NSEvent *event) {
    if (event.type == NSEventTypeApplicationDefined && event.subtype == tick_subtype) {
        __atomic_store_n(&tick_posted, false, __ATOMIC_RELEASE);
        return true;
    }
    [NSApp sendEvent:event];
    return false;
}

// Step 1: the window opened if a setter asked for it, the changes asked applied, and the events waiting handed to
// AppKit.
static void begin_frame(void) {
    cog_window_begin_frame(open_window, cog_macos_apply_window_changes);
    if (!cog_window_is_open()) return;
    for (NSEvent *event; (event = next_event(NSDate.distantPast));) handle(event);
}

// Waits for the display link's next tick, handing AppKit the events that come before it.
static void wait_for_tick(void) {
    NSDate *until = [NSDate dateWithTimeIntervalSinceNow:tick_timeout];
    while (true) @autoreleasepool {
        NSEvent *event = next_event(until);
        if (!event || handle(event)) return;
    }
}

void cog_run(void) {
    cog_hooks.begin_frame = begin_frame;
    // The window's surface, unless a test put its own in place.
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_window;
    if (!cog_hooks.present) cog_hooks.present = cog_gfx_present_window;
    cog_loop_start();
    while (true) @autoreleasepool {
        if (!cog_loop_frame()) break;
        if (cog_window_is_open())
            wait_for_tick();
        else
            cog_loop_sleep();
    }
    cog_loop_wait_for_update();
    if (cog_window_is_open()) {
        stop_display_link();
        cog_macos_close_window_now();
    }
}

bool cog_macos_has_application(void) {
    return NSApp != nil;
}

void cog_macos_terminate(void) {
    [NSApp terminate:nil];
}
