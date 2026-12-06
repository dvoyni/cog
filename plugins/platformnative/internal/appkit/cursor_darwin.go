//go:build amd64 || arm64

package appkit

import (
	"fmt"
	"unsafe"

	"github.com/ebitengine/purego"
)

// coreGraphicsPath is Core Graphics, which moves the cursor and detaches it
// from the mouse.
const coreGraphicsPath = "/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics"

// hiServicesCursors is the folder of the cursor files HIServices holds, a
// folder per cursor of a cursor.pdf and an info.plist with its hot spot,
// which SDL loads the cursors NSCursor lacks from.
const hiServicesCursors = "/System/Library/Frameworks/ApplicationServices.framework/Versions/A/Frameworks/HIServices.framework/Versions/A/Resources/cursors/"

// The selectors of the cursor, looked up by loadCursors.
var (
	selSet, selCurrentCursor, selCursorHide, selCursorUnhide                          uintptr
	selArrowCursor, selIBeamCursor, selCrosshairCursor, selPointingHandCursor         uintptr
	selOperationNotAllowedCursor, selClosedHandCursor                                 uintptr
	selResizeUpDownCursor, selResizeLeftRightCursor, selFrameResizeCursor             uintptr
	selRespondsToSelector, selInstancesRespondToSelector                              uintptr
	selInitWithImageHotSpot, selInitWithContentsOfFile, selIsValid, selInitWithSize   uintptr
	selSize, selLockFocus, selUnlockFocus, selDrawInRect                              uintptr
	selDictionaryWithContentsOfFile, selValueForKey, selIntegerValue, selDoubleValue  uintptr
	selInvalidateCursorRectsForView, selAddCursorRect, selBounds, selResetCursorRects uintptr
	selSetMouseConfinementRect, selIsKeyWindow, selConvertRectToScreen                uintptr
	selScreens, selFirstObject, selWindowNumber, selType, selWindow                   uintptr
	selMethodSignatureForSelector, selPostEventAtStart, selEnterExitEvent             uintptr
)

// cursorSelectors pairs each selector variable of the cursor with its name.
var cursorSelectors = []struct {
	selector *uintptr
	name     string
}{
	{&selSet, "set"}, {&selCurrentCursor, "currentCursor"}, {&selCursorHide, "hide"}, {&selCursorUnhide, "unhide"},
	{&selArrowCursor, "arrowCursor"}, {&selIBeamCursor, "IBeamCursor"}, {&selCrosshairCursor, "crosshairCursor"},
	{&selPointingHandCursor, "pointingHandCursor"}, {&selOperationNotAllowedCursor, "operationNotAllowedCursor"},
	{&selClosedHandCursor, "closedHandCursor"}, {&selResizeUpDownCursor, "resizeUpDownCursor"},
	{&selResizeLeftRightCursor, "resizeLeftRightCursor"},
	{&selFrameResizeCursor, "frameResizeCursorFromPosition:inDirections:"},
	{&selRespondsToSelector, "respondsToSelector:"}, {&selInstancesRespondToSelector, "instancesRespondToSelector:"},
	{&selInitWithImageHotSpot, "initWithImage:hotSpot:"}, {&selInitWithContentsOfFile, "initWithContentsOfFile:"},
	{&selIsValid, "isValid"}, {&selInitWithSize, "initWithSize:"}, {&selSize, "size"},
	{&selLockFocus, "lockFocus"}, {&selUnlockFocus, "unlockFocus"},
	{&selDrawInRect, "drawInRect:fromRect:operation:fraction:"},
	{&selDictionaryWithContentsOfFile, "dictionaryWithContentsOfFile:"}, {&selValueForKey, "valueForKey:"},
	{&selIntegerValue, "integerValue"}, {&selDoubleValue, "doubleValue"},
	{&selInvalidateCursorRectsForView, "invalidateCursorRectsForView:"}, {&selAddCursorRect, "addCursorRect:cursor:"},
	{&selBounds, "bounds"}, {&selResetCursorRects, "resetCursorRects"},
	{&selSetMouseConfinementRect, "setMouseConfinementRect:"}, {&selIsKeyWindow, "isKeyWindow"},
	{&selConvertRectToScreen, "convertRectToScreen:"}, {&selScreens, "screens"}, {&selFirstObject, "firstObject"},
	{&selWindowNumber, "windowNumber"}, {&selType, "type"}, {&selWindow, "window"},
	{&selMethodSignatureForSelector, "methodSignatureForSelector:"}, {&selPostEventAtStart, "postEvent:atStart:"},
	{&selEnterExitEvent, "enterExitEventWithType:location:modifierFlags:timestamp:windowNumber:context:eventNumber:trackingNumber:userData:"},
}

// The classes of the cursor, looked up by loadCursors.
var classNSCursor, classNSImage, classNSDictionary, classNSNumber, classNSScreen, classNSEvent uintptr

// cursorClasses pairs each class variable of the cursor with its name.
var cursorClasses = []struct {
	class *uintptr
	name  string
}{
	{&classNSCursor, "NSCursor"}, {&classNSImage, "NSImage"}, {&classNSDictionary, "NSDictionary"},
	{&classNSNumber, "NSNumber"}, {&classNSScreen, "NSScreen"}, {&classNSEvent, "NSEvent"},
}

// The invocations of the cursor's messages with a float argument or result,
// made by makeCursors: invokeSetMouseConfinementRect is 0 where NSWindow
// lacks the private mouseConfinementRect.
var (
	invokeInitWithImageHotSpot    invocation
	invokeInitWithSize            invocation
	invokeSize                    invocation
	invokeDrawInRect              invocation
	invokeDoubleValue             invocation
	invokeBounds                  invocation
	invokeAddCursorRect           invocation
	invokeConvertRectToScreen     invocation
	invokeSetMouseConfinementRect invocation
	invokeEnterExitEvent          invocation
)

// The storage the cursor's invocations copy their arguments from, apart
// from the window's, since resetCursorRects may run inside a window's
// message: package variables, used one call at a time on the main thread.
var (
	cursorRectArgument, sourceRectArgument  cgRect
	pointArgument                           cgPoint
	sizeArgument                            cgSize
	cursorArgument, operationArgument       uintptr
	fractionArgument                        float64
	eventTypeArgument, windowNumberArgument uintptr
	zeroWordArgument                        uintptr
	zeroFloatArgument                       float64
	zeroPointArgument                       cgPoint
)

// Core Graphics' functions the cursor calls, found by loadCursors:
// CGWarpMouseCursorPosition takes a CGPoint, which SyscallN cannot pass, so
// it is a typed function, allocating once a call.
var (
	cgWarpMouseCursorPosition              func(point cgPoint) int32
	cgAssociateMouseAndMouseCursorPosition uintptr
)

// contentViewClass is the class of the windows' content views, registered
// by loadCursors once per process, and contentViewCursor its ivar holding
// the cursor a view's cursor rect shows.
var contentViewClass, contentViewCursor uintptr

// contentViewClassName names the content views' class, which the runtime
// holds once per process.
const contentViewClassName = "CogPlatformNativeView"

// loadCursors is Load's work for the cursor: Core Graphics' functions, the
// selectors and classes, and the content views' class with its Go
// resetCursorRects, answering why it could not. It sends no class a message,
// which may run the class's initialization off the main thread: makeCursors
// makes the invocations, on the main thread.
func loadCursors() error {
	coreGraphics, err := library(coreGraphicsPath)
	if err != nil {
		return err
	}
	warp, err := symbol(coreGraphics, "CGWarpMouseCursorPosition")
	if err != nil {
		return err
	}
	purego.RegisterFunc(&cgWarpMouseCursorPosition, warp)
	if cgAssociateMouseAndMouseCursorPosition, err = symbol(coreGraphics, "CGAssociateMouseAndMouseCursorPosition"); err != nil {
		return err
	}
	startText()
	for _, selector := range cursorSelectors {
		words[0] = cString(selector.name)
		*selector.selector = call(selRegisterName, 1)
	}
	for _, class := range cursorClasses {
		words[0] = cString(class.name)
		if *class.class = call(getClass, 1); *class.class == 0 {
			return fmt.Errorf("appkit: no class %s", class.name)
		}
	}
	return registerContentView()
}

// newClassInvocation answers a retained invocation of selector, the class
// method of class, or 0 where class has no such method.
func newClassInvocation(class, selector uintptr) invocation {
	signature := send1(class, selMethodSignatureForSelector, selector)
	if signature == 0 {
		return 0
	}
	made := send1(classNSInvocation, selInvocationWithMethodSignature, signature)
	send(made, selRetain)
	send1(made, selSetSelector, selector)
	return invocation(made)
}

// registerContentView registers the content views' class, of NSView with a
// cursor ivar, and its Go resetCursorRects.
func registerContentView() error {
	startText()
	words[0], words[1], words[2] = classNSView, cString(contentViewClassName), 0
	class := call(allocateClassPair, 3)
	if class == 0 {
		return fmt.Errorf("appkit: registering %s", contentViewClassName)
	}
	const wordAlignment = 3 // log2 of a word's size
	words[0], words[1], words[2], words[3], words[4] = class, cString("cursor"), 8, wordAlignment, cString("@")
	if !boolResult(call(addIvar, 5)) {
		return fmt.Errorf("appkit: adding %s's cursor", contentViewClassName)
	}
	words[0], words[1], words[2], words[3] = class, selResetCursorRects, purego.NewCallback(resetCursorRects), cString("v@:")
	if !boolResult(call(addMethod, 4)) {
		return fmt.Errorf("appkit: adding %s's resetCursorRects", contentViewClassName)
	}
	words[0] = class
	call(registerClassPair, 1)
	words[0], words[1] = class, cString("cursor")
	contentViewClass, contentViewCursor = class, call(getInstanceVariable, 2)
	return nil
}

// resetCursorRects is the content views' resetCursorRects, AppKit's ask for
// a view's cursor rects as the pointer may enter it anew: one rect over the
// whole view, of the cursor its ivar holds, which AppKit shows as the
// pointer enters it.
func resetCursorRects(view, _ uintptr) {
	words[0], words[1] = view, contentViewCursor
	cursorArgument = call(objectGetIvar, 2)
	cursorRectArgument = invokeBounds.rectOf(view)
	invokeAddCursorRect.set(2, unsafe.Pointer(&cursorRectArgument))
	invokeAddCursorRect.set(3, unsafe.Pointer(&cursorArgument))
	invokeAddCursorRect.invoke(view)
}

// newContentView makes window's content view, of the class with the Go
// cursor rect, showing the arrow, and answers it, the window holding it.
func newContentView(window uintptr) uintptr {
	view := send(contentViewClass, selNew)
	words[0], words[1], words[2] = view, contentViewCursor, uintptr(cursors[CursorArrow])
	call(objectSetIvar, 3)
	send1(window, selSetContentView, view)
	Release(view)
	return view
}

// CursorShape names a cursor the binding makes at start.
type CursorShape uint8

const (
	CursorArrow CursorShape = iota
	CursorPointingHand
	CursorIBeam
	CursorCrosshair
	CursorMove
	CursorResizeNorthSouth
	CursorResizeEastWest
	CursorResizeNorthwestSoutheast
	CursorResizeNortheastSouthwest
	CursorNotAllowed
	CursorWait
	// cursorShapes counts the shapes.
	cursorShapes
)

// Cursor is an NSCursor the binding made at start, which lives as long as
// the process.
type Cursor uintptr

// cursors is each shape's cursor, and invisibleCursors an invisible cursor
// of each shape, made by makeCursors: one per shape, so that the cursor
// shown while hidden still tells the shape kept for when it shows again.
var cursors, invisibleCursors [cursorShapes]Cursor

// ShapeCursor answers the cursor of shape, or the invisible cursor of shape
// where invisible is set.
func ShapeCursor(shape CursorShape, invisible bool) Cursor {
	if invisible {
		return invisibleCursors[shape]
	}
	return cursors[shape]
}

// NSCursorFrameResizePosition's top, left and right, and
// NSCursorFrameResizeDirectionsAll, which name macOS 15's frame-resize
// cursors.
const (
	frameResizeTop           = 1 << 0
	frameResizeLeft          = 1 << 1
	frameResizeRight         = 1 << 3
	frameResizeDirectionsAll = 1<<0 | 1<<1
)

// compositingOperationCopy is NSCompositingOperationCopy.
const compositingOperationCopy = 1

// invisibleCursorSize is the side, in points, of the invisible cursors'
// image, as SDL makes its own.
const invisibleCursorSize = 32

// makeCursors makes the cursor's invocations, checking with
// instancesRespondToSelector: whether NSWindow has mouseConfinementRect, and
// every shape's cursor, once per process, on the main thread, retained for
// good, as SDL makes them: NSCursor's own where it has
// one, the four resizes from macOS 15's public frame-resize cursors where
// NSCursor has them, and the rest from HIServices' files, each falling back
// to NSCursor's nearest where its file is missing, as on a macOS without
// it. It makes the invisible cursors of one blank image.
func makeCursors() {
	pool := PushPool()
	defer PopPool(pool)
	for _, made := range []struct {
		invocation *invocation
		class      uintptr
		selector   uintptr
	}{
		{&invokeInitWithImageHotSpot, classNSCursor, selInitWithImageHotSpot},
		{&invokeInitWithSize, classNSImage, selInitWithSize},
		{&invokeSize, classNSImage, selSize},
		{&invokeDrawInRect, classNSImage, selDrawInRect},
		{&invokeDoubleValue, classNSNumber, selDoubleValue},
		{&invokeBounds, classNSView, selBounds},
		{&invokeAddCursorRect, classNSView, selAddCursorRect},
		{&invokeConvertRectToScreen, classNSWindow, selConvertRectToScreen},
	} {
		*made.invocation = newInvocation(made.class, made.selector)
	}
	if boolResult(send1(classNSWindow, selInstancesRespondToSelector, selSetMouseConfinementRect)) {
		invokeSetMouseConfinementRect = newInvocation(classNSWindow, selSetMouseConfinementRect)
	}
	invokeEnterExitEvent = newClassInvocation(classNSEvent, selEnterExitEvent)
	setCrossingArguments()
	for _, own := range []struct {
		shape    CursorShape
		selector uintptr
	}{
		{CursorArrow, selArrowCursor}, {CursorPointingHand, selPointingHandCursor}, {CursorIBeam, selIBeamCursor},
		{CursorCrosshair, selCrosshairCursor}, {CursorNotAllowed, selOperationNotAllowedCursor},
	} {
		cursors[own.shape] = Cursor(send(send(classNSCursor, own.selector), selRetain))
	}
	frameResize := boolResult(send1(classNSCursor, selRespondsToSelector, selFrameResizeCursor))
	for _, resize := range []struct {
		shape    CursorShape
		position uintptr
		file     string
		fallback uintptr
	}{
		{CursorResizeNorthSouth, frameResizeTop, "resizenorthsouth", selResizeUpDownCursor},
		{CursorResizeEastWest, frameResizeLeft, "resizeeastwest", selResizeLeftRightCursor},
		{CursorResizeNorthwestSoutheast, frameResizeTop | frameResizeLeft, "resizenorthwestsoutheast", selClosedHandCursor},
		{CursorResizeNortheastSouthwest, frameResizeTop | frameResizeRight, "resizenortheastsouthwest", selClosedHandCursor},
	} {
		if frameResize {
			cursors[resize.shape] = Cursor(send(send2(classNSCursor, selFrameResizeCursor, resize.position, frameResizeDirectionsAll), selRetain))
		} else {
			cursors[resize.shape] = fileCursor(resize.file, resize.fallback)
		}
	}
	cursors[CursorMove] = fileCursor("move", selClosedHandCursor)
	cursors[CursorWait] = fileCursor("busybutclickable", selArrowCursor)
	blank := newImage(cgSize{width: invisibleCursorSize, height: invisibleCursorSize})
	send(blank, selLockFocus)
	send(blank, selUnlockFocus)
	for shape := range invisibleCursors {
		invisibleCursors[shape] = newCursor(blank, cgPoint{})
	}
	Release(blank)
}

// fileCursor answers a retained cursor made from HIServices' files of name,
// its first frame where it is animated, as SDL makes it, or NSCursor's
// cursor fallback, a selector of the class, where the files are missing.
func fileCursor(name string, fallback uintptr) Cursor {
	startText()
	folder := hiServicesCursors + name + "/"
	info := send1(classNSDictionary, selDictionaryWithContentsOfFile, nsString(folder+"info.plist"))
	image := send1(send(classNSImage, selAlloc), selInitWithContentsOfFile, nsString(folder+"cursor.pdf"))
	if info == 0 || image == 0 || !boolResult(send(image, selIsValid)) {
		if image != 0 {
			Release(image)
		}
		return Cursor(send(send(classNSCursor, fallback), selRetain))
	}
	if frames := send(send1(info, selValueForKey, nsString("frames")), selIntegerValue); int(frames) > 1 {
		size := invokeSize.sizeOf(image)
		frame := cgSize{width: size.width, height: float64(int(size.height / float64(frames)))}
		cropped := newImage(frame)
		send(cropped, selLockFocus)
		cursorRectArgument = cgRect{size: frame}
		sourceRectArgument = cursorRectArgument
		operationArgument, fractionArgument = compositingOperationCopy, 1
		invokeDrawInRect.set(2, unsafe.Pointer(&cursorRectArgument))
		invokeDrawInRect.set(3, unsafe.Pointer(&sourceRectArgument))
		invokeDrawInRect.set(4, unsafe.Pointer(&operationArgument))
		invokeDrawInRect.set(5, unsafe.Pointer(&fractionArgument))
		invokeDrawInRect.invoke(image)
		send(cropped, selUnlockFocus)
		Release(image)
		image = cropped
	}
	hotSpot := cgPoint{
		x: invokeDoubleValue.floatOf(send1(info, selValueForKey, nsString("hotx"))),
		y: invokeDoubleValue.floatOf(send1(info, selValueForKey, nsString("hoty"))),
	}
	cursor := newCursor(image, hotSpot)
	Release(image)
	return cursor
}

// newImage answers a new, empty image of size, which the caller owns.
func newImage(size cgSize) uintptr {
	sizeArgument = size
	invokeInitWithSize.set(2, unsafe.Pointer(&sizeArgument))
	invokeInitWithSize.invoke(send(classNSImage, selAlloc))
	invokeInitWithSize.result(unsafe.Pointer(&objectResult))
	return objectResult
}

// newCursor answers a new cursor of image with its hot spot at hotSpot,
// which the caller owns.
func newCursor(image uintptr, hotSpot cgPoint) Cursor {
	cursorArgument, pointArgument = image, hotSpot
	invokeInitWithImageHotSpot.set(2, unsafe.Pointer(&cursorArgument))
	invokeInitWithImageHotSpot.set(3, unsafe.Pointer(&pointArgument))
	invokeInitWithImageHotSpot.invoke(send(classNSCursor, selAlloc))
	invokeInitWithImageHotSpot.result(unsafe.Pointer(&objectResult))
	return Cursor(objectResult)
}

// sizeOf answers what target answers to the invocation's message, of no
// argument and an NSSize result.
func (i invocation) sizeOf(target uintptr) cgSize {
	i.invoke(target)
	i.result(unsafe.Pointer(&sizeResult))
	return sizeResult
}

// sizeResult is where sizeOf reads an NSSize result into.
var sizeResult cgSize

// Show shows c at once, as the cursor the system shows over the
// application's windows.
func (c Cursor) Show() {
	send(uintptr(c), selSet)
}

// CurrentCursor answers the cursor the application shows.
func CurrentCursor() Cursor {
	return Cursor(send(classNSCursor, selCurrentCursor))
}

// SetCursor has w's cursor rect show c, as the pointer enters w's content
// next, AppKit asking anew for its rect.
func (w Window) SetCursor(c Cursor) {
	view := send(w.window, selContentView)
	words[0], words[1], words[2] = view, contentViewCursor, uintptr(c)
	call(objectSetIvar, 3)
	send1(w.window, selInvalidateCursorRectsForView, view)
}

// IsKey answers whether w is the key window, the one with the keyboard's
// focus, which none is while the application is inactive.
func (w Window) IsKey() bool {
	return boolResult(send(w.window, selIsKeyWindow))
}

// Is answers whether w is window, an NSWindow, such as EventCrossing
// answers.
func (w Window) Is(window uintptr) bool {
	return w.window == window
}

// CanConfine answers whether NSWindow has the private mouseConfinementRect,
// which Confine sets, as macOS 26 does.
func CanConfine() bool {
	return invokeSetMouseConfinementRect != 0
}

// Confine keeps the pointer inside w's content, through NSWindow's private
// mouseConfinementRect, which only CanConfine's system has, and answers the
// size of the content it keeps it in, in points, which a resize changes
// under it.
func (w Window) Confine() (width, height float64) {
	cursorRectArgument = invokeFrame.rectOf(send(w.window, selContentView))
	invokeSetMouseConfinementRect.set(2, unsafe.Pointer(&cursorRectArgument))
	invokeSetMouseConfinementRect.invoke(w.window)
	return cursorRectArgument.size.width, cursorRectArgument.size.height
}

// Unconfine frees the pointer Confine kept inside w's content.
func (w Window) Unconfine() {
	cursorRectArgument = cgRect{}
	invokeSetMouseConfinementRect.set(2, unsafe.Pointer(&cursorRectArgument))
	invokeSetMouseConfinementRect.invoke(w.window)
}

// locked is set while Lock holds the cursor.
var locked bool

// Lock holds the cursor hidden in the middle of w's content, detached from
// the mouse, whose motion events still carry its deltas, as SDL's relative
// mode does, even where the system refuses to move it there. Unlock lets it
// go.
func (w Window) Lock() {
	locked = true
	width, height := w.ContentSize()
	_ = w.Warp(width/2, height/2)
	words[0] = 0
	call(cgAssociateMouseAndMouseCursorPosition, 1)
	send(classNSCursor, selCursorHide)
}

// Unlock lets the cursor Lock held go, attached to the mouse and shown
// again, and does nothing where none is held.
func Unlock() {
	if !locked {
		return
	}
	words[0] = 1
	call(cgAssociateMouseAndMouseCursorPosition, 1)
	send(classNSCursor, selCursorUnhide)
	locked = false
}

// Warp moves the cursor to x and y in w's content, in points from its top
// left corner, making no event, and answers why the system refused. Outside
// a lock it attaches the cursor to the mouse again at once, which ends the
// quarter second the system holds the mouse's motion after a warp, as SDL
// does. It allocates once, calling CGWarpMouseCursorPosition.
func (w Window) Warp(x, y float64) error {
	pool := PushPool()
	defer PopPool(pool)
	content := w.contentOnScreen()
	mainScreen := invokeFrame.rectOf(send(send(classNSScreen, selScreens), selFirstObject))
	point := cgPoint{x: content.origin.x + x, y: mainScreen.size.height - content.origin.y - content.size.height + y}
	if result := cgWarpMouseCursorPosition(point); result != 0 {
		return fmt.Errorf("appkit: CGWarpMouseCursorPosition failed with CGError %d", result)
	}
	if !locked {
		words[0] = 1
		call(cgAssociateMouseAndMouseCursorPosition, 1)
	}
	return nil
}

// contentOnScreen answers w's content's rect on the screen, in AppKit's
// screen coordinates, from the bottom left corner of the main screen.
func (w Window) contentOnScreen() cgRect {
	rectArgument = invokeFrame.rectOf(send(w.window, selContentView))
	invokeConvertRectToScreen.set(2, unsafe.Pointer(&rectArgument))
	return invokeConvertRectToScreen.rectOf(w.window)
}

// The types of the events the pointer's crossing makes, NSEventType's
// NSEventTypeMouseEntered and NSEventTypeMouseExited.
const (
	eventTypeMouseEntered = 8
	eventTypeMouseExited  = 9
)

// EventCrossing answers, where event, which NextEvent answered, is the
// pointer entering or leaving a window, that window and whether it entered.
func EventCrossing(event uintptr) (window uintptr, entered, isCrossing bool) {
	switch send(event, selType) {
	case eventTypeMouseEntered:
		return send(event, selWindow), true, true
	case eventTypeMouseExited:
		return send(event, selWindow), false, true
	}
	return 0, false, false
}

// setCrossingArguments sets the arguments of the crossings PostCrossing
// makes that every crossing shares, which the invocation keeps: at the
// window's origin, with no modifier, timestamp, context, number, tracking
// area or data.
func setCrossingArguments() {
	invokeEnterExitEvent.set(3, unsafe.Pointer(&zeroPointArgument))
	invokeEnterExitEvent.set(4, unsafe.Pointer(&zeroWordArgument))
	invokeEnterExitEvent.set(5, unsafe.Pointer(&zeroFloatArgument))
	invokeEnterExitEvent.set(7, unsafe.Pointer(&zeroWordArgument))
	invokeEnterExitEvent.set(8, unsafe.Pointer(&zeroWordArgument))
	invokeEnterExitEvent.set(9, unsafe.Pointer(&zeroWordArgument))
	invokeEnterExitEvent.set(10, unsafe.Pointer(&zeroWordArgument))
}

// PostCrossing posts the pointer entering w, or leaving it where entered is
// false, as the window server tells it, for NextEvent to answer after the
// events pending.
func (w Window) PostCrossing(entered bool) {
	pool := PushPool()
	defer PopPool(pool)
	eventTypeArgument = eventTypeMouseExited
	if entered {
		eventTypeArgument = eventTypeMouseEntered
	}
	windowNumberArgument = send(w.window, selWindowNumber)
	invokeEnterExitEvent.set(2, unsafe.Pointer(&eventTypeArgument))
	invokeEnterExitEvent.set(6, unsafe.Pointer(&windowNumberArgument))
	invokeEnterExitEvent.invoke(classNSEvent)
	invokeEnterExitEvent.result(unsafe.Pointer(&objectResult))
	send2(application, selPostEventAtStart, objectResult, 0)
}
