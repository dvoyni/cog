//go:build amd64 || arm64

package appkit

import (
	"errors"
	"math"
	"sync"
	"time"
	"unsafe"

	"github.com/ebitengine/purego"
)

// The mouse's events are made for platformnative's tests, as the user's
// mouse makes them, and posted to the application's queue with
// postEvent:atStart:, for the pump to read: nothing reaches the window
// server. NSEvent's constructors make a crossing, and a button's event or a
// move of no button number or delta; the others are made by one of them,
// its CGEvent's type and fields set, and made an NSEvent again with
// eventWithCGEvent:. Such an event is located in its window, as it is read,
// by where the window server last told AppKit the window is, which it tells
// through the run loop some time after the window opens or moves: an event
// made before and read after would land elsewhere than asked. So an event is
// made only once it lands where asked, the run loop run meanwhile.

// The CGEvent fields an event made sets, Core Graphics' CGEventField.
const (
	fieldButtonNumber            = 3  // kCGMouseEventButtonNumber
	fieldDeltaX                  = 4  // kCGMouseEventDeltaX
	fieldDeltaY                  = 5  // kCGMouseEventDeltaY
	fieldScrollIsContinuous      = 88 // kCGScrollWheelEventIsContinuous
	fieldScrollFixedPtDeltaAxis1 = 93 // kCGScrollWheelEventFixedPtDeltaAxis1, Y in lines, 16.16
	fieldScrollFixedPtDeltaAxis2 = 94 // kCGScrollWheelEventFixedPtDeltaAxis2, X in lines, 16.16
	fieldScrollPointDeltaAxis1   = 96 // kCGScrollWheelEventPointDeltaAxis1, Y in points
	fieldScrollPointDeltaAxis2   = 97 // kCGScrollWheelEventPointDeltaAxis2, X in points
)

// placingTimeout is how long an event made waits for the window server to
// tell AppKit where its window is.
const placingTimeout = 2 * time.Second

// placingTolerance is how far from where it is asked an event made may land,
// in points, far below what a float32 tells apart in a window.
const placingTolerance = 1e-6

// Core Graphics' functions and the constructors' invocations making the
// mouse's events, set up by startMaking.
var (
	cgEventSetType, cgEventSetIntegerValueField uintptr
	invokeMouseEvent, invokeEnterExitEvent      invocation
)

// making sets the making up once per process, and makingErr is why it could
// not.
var (
	making    sync.Once
	makingErr error
)

// errNotPlaced is what a make answers where AppKit would not place the
// event where it was asked within placingTimeout.
var errNotPlaced = errors.New("appkit: AppKit placed the event made elsewhere than asked for 2s")

// The storage of the constructors' arguments, zeroArgument standing for
// each set once to zero, and of the fields an event made through its
// CGEvent is given.
var (
	madeType       uintptr
	madeLocation   cgPoint
	madeFlags      uintptr
	madeNumber     uintptr
	madeClickCount uintptr
	madePressure   float32
	zeroArgument   uintptr

	madeFields [5][2]uintptr
)

// startMaking sets the making up, once Load has loaded the binding: Core
// Graphics' functions, which AppKit has loaded, and the constructors'
// invocations, their arguments always zero set, answering why it could not.
func startMaking() error {
	making.Do(func() { makingErr = setUpMaking() })
	return makingErr
}

// setUpMaking is startMaking's work.
func setUpMaking() error {
	if err := Load(); err != nil {
		return err
	}
	var err error
	if cgEventSetType, err = symbol(purego.RTLD_DEFAULT, "CGEventSetType"); err != nil {
		return err
	}
	if cgEventSetIntegerValueField, err = symbol(purego.RTLD_DEFAULT, "CGEventSetIntegerValueField"); err != nil {
		return err
	}
	invokeMouseEvent = invocationOf(send1(classNSEvent, selMethodSignatureForSelector, selMouseEventWithType), selMouseEventWithType)
	invokeEnterExitEvent = invocationOf(send1(classNSEvent, selMethodSignatureForSelector, selEnterExitEventWithType), selEnterExitEventWithType)
	if invokeMouseEvent == 0 || invokeEnterExitEvent == 0 {
		return errors.New("appkit: a constructor of NSEvent is missing")
	}
	// The timestamp, the context, the event number, and a crossing's
	// tracking number and user data.
	for _, index := range []int{5, 7, 8} {
		invokeMouseEvent.set(index, unsafe.Pointer(&zeroArgument))
		invokeEnterExitEvent.set(index, unsafe.Pointer(&zeroArgument))
	}
	invokeEnterExitEvent.set(9, unsafe.Pointer(&zeroArgument))
	invokeEnterExitEvent.set(10, unsafe.Pointer(&zeroArgument))
	return nil
}

// PostMouseButton posts to the application's queue the mouse's button
// going down in w, or up where pressed is false, at x and y, its location
// in w, with flags: button 0 is the left one, 1 the right one, 2 the middle
// one, then the others.
func PostMouseButton(w Window, button int, pressed bool, x, y float64, flags ModifierFlags) error {
	if err := startMaking(); err != nil {
		return err
	}
	down, up := EventOtherMouseDown, EventOtherMouseUp
	switch button {
	case 0:
		down, up = EventLeftMouseDown, EventLeftMouseUp
	case 1:
		down, up = EventRightMouseDown, EventRightMouseUp
	}
	eventType := up
	madeClickCount, madePressure = 1, 0
	if pressed {
		eventType, madePressure = down, 1
	}
	madeFields[0] = [2]uintptr{fieldButtonNumber, uintptr(button)}
	return postPlaced(w, eventType, 0, madeFields[:1], x, y, flags)
}

// PostMouseMove posts to the application's queue the mouse's move in w to x
// and y, its location in w, by dx and dy, its delta in points, Y down, with
// flags.
func PostMouseMove(w Window, x, y float64, dx, dy int, flags ModifierFlags) error {
	if err := startMaking(); err != nil {
		return err
	}
	madeClickCount, madePressure = 0, 0
	madeFields[0] = [2]uintptr{fieldDeltaX, uintptr(dx)}
	madeFields[1] = [2]uintptr{fieldDeltaY, uintptr(dy)}
	return postPlaced(w, EventMouseMoved, 0, madeFields[:2], x, y, flags)
}

// PostScroll posts to the application's queue a precise scroll in w at x
// and y, its location in w, of pointsX and pointsY, its scrollingDeltaX and
// scrollingDeltaY, Y up, with flags: a trackpad's, whose points are whole.
func PostScroll(w Window, x, y float64, pointsX, pointsY int, flags ModifierFlags) error {
	if err := startMaking(); err != nil {
		return err
	}
	madeClickCount, madePressure = 0, 0
	madeFields[0] = [2]uintptr{fieldScrollIsContinuous, 1}
	madeFields[1] = [2]uintptr{fieldScrollPointDeltaAxis1, uintptr(pointsY)}
	madeFields[2] = [2]uintptr{fieldScrollPointDeltaAxis2, uintptr(pointsX)}
	madeFields[3] = [2]uintptr{fieldScrollFixedPtDeltaAxis1, uintptr(pointsY << 16 / PointsPerLine)}
	madeFields[4] = [2]uintptr{fieldScrollFixedPtDeltaAxis2, uintptr(pointsX << 16 / PointsPerLine)}
	return postPlaced(w, EventMouseMoved, EventScrollWheel, madeFields[:5], x, y, flags)
}

// PostCrossing posts to the application's queue the pointer entering w, or
// leaving it where entered is false, as its tracking area tells them.
func PostCrossing(w Window, entered bool) error {
	if err := startMaking(); err != nil {
		return err
	}
	pool := PushPool()
	defer PopPool(pool)
	eventType := EventMouseExited
	if entered {
		eventType = EventMouseEntered
	}
	setMadeArguments(invokeEnterExitEvent, eventType, send(w.window, selWindowNumber), cgPoint{}, 0)
	invokeEnterExitEvent.invoke(classNSEvent)
	invokeEnterExitEvent.result(unsafe.Pointer(&objectResult))
	send2(application, selPostEventAtStart, objectResult, 0)
	return nil
}

// postPlaced posts an event of eventType, its CGEvent given cgType unless 0
// and fields, by number and value, in w at x and y, its location in w, with
// flags, once it lands there, the run loop run until it does, or answers
// errNotPlaced.
func postPlaced(w Window, eventType, cgType EventType, fields [][2]uintptr, x, y float64, flags ModifierFlags) error {
	pool := PushPool()
	defer PopPool(pool)
	number := send(w.window, selWindowNumber)
	deadline := time.Now().Add(placingTimeout)
	for {
		setMadeArguments(invokeMouseEvent, eventType, number, cgPoint{x, y}, flags)
		invokeMouseEvent.set(9, unsafe.Pointer(&madeClickCount))
		invokeMouseEvent.set(10, unsafe.Pointer(&madePressure))
		invokeMouseEvent.invoke(classNSEvent)
		invokeMouseEvent.result(unsafe.Pointer(&objectResult))
		cg := send(objectResult, selCGEvent)
		if cgType != 0 {
			words[0], words[1] = cg, uintptr(cgType)
			call(cgEventSetType, 2)
		}
		for _, field := range fields {
			words[0], words[1], words[2] = cg, field[0], field[1]
			call(cgEventSetIntegerValueField, 3)
		}
		made := send1(classNSEvent, selEventWithCGEvent, cg)
		landed := invokeLocationInWindow.pointOf(made)
		if math.Abs(landed.x-x) < placingTolerance && math.Abs(landed.y-y) < placingTolerance {
			send2(application, selPostEventAtStart, made, 0)
			return nil
		}
		if time.Now().After(deadline) {
			return errNotPlaced
		}
		// Peeking runs the run loop, leaving every event queued.
		send4(application, selNextEvent, eventMaskAny, distantPast, defaultRunLoopMode, 0)
		time.Sleep(time.Millisecond)
	}
}

// setMadeArguments sets the arguments a constructor's invocation takes the
// same, its type, its location, its flags and its window's number.
func setMadeArguments(constructor invocation, eventType EventType, number uintptr, location cgPoint, flags ModifierFlags) {
	madeType, madeLocation, madeFlags, madeNumber = uintptr(eventType), location, uintptr(flags), number
	constructor.set(2, unsafe.Pointer(&madeType))
	constructor.set(3, unsafe.Pointer(&madeLocation))
	constructor.set(4, unsafe.Pointer(&madeFlags))
	constructor.set(6, unsafe.Pointer(&madeNumber))
}
