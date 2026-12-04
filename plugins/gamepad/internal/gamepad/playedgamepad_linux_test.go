// Added for cog: this file is not the vendored code's.

//go:build !android

package gamepad

import (
	"testing"
	"unsafe"

	"golang.org/x/sys/unix"
)

// PlayedGamepads are an evdev gamepad with a touchpad.
var PlayedGamepads = []PlayedGamepad{
	{Name: "evdev", Play: playEvdev},
}

// openPipe opens a pipe, for the test to write events into the one end, if any,
// and the other to be read as an event node is.
func openPipe(t *testing.T) (written, read int) {
	t.Helper()
	var pipe [2]int
	if err := unix.Pipe2(pipe[:], unix.O_NONBLOCK|unix.O_CLOEXEC); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() {
		_ = unix.Close(pipe[0])
		_ = unix.Close(pipe[1])
	})
	return pipe[1], pipe[0]
}

func playEvdev(t *testing.T) func(pressed bool) {
	inotify, err := unix.InotifyInit1(unix.IN_NONBLOCK | unix.IN_CLOEXEC)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = unix.Close(inotify) })
	writtenEvents, readEvents := openPipe(t)
	writtenTouches, readTouches := openPipe(t)

	native := &nativeGamepadImpl{
		fdPlus1:      readEvents + 1,
		touch:        &touchNode{fdPlus1: readTouches + 1, slots: make([]touchContact, 2)},
		axisCount_:   1,
		buttonCount_: 1,
		hatCount_:    1,
	}
	for code := range native.keyMap {
		native.keyMap[code] = -1
	}
	for code := range native.absMap {
		native.absMap[code] = -1
	}
	native.keyMap[_BTN_A-_BTN_MISC] = 0
	native.absMap[_ABS_X] = 0
	native.absMap[_ABS_HAT0X] = 0
	native.absMap[_ABS_HAT0Y] = 0
	native.computeStandardLayout(0)
	connectAlone(t, &nativeGamepadsImpl{inotifyPlus1: inotify + 1}, "", native)

	write := func(written int, events []input_event) {
		bytes := unsafe.Slice((*byte)(unsafe.Pointer(&events[0])), len(events)*inputEventSize)
		if _, err := unix.Write(written, bytes); err != nil {
			t.Fatal(err)
		}
	}
	buttonEvents := []input_event{{typ: unix.EV_KEY, code: _BTN_A}, {typ: unix.EV_SYN, code: _SYN_REPORT}}
	touchEvents := []input_event{{typ: unix.EV_ABS, code: _ABS_MT_TRACKING_ID}, {typ: unix.EV_SYN, code: _SYN_REPORT}}
	pressedBefore := false
	return func(pressed bool) {
		if native.touch == nil || native.touch.slots[0].active != pressedBefore {
			t.Fatal("the touch was not read")
		}
		pressedBefore = pressed
		buttonEvents[0].value = 0
		touchEvents[0].value = -1
		if pressed {
			buttonEvents[0].value = 1
			touchEvents[0].value = 1
		}
		write(writtenEvents, buttonEvents)
		write(writtenTouches, touchEvents)
	}
}
