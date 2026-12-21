// macOS's cursor over the window: its shape, hiding and the lock, as the setters asked them (api.md, Window: Cursor;
// architecture.md, Window: Cursor).
//
// The content view's cursor rect shows the cursor, as the Go engine's AppKit host did: the shape's NSCursor, or an
// invisible one while hidden or locked, so hiding covers the window only and the shape is kept for when it shows
// again. A change while the pointer is over the key window shows at once rather than at its next move.
//
// The shapes are NSCursor's own where it has them. The four resizes are macOS 15's frame-resize cursors where they
// exist; on macOS 13 and 14 they, and move and wait on every version, come from HIServices' cursor files, their first
// frame where animated, as SDL's Cocoa backend loads them, else the arrow.
//
// A lock is held while it is asked and the window has focus as last reported, its key status or a test's injection, as
// SDL's relative mode holds it: the cursor warped to the content's centre, detached from the mouse with
// CGAssociateMouseAndMouseCursorPosition(false), and hidden. Losing focus lets it go and forgets the ask, as the shared
// code's focus loss does, so the game locks again when it wants.

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>

#include "core/api.h"
#include "platform/builtin/macos/macos.h"
#include "platform/builtin/platform.h"
#include "cog.h"

// Where HIServices keeps the cursors NSCursor lacks.
static NSString *const hiservices_cursors = @"/System/Library/Frameworks/ApplicationServices.framework/Versions/A/"
                                            @"Frameworks/HIServices.framework/Versions/A/Resources/cursors/";

static struct {
    NSCursor *shapes[COG_CURSOR_MOVE + 1]; // each made at its first use
    NSCursor *invisible;
    cog_cursor shape;
    bool hidden;     // as asked
    bool lock_asked; // asked, and not let go by a focus loss since
    bool locked;     // held
} cursor;

// HIServices' cursor of name, its first frame where it is animated, or the arrow where its files are missing.
static NSCursor *file_cursor(NSString *name) {
    NSString *folder = [hiservices_cursors stringByAppendingString:name];
    NSDictionary *info = [NSDictionary dictionaryWithContentsOfFile:[folder stringByAppendingString:@"/info.plist"]];
    NSImage *image = [[NSImage alloc] initWithContentsOfFile:[folder stringByAppendingString:@"/cursor.pdf"]];
    if (!info || !image.valid) return NSCursor.arrowCursor;
    NSInteger frames = [info[@"frames"] integerValue];
    if (frames > 1) {
        NSImage *animated = image;
        NSRect frame = {.size = NSMakeSize(animated.size.width, floor(animated.size.height / (double)frames))};
        image = [NSImage imageWithSize:frame.size
                               flipped:NO
                        drawingHandler:^BOOL(NSRect) {
                          [animated drawInRect:frame fromRect:frame operation:NSCompositingOperationCopy fraction:1];
                          return YES;
                        }];
    }
    return [[NSCursor alloc] initWithImage:image
                                   hotSpot:NSMakePoint([info[@"hotx"] doubleValue], [info[@"hoty"] doubleValue])];
}

// The shape's cursor, made at its first use.
static NSCursor *shape_cursor(cog_cursor shape) {
    if (cursor.shapes[shape]) return cursor.shapes[shape];
    bool frame_resize = [NSCursor respondsToSelector:@selector(frameResizeCursorFromPosition:inDirections:)];
    NSCursor *made;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunguarded-availability-new"
    switch (shape) {
    case COG_CURSOR_ARROW: made = NSCursor.arrowCursor; break;
    case COG_CURSOR_TEXT: made = NSCursor.IBeamCursor; break;
    case COG_CURSOR_HAND: made = NSCursor.pointingHandCursor; break;
    case COG_CURSOR_CROSSHAIR: made = NSCursor.crosshairCursor; break;
    case COG_CURSOR_RESIZE_H:
        made = frame_resize ? [NSCursor frameResizeCursorFromPosition:NSCursorFrameResizePositionLeft
                                                         inDirections:NSCursorFrameResizeDirectionsAll]
                            : file_cursor(@"resizeeastwest");
        break;
    case COG_CURSOR_RESIZE_V:
        made = frame_resize ? [NSCursor frameResizeCursorFromPosition:NSCursorFrameResizePositionTop
                                                         inDirections:NSCursorFrameResizeDirectionsAll]
                            : file_cursor(@"resizenorthsouth");
        break;
    case COG_CURSOR_NOT_ALLOWED: made = NSCursor.operationNotAllowedCursor; break;
    case COG_CURSOR_WAIT: made = file_cursor(@"busybutclickable"); break;
    case COG_CURSOR_RESIZE_NORTHWEST_SOUTHEAST:
        made = frame_resize ? [NSCursor frameResizeCursorFromPosition:NSCursorFrameResizePositionTopLeft
                                                         inDirections:NSCursorFrameResizeDirectionsAll]
                            : file_cursor(@"resizenorthwestsoutheast");
        break;
    case COG_CURSOR_RESIZE_NORTHEAST_SOUTHWEST:
        made = frame_resize ? [NSCursor frameResizeCursorFromPosition:NSCursorFrameResizePositionTopRight
                                                         inDirections:NSCursorFrameResizeDirectionsAll]
                            : file_cursor(@"resizenortheastsouthwest");
        break;
    case COG_CURSOR_MOVE: made = file_cursor(@"move"); break;
    }
#pragma clang diagnostic pop
    return cursor.shapes[shape] = made;
}

NSCursor *cog_macos_cursor_shown(void) {
    if (!cursor.hidden && !cursor.locked) return shape_cursor(cursor.shape);
    if (!cursor.invisible) {
        NSImage *blank = [NSImage imageWithSize:NSMakeSize(16, 16) flipped:NO drawingHandler:^BOOL(NSRect) {
          return YES;
        }];
        cursor.invisible = [[NSCursor alloc] initWithImage:blank hotSpot:NSZeroPoint];
    }
    return cursor.invisible;
}

// Has AppKit ask the view for its cursor rect again, and shows the cursor at once where the pointer is over the key
// window.
static void show(NSWindow *window) {
    NSView *view = window.contentView;
    [window invalidateCursorRectsForView:view];
    NSPoint at = [view convertPoint:window.mouseLocationOutsideOfEventStream fromView:nil];
    if (window.keyWindow && [view mouse:at inRect:view.bounds]) [cog_macos_cursor_shown() set];
}

// The content's centre, in AppKit's screen coordinates: points up from the main screen's bottom left corner.
static NSPoint content_centre(NSWindow *window) {
    NSRect content = [window convertRectToScreen:window.contentView.frame];
    return NSMakePoint(NSMidX(content), NSMidY(content));
}

// Holds the lock where it is asked and the window has focus, or lets it go, reporting the change; then shows the cursor
// if it, or what it shows, changed.
static void hold(NSWindow *window, NSCursor *was_shown) {
    bool held = cursor.lock_asked && cog_window_reported()->focused;
    if (held != cursor.locked) {
        cursor.locked = held;
        if (held) {
            // Core Graphics' points run down from the main screen's top left corner.
            NSPoint centre = content_centre(window);
            CGWarpMouseCursorPosition(CGPointMake(centre.x, NSScreen.screens.firstObject.frame.size.height - centre.y));
        }
        CGAssociateMouseAndMouseCursorPosition(!held);
        cog_window_report_cursor_locked(held);
    }
    if (cog_macos_cursor_shown() != was_shown) show(window);
}

void cog_macos_apply_cursor(const cog_window_changes *changes) {
    NSCursor *was_shown = cog_macos_cursor_shown();
    if (changes->cursor_set) cursor.shape = changes->cursor;
    if (changes->cursor_visible_set) cursor.hidden = !changes->cursor_visible;
    if (changes->cursor_locked_set) cursor.lock_asked = changes->cursor_locked;
    hold(cog_macos_window(), was_shown);
}

// A focus loss forgets the lock at once, as well as through the shared code's change at the next frame, so that focus
// regained before then holds no lock.
void cog_macos_cursor_focus(bool focused) {
    if (!focused) cursor.lock_asked = false;
    hold(cog_macos_window(), cog_macos_cursor_shown());
}

bool cog_macos_cursor_locked(void) {
    return cursor.locked;
}

void cog_macos_read_cursor(cog_macos_cursor_info *info) {
    *info = (cog_macos_cursor_info){
        .shape = cursor.shape,
        .visible = !cursor.hidden && !cursor.locked,
        .arrow = shape_cursor(cursor.shape) == NSCursor.arrowCursor,
        .locked = cursor.locked,
    };
    NSWindow *window = cog_macos_window();
    if (!window) return;
    NSPoint centre = content_centre(window), mouse = NSEvent.mouseLocation;
    info->x = mouse.x - centre.x;
    info->y = mouse.y - centre.y;
}
