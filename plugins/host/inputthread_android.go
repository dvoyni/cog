//go:build amd64 || arm64

package host

/*
#include <android/input.h>
#include <android/looper.h>
#include <android/native_activity.h>

#include "keyreading_android.h"
#include "motionreading_android.h"
*/
import "C"

import (
	"runtime"
	"sync"

	"github.com/dvoyni/cog/plugins/platform"
)

// inputThread is host's input thread, which reads the activity's input
// queue: a goroutine locked to its thread, with an ALooper of its own the
// queue is attached to, which finishes each event as it reads it, as
// Android holds a device's next events until it does. NativeActivity's
// onInputQueueCreated and onInputQueueDestroyed, on Java's main thread, hand
// it the queue, and nil, through handed, and return once it answers on
// attached: Android may not be told of the queue after. looper is set
// before the goroutine starts reading; the touch's fields and the keyboard
// are the thread's alone: whether a finger or stylus drives the pointer, its
// pointer's ID, and where it was last recorded, in pixels; and what the
// thread reads keys with.
type inputThread struct {
	looper        *C.ALooper
	handed        chan *C.AInputQueue
	attached      chan struct{}
	touching      bool
	touchID       C.int32_t
	touchPosition platform.Point
	keyboard      androidKeyboard
}

// processInputThread is host's input thread: one for the process, started
// at the first input queue Android gives, kept as the system makes the
// activity again.
var processInputThread = inputThread{handed: make(chan *C.AInputQueue, 1), attached: make(chan struct{})}

// inputThreadStart starts processInputThread's goroutine once in the process.
var inputThreadStart sync.Once

// lastEvent is the event the input thread read last, and lastMotion and
// lastKey the motion or key it read of it, in package storage, as every pointer handed to a cgo
// call is, so that reading one allocates nothing.
var lastEvent *C.AInputEvent

var lastMotion C.motionReading

var lastKey C.keyReading

// hostInputQueueCreated is NativeActivity's onInputQueueCreated: it starts
// the input thread at the first queue in the process, attached to activity's
// VM, hands it queue and waits until it attached it.
//
//export hostInputQueueCreated
func hostInputQueueCreated(activity *C.ANativeActivity, queue *C.AInputQueue) {
	inputThreadStart.Do(func() {
		prepared := make(chan struct{})
		go processInputThread.run(prepared, activity.vm)
		<-prepared
	})
	processInputThread.hand(queue)
}

// hostInputQueueDestroyed is NativeActivity's onInputQueueDestroyed: it
// waits until the input thread read the queue to its end and detached it.
//
//export hostInputQueueDestroyed
func hostInputQueueDestroyed(*C.ANativeActivity, *C.AInputQueue) {
	processInputThread.hand(nil)
}

// hand gives the thread queue in place of the one it reads, nil for none,
// and returns once it attached it.
func (t *inputThread) hand(queue *C.AInputQueue) {
	t.handed <- queue
	C.ALooper_wake(t.looper)
	<-t.attached
}

// run prepares the thread's looper, attaches the thread to vm for its life,
// reading the labels of Android's virtual keyboard, closes prepared, and
// reads the queue it was handed. Where it cannot attach, keys have no labels
// and type no text. A queue handed meanwhile replaces it, read to its end
// and the touch cancelled first. It looks for one, and for the labels' map
// gone stale, at every return of the looper, not only at a wake: a wake and
// the queue's input in one poll answer the input alone. A stale map is
// loaded again, Android's virtual keyboard's where its device is gone, the
// labels read anew where it changed.
func (t *inputThread) run(prepared chan<- struct{}, vm *C.JavaVM) {
	runtime.LockOSThread()
	t.looper = C.ALooper_prepare(C.ALOOPER_PREPARE_ALLOW_NON_CALLBACKS)
	keyboard := &t.keyboard
	keyboard.attached = C.attachCharacterMaps(vm) == 1
	if keyboard.attached && C.loadCharacterMap(&keyboard.labelMap, virtualKeyboardID) == 1 {
		keyboard.readLabels()
	}
	close(prepared)
	var queue *C.AInputQueue
	for {
		C.ALooper_pollOnce(-1, nil, nil, nil)
		if staleLabelMap.Swap(false) && keyboard.attached && C.loadCharacterMap(&keyboard.labelMap, keyboard.labelMap.deviceID) == 1 {
			keyboard.readLabels()
		}
		select {
		case next := <-t.handed:
			if queue != nil {
				t.readQueue(queue)
				C.AInputQueue_detachLooper(queue)
				t.cancelTouch()
			}
			queue = next
			if queue != nil {
				C.AInputQueue_attachLooper(queue, t.looper, 0, nil, nil)
			}
			t.attached <- struct{}{}
		default:
		}
		if queue != nil {
			t.readQueue(queue)
		}
	}
}

// readQueue records and finishes every event queue holds, once the input
// method saw it: every motion and every key host reports handled, any other
// key the system's, so the volume keys stay the phone's.
func (t *inputThread) readQueue(queue *C.AInputQueue) {
	for C.AInputQueue_getEvent(queue, &lastEvent) >= 0 {
		if C.AInputQueue_preDispatchEvent(queue, lastEvent) != 0 {
			continue // the input method took it, and finishes it
		}
		handled := C.int(1)
		switch C.AInputEvent_getType(lastEvent) {
		case C.AINPUT_EVENT_TYPE_MOTION:
			C.readMotion(lastEvent, &lastMotion)
			t.recordMotion(&lastMotion)
		case C.AINPUT_EVENT_TYPE_KEY:
			C.readKey(lastEvent, &lastKey)
			if !t.keyboard.recordKey(&lastKey) {
				handled = 0
			}
		}
		C.AInputQueue_finishEvent(queue, lastEvent, handled)
	}
}

// recordMotion records what motion does to the touch: the first finger or
// stylus down, while none is, starts it, and its moves, its lift and a
// cancel follow it. Every other pointer, and a pointer of another tool, such
// as a mouse, is dropped, as are a move that leaves the touch where it was
// and the batched samples Android keeps in the event's history.
func (t *inputThread) recordMotion(motion *C.motionReading) {
	index := int((motion.action & C.AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> C.AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT)
	switch motion.action & C.AMOTION_EVENT_ACTION_MASK {
	case C.AMOTION_EVENT_ACTION_DOWN:
		toolType := motion.toolTypes[0]
		if t.touching || motion.pointerCount == 0 || (toolType != C.AMOTION_EVENT_TOOL_TYPE_FINGER && toolType != C.AMOTION_EVENT_TOOL_TYPE_STYLUS) {
			return
		}
		t.touching = true
		t.touchID = motion.ids[0]
		t.recordTouch(androidRecordTouchDown, readPointerPosition(motion, 0))
	case C.AMOTION_EVENT_ACTION_MOVE:
		if !t.touching {
			return
		}
		for i := range int(motion.pointerCount) {
			if motion.ids[i] == t.touchID {
				if position := readPointerPosition(motion, i); position != t.touchPosition {
					t.recordTouch(androidRecordTouchMove, position)
				}
				return
			}
		}
	case C.AMOTION_EVENT_ACTION_UP, C.AMOTION_EVENT_ACTION_POINTER_UP:
		if t.touching && index < int(motion.pointerCount) && motion.ids[index] == t.touchID {
			t.touching = false
			t.recordTouch(androidRecordTouchUp, readPointerPosition(motion, index))
		}
	case C.AMOTION_EVENT_ACTION_CANCEL:
		t.cancelTouch()
	}
}

// recordTouch records the touch's change of kind at position, in pixels.
func (t *inputThread) recordTouch(kind androidRecordKind, position platform.Point) {
	t.touchPosition = position
	receivedRecords.Push(androidRecord{kind: kind, position: position})
}

// cancelTouch records the touch's cancel, if a finger or stylus drives the
// pointer, and ends it.
func (t *inputThread) cancelTouch() {
	if !t.touching {
		return
	}
	t.touching = false
	receivedRecords.Push(androidRecord{kind: androidRecordTouchCancel})
}

// readPointerPosition reads the position of motion's pointer at index, in
// pixels.
func readPointerPosition(motion *C.motionReading, index int) platform.Point {
	return platform.Point{X: float32(motion.xs[index]), Y: float32(motion.ys[index])}
}
