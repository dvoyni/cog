//go:build amd64 || arm64

package appkit

import (
	"errors"
	"sync"
	"unsafe"

	"github.com/ebitengine/purego"
)

// A change of a window's focus is made for host's tests as an event of the
// application's own, posted to its queue with postEvent:atStart: after the
// events posted before it, which a local monitor of the application's
// events turns into its window delegate's windowDidBecomeKey: or
// windowDidResignKey: as the pump hands it to the application, as AppKit
// tells a change of the key window while it handles an event: AppKit gives
// the key to no window of an application it does not activate, and it may
// not activate a binary started unattended. It is not performed on the main
// thread's run loop, which nextEventMatchingMask: runs before it answers an
// event posted after another event still pending, so that what the run loop
// performs falls before that event: a key going down posted behind an
// event of AppKit's own, as its activation, and the focus loss after it
// were told in the other order.

// focusEventSubtype is the subtype of the events PostFocus posts, of the
// application-defined type, which the monitor tells apart from any other
// event of the application's own.
const focusEventSubtype = 0x436F

// eventTypeApplicationDefined is NSEventTypeApplicationDefined, and
// eventMaskApplicationDefined NSEventMaskApplicationDefined, which the
// monitor is called for alone.
const (
	eventTypeApplicationDefined = 15
	eventMaskApplicationDefined = 1 << eventTypeApplicationDefined
)

// blockIsGlobal is BLOCK_IS_GLOBAL, the flag of a block in static storage,
// which Block_copy answers as it is and never frees.
const blockIsGlobal = 1 << 28

// block is a block's literal, as the blocks ABI lays it out.
type block struct {
	isa             uintptr
	flags, reserved int32
	invoke          uintptr
	descriptor      *blockDescriptor
}

// blockDescriptor is a block's descriptor, of no copy and dispose helpers.
type blockDescriptor struct{ reserved, size uintptr }

// The monitor's handler, a global block, and its descriptor: package
// storage, which never moves, as the block is kept by NSEvent.
var (
	focusMonitor           block
	focusMonitorDescriptor = blockDescriptor{size: unsafe.Sizeof(block{})}
)

// The selectors of the focus's making, and the invocation of NSEvent's
// constructor of an event of the application's own, set up by
// startFocusMaking.
var (
	selOtherEventWithType, selAddLocalMonitor, selSubtype, selData1, selDelegate uintptr
	invokeOtherEvent                                                             invocation
)

// focusMaking sets the making of focus changes up once per process, and
// focusMakingErr is why it could not.
var (
	focusMaking    sync.Once
	focusMakingErr error
)

// The storage of the constructor's arguments a focus change sets beside
// those setMadeArguments sets: its subtype, and data1, 1 for a focus
// gained, 0 for one lost.
var (
	focusSubtype     int16 = focusEventSubtype
	focusGainedValue uintptr
)

// startFocusMaking sets the making of focus changes up, once Load has
// loaded the binding: the selectors, the constructor's invocation, its
// timestamp, context and data2 always zero, and the monitor, installed for
// the rest of the process, answering why it could not.
func startFocusMaking() error {
	focusMaking.Do(func() { focusMakingErr = setUpFocusMaking() })
	return focusMakingErr
}

// setUpFocusMaking is startFocusMaking's work.
func setUpFocusMaking() error {
	if err := Load(); err != nil {
		return err
	}
	for _, selector := range []struct {
		selector *uintptr
		name     string
	}{
		{&selOtherEventWithType, "otherEventWithType:location:modifierFlags:timestamp:windowNumber:context:subtype:data1:data2:"},
		{&selAddLocalMonitor, "addLocalMonitorForEventsMatchingMask:handler:"},
		{&selSubtype, "subtype"}, {&selData1, "data1"}, {&selDelegate, "delegate"},
	} {
		startText()
		words[0] = cString(selector.name)
		*selector.selector = call(selRegisterName, 1)
	}
	if invokeOtherEvent = newClassInvocation(classNSEvent, selOtherEventWithType); invokeOtherEvent == 0 {
		return errors.New("appkit: NSEvent's constructor of the application's own events is missing")
	}
	invokeOtherEvent.set(5, unsafe.Pointer(&zeroFloatArgument))
	invokeOtherEvent.set(7, unsafe.Pointer(&zeroWordArgument))
	invokeOtherEvent.set(8, unsafe.Pointer(&focusSubtype))
	invokeOtherEvent.set(10, unsafe.Pointer(&zeroWordArgument))
	isa, err := symbol(purego.RTLD_DEFAULT, "_NSConcreteGlobalBlock")
	if err != nil {
		return err
	}
	focusMonitor = block{isa: isa, flags: blockIsGlobal, invoke: purego.NewCallback(tellFocusMade), descriptor: &focusMonitorDescriptor}
	if send2(classNSEvent, selAddLocalMonitor, eventMaskApplicationDefined, uintptr(unsafe.Pointer(&focusMonitor))) == 0 {
		return errors.New("appkit: NSEvent would not install the monitor of the focus changes made")
	}
	return nil
}

// tellFocusMade is the monitor's handler, called by the application as it
// is handed an event of its own: an event PostFocus posted has its window's
// delegate sent windowDidBecomeKey: or windowDidResignKey:, and is
// consumed; another goes on as it is. A window closed since has no
// delegate, and is told nothing.
func tellFocusMade(_, event uintptr) uintptr {
	if int16(send(event, selSubtype)) != focusEventSubtype {
		return event
	}
	selector := selWindowDidResignKey
	if send(event, selData1) != 0 {
		selector = selWindowDidBecomeKey
	}
	if delegate := send(WindowOf(event), selDelegate); delegate != 0 {
		send1(delegate, selector, 0)
	}
	return 0
}

// PostFocus posts to the application's queue w becoming the key window, or
// stopping being it where focused is false, which its delegate is told as
// the pump hands the event to the application, in order after the events
// posted before it, as AppKit tells a change of the key window.
func (w Window) PostFocus(focused bool) error {
	if err := startFocusMaking(); err != nil {
		return err
	}
	pool := PushPool()
	defer PopPool(pool)
	setMadeArguments(invokeOtherEvent, eventTypeApplicationDefined, send(w.window, selWindowNumber), cgPoint{}, 0)
	focusGainedValue = 0
	if focused {
		focusGainedValue = 1
	}
	invokeOtherEvent.set(9, unsafe.Pointer(&focusGainedValue))
	invokeOtherEvent.invoke(classNSEvent)
	invokeOtherEvent.result(unsafe.Pointer(&objectResult))
	if objectResult == 0 {
		return errors.New("appkit: NSEvent made no event of the application's own")
	}
	send2(application, selPostEventAtStart, objectResult, 0)
	return nil
}
