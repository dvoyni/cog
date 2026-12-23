// macOS's window: one NSWindow whose content view hosts a CAMetalLayer at the window's backing scale, for gfx's
// surface, given the changes the setters asked (architecture.md, Window and Platform code). Sizes are in pixels and AppKit's in points, so each is converted at the backing scale.
//
// The window delegate reports the window's state whenever it may have changed, a resize, a change of backing scale,
// minimising and restoring, gaining and losing key status, so that the shared code records the resize and focus
// events; a close request is recorded as the close event, and the window stays open (architecture.md, Window events
// and lifecycle). A move to another screen reports the display anew, as the Go engine's AppKit host read it.
//
// Fullscreen is macOS's own, a Space of its own, entered and left with toggleFullScreen: as the Go engine's AppKit
// host did. AppKit animates the window in and out, ignoring or failing a toggle asked meanwhile, and applies a size
// asked in fullscreen at once, losing it as the window leaves: so a change of fullscreen asked during the animation
// waits for its end, and a size asked in fullscreen for the window to leave it. The window reads as fullscreen once
// the animation in ends, and as not once the animation out ends. AppKit fails to take the window of an application
// that is not active into fullscreen, so fullscreen still asked is applied again once the window becomes key.

#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/CATransaction.h>

#include "core/api.h"
#include "platform/builtin/macos/macos.h"
#include "platform/builtin/platform.h"
#include "cog.h"

#include <math.h>
#include <string.h>

// The content view, backed by a CAMetalLayer.
@implementation CogView

- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (self) self.wantsLayer = YES;
    return self;
}

- (CALayer *)makeBackingLayer {
    return [CAMetalLayer layer];
}

- (void)resetCursorRects {
    [self addCursorRect:self.bounds cursor:cog_macos_cursor_shown()];
}

@end

// The window, which takes the key-downs and key-ups that reach the end of its responder chain, ⌘ chords no menu item
// took, so AppKit does not beep for them: run.m's pump has read them already.
@interface CogWindow : NSWindow
@end

@implementation CogWindow

- (void)keyDown:(NSEvent *)event {
}

- (void)keyUp:(NSEvent *)event {
}

@end

static NSWindow *window;

// What the game asked that AppKit may not show yet, and fullscreen's animation.
static struct {
    bool resizable;  // as asked
    bool asked;      // whether fullscreen was last asked
    bool in_space;   // from the animation into fullscreen starting to the animation out of it ending
    bool animating;  // AppKit's animation into fullscreen or out of it runs, the game's or the user's
    bool waiting;    // a change of fullscreen asked during the animation waits for its end
    bool fullscreen; // as reported: from the animation in ending to the animation out ending
    bool retry;      // AppKit failed to take the window into fullscreen, asked again once the window becomes key
    bool floating;   // a windowed test run's, above other applications' windows, which never goes fullscreen
    cog_size kept;   // a size asked in fullscreen or while animating, which the window takes once out; {0, 0} none
} state;

static NSSize to_points(cog_size size) {
    return [window convertRectFromBacking:NSMakeRect(0, 0, size.w, size.h)].size;
}

static cog_size content_pixels(void) {
    NSSize size = [window convertRectToBacking:[window contentRectForFrameRect:window.frame]].size;
    return (cog_size){(int32_t)lround(size.width), (int32_t)lround(size.height)};
}

static void report(void) {
    cog_size size = content_pixels();
    cog_window_report(&(cog_window_state){
        .size = size,
        .fullscreen = state.fullscreen,
        .focused = window.keyWindow,
        .minimized = window.miniaturized,
        .scale = (float)window.backingScaleFactor,
        .safe_area = {0, 0, (float)size.w, (float)size.h},
    });
}

// Resizable as asked, but always in fullscreen, where AppKit sizes the window to the screen, as SDL keeps it.
static void apply_style(void) {
    NSWindowStyleMask style = window.styleMask;
    window.styleMask = state.resizable || state.in_space ? style | NSWindowStyleMaskResizable
                                                         : style & ~NSWindowStyleMaskResizable;
}

static bool in_fullscreen(void) {
    return window.styleMask & NSWindowStyleMaskFullScreen;
}

// Once out of fullscreen with no animation running: gives the content the size kept for it, or keeps the size it
// has, raised to the minimum either way, its frame's top left corner kept in place.
static void fit_content(void) {
    if (state.animating || in_fullscreen()) return;
    NSSize size = state.kept.w ? to_points(state.kept) : [window contentRectForFrameRect:window.frame].size;
    NSSize min = window.contentMinSize;
    state.kept = (cog_size){};
    size = NSMakeSize(fmax(size.width, min.width), fmax(size.height, min.height));
    NSRect frame = window.frame;
    NSRect next = [window frameRectForContentRect:(NSRect){.size = size}];
    if (next.size.width == frame.size.width && next.size.height == frame.size.height) return;
    next.origin = NSMakePoint(frame.origin.x, NSMaxY(frame) - next.size.height);
    [window setFrame:next display:YES];
}

// Takes the window into fullscreen or out of it as last asked, where it is shown, not already so and not a test run's,
// or, while an animation runs, keeps the change for its end; then fits the content, once out.
static void apply_fullscreen(void) {
    if (state.animating) {
        state.waiting = true;
        return;
    }
    state.waiting = false;
    bool was = in_fullscreen();
    if (was != state.asked && window.visible && !state.floating) {
        [window toggleFullScreen:nil];
        state.animating = in_fullscreen() != was;
    }
    fit_content();
}

// The end of AppKit's animation: applies the change of fullscreen kept for it, or else fits the content.
static void end_animation(void) {
    state.animating = false;
    if (state.waiting)
        apply_fullscreen();
    else
        fit_content();
}

// A close request is the close event, whose default ends cog_run. The window's state, fullscreen's animation and its
// size are followed here.
@interface CogWindowDelegate : NSObject <NSWindowDelegate>
@end

@implementation CogWindowDelegate

- (BOOL)windowShouldClose:(NSWindow *)sender {
    cog_event_record((cog_event){COG_EVENT_CLOSE});
    return NO;
}

- (void)windowDidResize:(NSNotification *)notification {
    report();
}

// The layer follows the new scale; the surface follows the size in pixels reported.
- (void)windowDidChangeBackingProperties:(NSNotification *)notification {
    window.contentView.layer.contentsScale = window.backingScaleFactor;
    report();
}

- (void)windowDidChangeScreen:(NSNotification *)notification {
    cog_macos_follow_display();
}

- (void)windowDidMiniaturize:(NSNotification *)notification {
    report();
}

- (void)windowDidDeminiaturize:(NSNotification *)notification {
    report();
}

// AppKit fails to take an inactive application's window into fullscreen, so fullscreen asked then is applied again
// once the window becomes key.
- (void)windowDidBecomeKey:(NSNotification *)notification {
    report();
    cog_macos_cursor_focus(true);
    if (!state.retry) return;
    state.retry = false;
    apply_fullscreen();
}

- (void)windowDidResignKey:(NSNotification *)notification {
    report();
    cog_macos_cursor_focus(false);
}

- (void)windowWillEnterFullScreen:(NSNotification *)notification {
    state.animating = state.in_space = true;
    apply_style();
}

- (void)windowDidEnterFullScreen:(NSNotification *)notification {
    state.fullscreen = true;
    report();
    end_animation();
}

- (void)windowDidFailToEnterFullScreen:(NSWindow *)sender {
    state.in_space = false;
    state.retry = true;
    apply_style();
    end_animation();
}

- (void)windowWillExitFullScreen:(NSNotification *)notification {
    state.animating = true;
}

- (void)windowDidExitFullScreen:(NSNotification *)notification {
    state.in_space = state.fullscreen = false;
    apply_style();
    report();
    end_animation();
}

- (void)windowDidFailToExitFullScreen:(NSWindow *)sender {
    end_animation();
}

@end

static CogWindowDelegate *window_delegate;

// Applies all but fullscreen, which needs the window shown.
static void apply_changes(const cog_window_changes *changes) {
    if (changes->title) window.title = [NSString stringWithUTF8String:changes->title] ?: @"";
    if (changes->resizable_set) {
        state.resizable = changes->resizable;
        apply_style();
    }
    if (changes->min_size.w) window.contentMinSize = to_points(changes->min_size);
    if (changes->size.w) state.kept = changes->size;
    if (changes->fullscreen_set) state.asked = changes->fullscreen;
}

const char *cog_macos_open_window(const cog_window_changes *changes, bool floating) {
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable |
                              NSWindowStyleMaskResizable;
    NSRect frame = NSMakeRect(0, 0, changes->size.w, changes->size.h);
    window = [[CogWindow alloc] initWithContentRect:frame styleMask:style backing:NSBackingStoreBuffered defer:NO];
    if (!window) return "AppKit made no NSWindow";
    // ARC releases it; closing must not release it again.
    window.releasedWhenClosed = NO;
    window_delegate = [CogWindowDelegate new];
    window.delegate = window_delegate;
    window.title = @"";
    // A game's window that is not resizable still goes fullscreen. A test run's floats above every other application's
    // normal window, on every Space, a full-screen application's too, so that the window server shows it while the
    // user works in another application, which keeps an application started in the background from coming forward.
    if (floating) {
        window.level = NSFloatingWindowLevel;
        window.collectionBehavior =
            NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    } else {
        window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
    }
    CogView *view = [[CogView alloc] initWithFrame:frame];
    window.contentView = view;
    // Moves with no button held come as events, for the mouse's position.
    window.acceptsMouseMovedEvents = YES;
    if (![view.layer isKindOfClass:[CAMetalLayer class]]) return "the window's view has no CAMetalLayer";
    view.layer.contentsScale = window.backingScaleFactor;
    state = (typeof(state)){.floating = floating};
    apply_changes(changes);
    fit_content();
    [window center];
    // A test run's window is shown without taking the keyboard from the application in front.
    if (floating)
        [window orderFrontRegardless];
    else
        [window makeKeyAndOrderFront:nil];
    report();
    cog_macos_apply_cursor(changes);
    cog_macos_apply_text_input(changes);
    apply_fullscreen();
    return nullptr;
}

void cog_macos_apply_window_changes(const cog_window_changes *changes) {
    apply_changes(changes);
    cog_macos_apply_cursor(changes);
    cog_macos_apply_text_input(changes);
    apply_fullscreen();
}

// The screen the window is on, or the main screen, the menu bar's, without a window or off every screen.
static NSScreen *current_screen(void) {
    return window.screen ?: NSScreen.screens.firstObject;
}

static uint32_t display_of(NSScreen *screen) {
    return [screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
}

bool cog_macos_window_shown(void) {
    return window.occlusionState & NSWindowOcclusionStateVisible;
}

uint32_t cog_macos_window_display(void) {
    return display_of(current_screen());
}

void cog_macos_report_display(void) {
    NSScreen *screen = current_screen();
    NSSize size = screen.frame.size;
    double scale = screen.backingScaleFactor;
    cog_display_report(&(cog_display_state){
        .size = {(int32_t)lround(size.width * scale), (int32_t)lround(size.height * scale)},
        .refresh_rate = (float)screen.maximumFramesPerSecond,
    });
}

void cog_macos_hide_window(void) {
    cog_macos_cursor_focus(false);
    // A window closed during fullscreen's animation stays on the screen, so it ends first, and starts no other.
    state.waiting = false;
    while (state.animating) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
    window.delegate = nil;
    // Else it fades out, and AppKit keeps it on the screen, all but transparent, until a run loop runs.
    window.animationBehavior = NSWindowAnimationBehaviorNone;
    [window close];
    // Fullscreen's Space, with AppKit's black window behind the closed one, stays until a run loop runs too, but goes
    // at once with the application's place in the Dock.
    if (state.in_space) NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
    // No run loop runs from here on to commit what AppKit still holds back.
    [CATransaction flush];
}

void cog_macos_free_window(void) {
    window = nil;
    window_delegate = nil;
}

NSWindow *cog_macos_window(void) {
    return window;
}

void *cog_macos_metal_layer(void) {
    return (__bridge void *)window.contentView.layer;
}

uint32_t cog_macos_window_count(void) {
    uint32_t count = 0;
    for (NSWindow *each in NSApp.windows)
        if (each.visible && [each.contentView isKindOfClass:[CogView class]]) count++;
    return count;
}

void cog_macos_close_window(void) {
    [window performClose:nil];
}

void cog_macos_resize_window(cog_size size) {
    NSRect frame = window.frame;
    NSRect next = [window frameRectForContentRect:(NSRect){.size = to_points(size)}];
    next.origin = NSMakePoint(frame.origin.x, NSMaxY(frame) - next.size.height);
    [window setFrame:next display:YES];
}

void cog_macos_minimize_window(bool minimized) {
    if (minimized)
        [window miniaturize:nil];
    else
        [window deminiaturize:nil];
}

void cog_macos_show_window(bool shown) {
    if (shown)
        [window orderFrontRegardless];
    else
        [window orderOut:nil];
}

uint32_t cog_macos_screen_count(void) {
    return (uint32_t)NSScreen.screens.count;
}

void cog_macos_read_screen(uint32_t index, cog_macos_screen_info *info) {
    NSScreen *screen = NSScreen.screens[index];
    *info = (cog_macos_screen_info){
        .display = display_of(screen),
        .width = screen.frame.size.width,
        .height = screen.frame.size.height,
        .scale = screen.backingScaleFactor,
        .refresh_rate = (double)screen.maximumFramesPerSecond,
    };
}

void cog_macos_move_window_to_screen(uint32_t index) {
    NSRect visible = NSScreen.screens[index].visibleFrame;
    NSSize size = window.frame.size;
    [window setFrameOrigin:NSMakePoint(NSMidX(visible) - size.width / 2, NSMidY(visible) - size.height / 2)];
}

void cog_macos_read_window(cog_macos_window_info *info) {
    *info = (cog_macos_window_info){};
    strlcpy(info->title, window.title.UTF8String ?: "", sizeof info->title);
    NSSize content = [window contentRectForFrameRect:window.frame].size, min = window.contentMinSize;
    info->scale = window.backingScaleFactor;
    info->width = content.width;
    info->height = content.height;
    info->min_width = min.width;
    info->min_height = min.height;
    info->resizable = window.styleMask & NSWindowStyleMaskResizable;
    info->fullscreen = in_fullscreen();
    info->above_normal = window.level > NSNormalWindowLevel;
    NSWindowCollectionBehavior every_space =
        NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    info->on_every_space = (window.collectionBehavior & every_space) == every_space;
    NSUInteger screen = window.screen ? [NSScreen.screens indexOfObject:window.screen] : NSNotFound;
    info->screen = screen == NSNotFound ? UINT32_MAX : (uint32_t)screen;
}
