// macOS's window: one NSWindow whose content view hosts a CAMetalLayer at the window's backing scale, for gfx's
// surface (architecture.md, Window and Platform code). It opens at 1280×720 pixels, as cog_test_desc does, since the
// docs give no default size; applying the setters' values comes later.

#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>

#include "core/core.h"
#include "platform/macos/macos.h"
#include "platform/platform.h"
#include "cog.h"

constexpr double open_width = 1280, open_height = 720;

// The content view, backed by a CAMetalLayer.
@interface CogView : NSView
@end

@implementation CogView

- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (self) self.wantsLayer = YES;
    return self;
}

- (CALayer *)makeBackingLayer {
    return [CAMetalLayer layer];
}

@end

// Closing the window ends cog_run, as cog_quit does.
@interface CogWindowDelegate : NSObject <NSWindowDelegate>
@end

@implementation CogWindowDelegate

- (BOOL)windowShouldClose:(NSWindow *)sender {
    cog_quit();
    return NO;
}

@end

static NSWindow *window;
static CogWindowDelegate *window_delegate;

const char *cog_macos_open_window(void) {
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable |
                              NSWindowStyleMaskResizable;
    NSRect pixels = NSMakeRect(0, 0, open_width, open_height);
    window = [[NSWindow alloc] initWithContentRect:pixels
                                         styleMask:style
                                           backing:NSBackingStoreBuffered
                                             defer:NO];
    if (!window) return "AppKit made no NSWindow";
    // ARC releases it; closing must not release it again.
    window.releasedWhenClosed = NO;
    window_delegate = [CogWindowDelegate new];
    window.delegate = window_delegate;
    window.title = @"";
    CogView *view = [[CogView alloc] initWithFrame:pixels];
    window.contentView = view;
    if (![view.layer isKindOfClass:[CAMetalLayer class]]) return "the window's view has no CAMetalLayer";
    // The size is in pixels, the content rect in points.
    [window setContentSize:[window convertRectFromBacking:pixels].size];
    view.layer.contentsScale = window.backingScaleFactor;
    [window center];
    [window makeKeyAndOrderFront:nil];
    return nullptr;
}

cog_size cog_macos_window_pixels(void) {
    NSSize pixels = [window convertRectToBacking:window.contentView.bounds].size;
    return (cog_size){(int32_t)pixels.width, (int32_t)pixels.height};
}

uint32_t cog_macos_window_display(void) {
    return [window.screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
}

void cog_macos_close_window_now(void) {
    window.delegate = nil;
    [window close];
    window = nil;
    window_delegate = nil;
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

double cog_macos_refresh_rate(void) {
    return (double)window.screen.maximumFramesPerSecond;
}
