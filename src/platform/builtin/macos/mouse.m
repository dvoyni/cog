// macOS's mouse, read from AppKit's events in run.m's pump before AppKit handles them, into the input snapshot
// (api.md, Input; architecture.md, Input: Mouse), as SDL's Cocoa mouse and the Go engine's AppKit host read it:
//
// - A move inside the content, and any drag, which stays with the window the button went down in, gives the position
//   in window pixels from the top left: AppKit's points in the content view, flipped and times the backing scale. Its
//   deltaX and deltaY add up into the delta, which goes on while the lock holds the cursor still, the position kept.
// - A button going down inside the content, never on the title bar, and going up wherever it is: buttonNumber 0 to 4,
//   the left, right, middle, back and forward buttons, as cog_mouse_button numbers them. The others record nothing.
// - A scroll inside the content, in notches, +Y away from the user and +X to the right whatever natural scrolling
//   says: scrollingDeltaY and scrollingDeltaX, a line a notch, or a precise device's points, as a trackpad's, ten a
//   notch, as SDL counts them; isDirectionInvertedFromDevice turns them back to the device's own direction. A turn
//   with precise deltas is listed precise.
//
// For tests, the mouse's events are made as AppKit makes them and posted to the application's own queue, as the Go
// engine's AppKit host made them.

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>

#include "platform/builtin/macos/macos.h"
#include "platform/builtin/platform.h"
#include "cog.h"

#include <math.h>

// A precise scroll's points a notch.
constexpr double points_per_notch = 10;

// Where event is in window's content view, in points up from its bottom left.
static NSPoint content_point(NSWindow *window, NSEvent *event) {
    NSPoint at = event.locationInWindow;
    if (event.windowNumber != window.windowNumber)
        at = [window convertPointFromScreen:event.window ? [event.window convertPointToScreen:at] : at];
    return [window.contentView convertPoint:at fromView:nil];
}

static bool inside(NSWindow *window, NSPoint at) {
    return [window.contentView mouse:at inRect:window.contentView.bounds];
}

static void move(NSWindow *window, NSEvent *event) {
    cog_vec2 delta = {(float)event.deltaX, (float)event.deltaY};
    if (cog_macos_cursor_locked()) {
        cog_input_mouse_delta(delta);
        return;
    }
    NSPoint at = content_point(window, event);
    if (event.type == NSEventTypeMouseMoved && !inside(window, at)) return;
    double scale = window.backingScaleFactor, height = window.contentView.bounds.size.height;
    cog_input_mouse_motion((cog_vec2){(float)(at.x * scale), (float)((height - at.y) * scale)}, delta);
}

static void press(NSWindow *window, NSEvent *event, bool down) {
    NSInteger number = event.buttonNumber;
    if (number < 0 || number >= COG_MOUSE_BUTTON_COUNT) return;
    if (down && !inside(window, content_point(window, event))) return;
    cog_input_mouse_button((cog_mouse_button)number, down);
}

static void scroll(NSWindow *window, NSEvent *event) {
    if (!inside(window, content_point(window, event))) return;
    double x = event.scrollingDeltaX, y = event.scrollingDeltaY;
    if (event.hasPreciseScrollingDeltas) {
        x /= points_per_notch;
        y /= points_per_notch;
    }
    if (event.isDirectionInvertedFromDevice) {
        x = -x;
        y = -y;
    }
    cog_input_mouse_wheel((cog_vec2){(float)-x, (float)y}, event.hasPreciseScrollingDeltas);
}

void cog_macos_read_mouse(NSEvent *event) {
    NSWindow *window = cog_macos_window();
    if (!window) return;
    switch (event.type) {
    case NSEventTypeMouseMoved:
    case NSEventTypeLeftMouseDragged:
    case NSEventTypeRightMouseDragged:
    case NSEventTypeOtherMouseDragged: move(window, event); break;
    case NSEventTypeLeftMouseDown:
    case NSEventTypeRightMouseDown:
    case NSEventTypeOtherMouseDown: press(window, event, true); break;
    case NSEventTypeLeftMouseUp:
    case NSEventTypeRightMouseUp:
    case NSEventTypeOtherMouseUp: press(window, event, false); break;
    case NSEventTypeScrollWheel: scroll(window, event); break;
    default: break;
    }
}

// The CGEvent field isDirectionInvertedFromDevice reads, which CGEventTypes.h leaves unnamed.
constexpr CGEventField direction_inverted_field = (CGEventField)137;

// Posts the event of type made in the window at x, y, its CGEvent's fields set by fill, made an NSEvent again with
// eventWithCGEvent:. Such an event is placed by where the window server last told AppKit the window is, which it
// tells through the run loop some time after the window opens or moves, so the event is made again, the run loop run
// meanwhile, until it lands where asked.
static void post(NSEventType type, double x, double y, void (^fill)(CGEventRef)) {
    NSPoint asked = NSMakePoint(x, y);
    while (true) @autoreleasepool {
            NSEvent *made = [NSEvent mouseEventWithType:type
                                               location:asked
                                          modifierFlags:0
                                              timestamp:0
                                           windowNumber:cog_macos_window().windowNumber
                                                context:nil
                                            eventNumber:0
                                             clickCount:1
                                               pressure:0];
            CGEventRef cg = made.CGEvent;
            fill(cg);
            made = [NSEvent eventWithCGEvent:cg];
            NSPoint landed = made.locationInWindow;
            if (fabs(landed.x - x) < 1e-6 && fabs(landed.y - y) < 1e-6) {
                [NSApp postEvent:made atStart:NO];
                return;
            }
            // Peeking runs the run loop and leaves every event queued.
            [NSApp nextEventMatchingMask:NSEventMaskAny
                               untilDate:[NSDate dateWithTimeIntervalSinceNow:0.001]
                                  inMode:NSDefaultRunLoopMode
                                 dequeue:NO];
        }
}

void cog_macos_post_mouse_button(int32_t number, bool down, double x, double y) {
    NSEventType type = number == 0   ? (down ? NSEventTypeLeftMouseDown : NSEventTypeLeftMouseUp)
                       : number == 1 ? (down ? NSEventTypeRightMouseDown : NSEventTypeRightMouseUp)
                                     : (down ? NSEventTypeOtherMouseDown : NSEventTypeOtherMouseUp);
    post(type, x, y, ^(CGEventRef cg) {
      CGEventSetIntegerValueField(cg, kCGMouseEventButtonNumber, number);
    });
}

void cog_macos_post_mouse_move(double x, double y, int32_t dx, int32_t dy, int32_t dragging) {
    NSEventType type = dragging < 0    ? NSEventTypeMouseMoved
                       : dragging == 0 ? NSEventTypeLeftMouseDragged
                       : dragging == 1 ? NSEventTypeRightMouseDragged
                                       : NSEventTypeOtherMouseDragged;
    post(type, x, y, ^(CGEventRef cg) {
      if (dragging >= 0) CGEventSetIntegerValueField(cg, kCGMouseEventButtonNumber, dragging);
      CGEventSetIntegerValueField(cg, kCGMouseEventDeltaX, dx);
      CGEventSetIntegerValueField(cg, kCGMouseEventDeltaY, dy);
    });
}

void cog_macos_post_scroll(double x, double y, int32_t dx, int32_t dy, bool precise, bool inverted) {
    post(NSEventTypeMouseMoved, x, y, ^(CGEventRef cg) {
      CGEventSetType(cg, kCGEventScrollWheel);
      CGEventSetIntegerValueField(cg, kCGScrollWheelEventIsContinuous, precise);
      CGEventSetIntegerValueField(cg, precise ? kCGScrollWheelEventPointDeltaAxis1 : kCGScrollWheelEventDeltaAxis1, dy);
      CGEventSetIntegerValueField(cg, precise ? kCGScrollWheelEventPointDeltaAxis2 : kCGScrollWheelEventDeltaAxis2, dx);
      CGEventSetIntegerValueField(cg, direction_inverted_field, inverted);
    });
}
