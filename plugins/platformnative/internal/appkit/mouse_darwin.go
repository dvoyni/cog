//go:build amd64 || arm64

package appkit

import "unsafe"

// EventType is an event's NSEventType.
type EventType uintptr

// The NSEventTypes of the mouse.
const (
	EventLeftMouseDown     EventType = 1
	EventLeftMouseUp       EventType = 2
	EventRightMouseDown    EventType = 3
	EventRightMouseUp      EventType = 4
	EventMouseMoved        EventType = 5
	EventLeftMouseDragged  EventType = 6
	EventRightMouseDragged EventType = 7
	EventMouseEntered      EventType = 8
	EventMouseExited       EventType = 9
	EventScrollWheel       EventType = 22
	EventOtherMouseDown    EventType = 25
	EventOtherMouseUp      EventType = 26
	EventOtherMouseDragged EventType = 27
)

// IsMouse answers whether t is one of the mouse's types.
func (t EventType) IsMouse() bool {
	return t >= EventLeftMouseDown && t <= EventMouseExited || t == EventScrollWheel || t >= EventOtherMouseDown && t <= EventOtherMouseDragged
}

// ModifierFlags is an event's NSEventModifierFlags.
type ModifierFlags uintptr

// The NSEventModifierFlags of the modifiers.
const (
	FlagCapsLock ModifierFlags = 1 << 16
	FlagShift    ModifierFlags = 1 << 17
	FlagControl  ModifierFlags = 1 << 18
	FlagOption   ModifierFlags = 1 << 19
	FlagCommand  ModifierFlags = 1 << 20
)

// PointsPerLine is how many points a line of a precise scroll is, as Core
// Graphics converts them and SDL counts them.
const PointsPerLine = 10

// trackingOptions are the tracking area's options: entered and exited
// events, while the application is active or not, over the view's visible
// rect, which the area follows as the view resizes.
const (
	trackingMouseEnteredAndExited = 0x01
	trackingActiveAlways          = 0x80
	trackingInVisibleRect         = 0x200
	trackingOptions               = trackingMouseEnteredAndExited | trackingActiveAlways | trackingInVisibleRect
)

// The storage of the tracking area's arguments, and of an NSPoint result.
var (
	trackingOptionsArgument uintptr
	ownerArgument           uintptr
	userInfoArgument        uintptr

	pointResult cgPoint
)

// setTrackingArguments sets the arguments of initWithRect:options:owner:
// userInfo: every tracking area shares, its empty rect, which the visible
// rect replaces, its options and no user info, which its invocation keeps.
func setTrackingArguments() {
	rectArgument, trackingOptionsArgument = cgRect{}, trackingOptions
	invokeInitWithRectOptionsOwnerUserInfo.set(2, unsafe.Pointer(&rectArgument))
	invokeInitWithRectOptionsOwnerUserInfo.set(3, unsafe.Pointer(&trackingOptionsArgument))
	invokeInitWithRectOptionsOwnerUserInfo.set(5, unsafe.Pointer(&userInfoArgument))
}

// trackMouse adds to view a tracking area of its visible rect, which has
// AppKit queue an entered event as the pointer comes over it and an exited
// event as it leaves, with view as the area's owner.
func trackMouse(view uintptr) {
	ownerArgument = view
	invokeInitWithRectOptionsOwnerUserInfo.set(4, unsafe.Pointer(&ownerArgument))
	invokeInitWithRectOptionsOwnerUserInfo.invoke(send(classNSTrackingArea, selAlloc))
	invokeInitWithRectOptionsOwnerUserInfo.result(unsafe.Pointer(&objectResult))
	area := objectResult
	send1(view, selAddTrackingArea, area)
	Release(area)
}

// pointOf answers what target answers to the invocation's message, of no
// argument and an NSPoint result.
func (i invocation) pointOf(target uintptr) cgPoint {
	i.invoke(target)
	i.result(unsafe.Pointer(&pointResult))
	return pointResult
}

// Is answers whether w is the NSWindow window, as WindowOf and EventCrossing
// answer it.
func (w Window) Is(window uintptr) bool { return w.window == window }

// TypeOf answers event's type.
func TypeOf(event uintptr) EventType { return EventType(send(event, selType)) }

// WindowOf answers the NSWindow event is of, or 0 where none.
func WindowOf(event uintptr) uintptr { return send(event, selWindow) }

// LocationInWindow answers where event is in its window, in points from
// the window's bottom left.
func LocationInWindow(event uintptr) (x, y float64) {
	location := invokeLocationInWindow.pointOf(event)
	return location.x, location.y
}

// MouseDelta answers event's deltaX and deltaY: the mouse's motion of a
// move, in points, Y down, or a scroll's in lines, Y up, natural scrolling
// applied.
func MouseDelta(event uintptr) (dx, dy float64) {
	return invokeDeltaX.floatOf(event), invokeDeltaY.floatOf(event)
}

// ScrollingDelta answers a scroll's scrollingDeltaX and scrollingDeltaY, Y
// up, natural scrolling applied: in points where HasPreciseScrollingDeltas,
// and lines otherwise.
func ScrollingDelta(event uintptr) (dx, dy float64) {
	return invokeScrollingDeltaX.floatOf(event), invokeScrollingDeltaY.floatOf(event)
}

// HasPreciseScrollingDeltas answers whether a scroll's ScrollingDelta is in
// points, as a trackpad's is, rather than lines.
func HasPreciseScrollingDeltas(event uintptr) bool {
	return boolResult(send(event, selHasPreciseScrollingDeltas))
}

// ButtonNumber answers the button of a mouse button's event: 0 for the left,
// 1 for the right, 2 for the middle, then the others.
func ButtonNumber(event uintptr) int { return int(send(event, selButtonNumber)) }

// ModifierFlagsOf answers the modifiers in force at event.
func ModifierFlagsOf(event uintptr) ModifierFlags {
	return ModifierFlags(send(event, selModifierFlags))
}
