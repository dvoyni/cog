//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl

import (
	"os"
	"runtime"
	"strings"
	"testing"
	"unsafe"
)

// init keeps the main goroutine on the main thread, where TestMain runs what
// the tests send to mainThread: SDL wants its video started and called there.
func init() { runtime.LockOSThread() }

// mainThread takes the functions the tests run on the main thread.
var mainThread = make(chan func())

func TestMain(m *testing.M) {
	exitCode := make(chan int)
	go func() { exitCode <- m.Run() }()
	for {
		select {
		case run := <-mainThread:
			run()
		case code := <-exitCode:
			os.Exit(code)
		}
	}
}

// onMainThread runs run on the main thread, and waits for it. run reports a
// failure with t.Error, since t.Fatal ends the goroutine it is called on.
func onMainThread(run func()) {
	finished := make(chan struct{})
	mainThread <- func() {
		defer close(finished)
		run()
	}
	<-finished
}

func TestCStringsAreNullTerminatedCopiesThatOutgrowTheBuffer(t *testing.T) {
	long := strings.Repeat("x", max(1000, len(text.buffer)))
	startText()
	first := cString("first")
	firstBuffer := text.buffer
	second := cString(long)
	if first != uintptr(unsafe.Pointer(&firstBuffer[0])) || string(firstBuffer[:6]) != "first\x00" {
		t.Errorf("the first string is %q, want it null-terminated at the buffer's start", firstBuffer[:6])
	}
	if second != uintptr(unsafe.Pointer(&text.buffer[0])) || string(text.buffer[:len(long)+1]) != long+"\x00" || !text.grown {
		t.Error("the string that outgrew the buffer is not null-terminated at the grown buffer's start")
	}
	startText()
	if again := cString("again"); again != uintptr(unsafe.Pointer(&text.buffer[0])) || text.grown {
		t.Error("a call after one that outgrew the buffer does not start at the grown buffer's start")
	}
}

// TestAWindowOpensAndItsCloseRequestIsPolledWithoutAllocating drives the
// binding through SDL's dummy video driver, which needs no display, chosen
// over any SDL_VIDEO_DRIVER the environment names: a window opens at its
// size, a close request pushed for it is polled back with its ID, and polling
// allocates nothing.
func TestAWindowOpensAndItsCloseRequestIsPolledWithoutAllocating(t *testing.T) {
	mustLoad(t)
	onMainThread(func() {
		if !SetHintWithPriority(HintVideoDriver, "dummy", HintOverride) {
			t.Error("SDL refused the dummy video driver")
			return
		}
		if !Init(InitVideo) {
			t.Errorf("Init answered false: %s", GetError())
			return
		}
		defer Quit()
		if WasInit(InitVideo) != InitVideo || GetCurrentVideoDriver() != "dummy" {
			t.Errorf("SDL's video is started %v on %q, want started on the dummy driver", WasInit(InitVideo), GetCurrentVideoDriver())
		}
		window := CreateWindow("binding test", 64, 48, WindowHidden|WindowResizable)
		if window == 0 {
			t.Errorf("CreateWindow answered none: %s", GetError())
			return
		}
		defer DestroyWindow(window)
		if width, height, ok := GetWindowSize(window); !ok || width != 64 || height != 48 {
			t.Errorf("the window is %dx%d (%v), want 64x48", width, height, ok)
		}
		id := GetWindowID(window)
		var pushed Event
		pushed.Window().Type = EventWindowCloseRequested
		pushed.Window().WindowID = id
		if !PushEvent(&pushed) {
			t.Errorf("PushEvent answered false: %s", GetError())
		}
		found := false
		var polled Event
		for PollEvent(&polled) {
			if polled.Type == EventWindowCloseRequested && polled.Window().WindowID == id {
				found = true
			}
		}
		if !found {
			t.Error("the close request pushed was not polled back")
		}
		if allocations := testing.AllocsPerRun(100, func() {
			PushEvent(&pushed)
			for PollEvent(&polled) {
			}
		}); allocations != 0 {
			t.Errorf("a push and its poll allocated %v times, want none", allocations)
		}
	})
}

// TestKeysAreLabelledByTheLayoutAndAKeyEventIsPolledAsPushed drives the
// binding through SDL's dummy video driver, which keeps SDL's default US
// layout: a letter's keycode is its character, Enter's a control character
// and F1's its scancode with the mask; a key event pushed is polled back
// field for field; the mouse's state is read.
func TestKeysAreLabelledByTheLayoutAndAKeyEventIsPolledAsPushed(t *testing.T) {
	mustLoad(t)
	onMainThread(func() {
		if !SetHintWithPriority(HintVideoDriver, "dummy", HintOverride) || !Init(InitVideo) {
			t.Errorf("SDL's video did not start on the dummy driver: %s", GetError())
			return
		}
		defer Quit()
		for scancode, want := range map[Scancode]Keycode{ScancodeA: 'a', ScancodeSemicolon: ';', ScancodeReturn: '\r', ScancodeF1: KeycodeScancodeMask | Keycode(ScancodeF1)} {
			if keycode := GetKeyFromScancode(scancode, KmodNone); keycode != want {
				t.Errorf("scancode %d is keycode %#x, want %#x", scancode, keycode, want)
			}
		}
		if keycode := GetKeyFromScancode(ScancodeA, KmodShift); keycode != 'A' {
			t.Errorf("scancode A with Shift is keycode %#x, want 'A'", keycode)
		}
		var pushed Event
		key := pushed.Keyboard()
		*key = KeyboardEvent{Type: EventKeyDown, WindowID: 7, Scancode: ScancodeW, Key: 'w', Mod: KmodShift | KmodCaps, Down: true, Repeat: true}
		if !PushEvent(&pushed) {
			t.Errorf("PushEvent answered false: %s", GetError())
		}
		found := false
		var polled Event
		for PollEvent(&polled) {
			if polled.Type == EventKeyDown {
				polledKey := *polled.Keyboard()
				polledKey.Timestamp = 0
				found = polledKey == *key
			}
		}
		if !found {
			t.Errorf("the key event pushed, %+v, was not polled back as it was", *key)
		}
		if x, y := GetMouseState(); x != 0 || y != 0 {
			t.Errorf("the dummy driver's mouse is at %v,%v, want 0,0", x, y)
		}
	})
}

// TestFlushEventDropsOneTypeAndClearErrorClears drives the binding through
// SDL's dummy video driver: a hidden window's flags say it is hidden and
// lacks the focus, FlushEvent drops the mouse motion queued and keeps the
// window's event, and ClearError leaves GetError empty after SDL set an
// error.
func TestFlushEventDropsOneTypeAndClearErrorClears(t *testing.T) {
	mustLoad(t)
	onMainThread(func() {
		if !SetHintWithPriority(HintVideoDriver, "dummy", HintOverride) || !Init(InitVideo) {
			t.Errorf("SDL's video did not start on the dummy driver: %s", GetError())
			return
		}
		defer Quit()
		window := CreateWindow("binding test", 64, 48, WindowHidden)
		if window == 0 {
			t.Errorf("CreateWindow answered none: %s", GetError())
			return
		}
		defer DestroyWindow(window)
		if flags := GetWindowFlags(window); flags&WindowHidden == 0 || flags&WindowInputFocus != 0 {
			t.Errorf("the hidden window's flags are %#x, want it hidden without the focus", flags)
		}
		var polled Event
		for PollEvent(&polled) {
		}
		var motion, closeRequest Event
		motion.Type = EventMouseMotion
		closeRequest.Window().Type = EventWindowCloseRequested
		closeRequest.Window().WindowID = GetWindowID(window)
		PushEvent(&motion)
		PushEvent(&closeRequest)
		FlushEvent(EventMouseMotion)
		var types []EventType
		for PollEvent(&polled) {
			types = append(types, polled.Type)
		}
		if len(types) != 1 || types[0] != EventWindowCloseRequested {
			t.Errorf("after the motion was flushed SDL polled %#x, want the close request alone", types)
		}
		if GetWindowID(0) != 0 || GetError() == "" {
			t.Error("SDL set no error for a window of none")
		}
		ClearError()
		if failure := GetError(); failure != "" {
			t.Errorf("GetError answered %q after ClearError, want none", failure)
		}
	})
}

// TestTextInputFollowsItsWindowAndATextEventIsPolledAsPushed drives the
// binding through SDL's dummy video driver: a window's text input is off
// until started and off again once stopped, the area set is the area SDL
// answers, and a text event pushed is polled back with its text.
func TestTextInputFollowsItsWindowAndATextEventIsPolledAsPushed(t *testing.T) {
	mustLoad(t)
	onMainThread(func() {
		if !SetHintWithPriority(HintVideoDriver, "dummy", HintOverride) || !Init(InitVideo) {
			t.Errorf("SDL's video did not start on the dummy driver: %s", GetError())
			return
		}
		defer Quit()
		window := CreateWindow("binding test", 64, 48, WindowHidden)
		if window == 0 {
			t.Errorf("CreateWindow answered none: %s", GetError())
			return
		}
		defer DestroyWindow(window)
		if TextInputActive(window) {
			t.Error("a window's text input is on before it was started")
		}
		if !StartTextInput(window) || !TextInputActive(window) {
			t.Errorf("a window's text input is off after it was started: %s", GetError())
		}
		area := Rect{X: 10, Y: 20, W: 30, H: 40}
		if !SetTextInputArea(window, area, 5) {
			t.Errorf("SetTextInputArea answered false: %s", GetError())
		}
		if got, cursor, ok := GetTextInputArea(window); !ok || got != area || cursor != 5 {
			t.Errorf("the text input area is %+v with its cursor at %d (%v), want %+v at 5", got, cursor, ok, area)
		}
		if !StopTextInput(window) || TextInputActive(window) {
			t.Errorf("a window's text input is on after it was stopped: %s", GetError())
		}

		typed := []byte("é日本\x00")
		var pinner runtime.Pinner
		pinner.Pin(&typed[0])
		defer pinner.Unpin()
		var pushed Event
		textInput := pushed.TextInput()
		textInput.Type, textInput.WindowID, textInput.Text = EventTextInput, GetWindowID(window), &typed[0]
		if !PushEvent(&pushed) {
			t.Errorf("PushEvent answered false: %s", GetError())
		}
		var polledText string
		var polled Event
		for PollEvent(&polled) {
			if polled.Type == EventTextInput && polled.TextInput().WindowID == GetWindowID(window) {
				polledText = string(polled.TextInput().Bytes())
			}
		}
		if polledText != "é日本" {
			t.Errorf("the text pushed was polled back as %q, want %q", polledText, "é日本")
		}
	})
}
