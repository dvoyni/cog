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
