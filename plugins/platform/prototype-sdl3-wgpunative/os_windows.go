package main

import (
	"fmt"
	"os"
	"syscall"
	"time"
	"unsafe"

	"github.com/ebitengine/purego"
)

const platformWindowFlags = 0

var (
	kernel32    = syscall.NewLazyDLL("kernel32.dll")
	user32      = syscall.NewLazyDLL("user32.dll")
	getThreadID = kernel32.NewProc("GetCurrentThreadId")
	postMessage = user32.NewProc("PostMessageW")
)

func threadID() int { r, _, _ := getThreadID.Call(); return int(r) }

func openLib(path string) uintptr {
	h, err := syscall.LoadLibrary(path)
	if err != nil {
		fail("load %s: %v", path, err)
	}
	return uintptr(h)
}

func registerPlatformSDL(uintptr) {}
func destroyPlatformView(uintptr) {}

type surfaceSourceHWND struct {
	chain     chained
	hinstance uintptr
	hwnd      uintptr
}

func surfaceSource(w uintptr) (unsafe.Pointer, string) {
	props := SDL_GetWindowProperties(w)
	hwnd := SDL_GetPointerProperty(props, "SDL.window.win32.hwnd", 0)
	inst := SDL_GetPointerProperty(props, "SDL.window.win32.instance", 0)
	modalHWND[w] = hwnd
	return unsafe.Pointer(&surfaceSourceHWND{chain: chained{sType: 5}, hinstance: inst, hwnd: hwnd}), fmt.Sprintf("HWND %#x HINSTANCE %#x", hwnd, inst)
}

// Error messages: Windows x64 passes the 16-byte WGPUStringView as a pointer to a copy.
var (
	onLost = purego.NewCallback(func(device, reason, message uintptr) uintptr {
		errorsSeen = append(errorsSeen, fmt.Sprintf("lost %d: %s", reason, viewString(*(*stringView)(unsafe.Pointer(message)))))
		return 0
	})
	onError = purego.NewCallback(func(device, typ, message uintptr) uintptr {
		errorsSeen = append(errorsSeen, fmt.Sprintf("error %d: %s", typ, viewString(*(*stringView)(unsafe.Pointer(message)))))
		return 0
	})
)

// A Windows modal resize, driven from another thread with posted messages: the
// keyboard form of the system menu's Size command, then arrows, then Enter.
// DefWindowProc runs its own message loop until Enter, inside SDL's pump.
var (
	modalHWND            = map[uintptr]uintptr{}
	modalStart, modalEnd time.Time
	modalPosted          int
)

func startModalResize(w uintptr) {
	hwnd := modalHWND[w]
	fmt.Printf("starting a modal resize of B (keyboard sizing posted from another thread)\n")
	const (
		wmSysCommand = 0x0112
		scSize       = 0xF000
		wmKeyDown    = 0x0100
		wmKeyUp      = 0x0101
		vkRight      = 0x27
		vkDown       = 0x28
		vkReturn     = 0x0D
	)
	post := func(msg, w, l uintptr) { postMessage.Call(hwnd, msg, w, l); modalPosted++ }
	inModal = true
	modalStart = time.Now()
	post(wmSysCommand, scSize, 0)
	go func() {
		time.Sleep(300 * time.Millisecond)
		for i := 0; i < 30; i++ {
			key := uintptr(vkRight)
			if i%2 == 1 {
				key = vkDown
			}
			post(wmKeyDown, key, 1)
			post(wmKeyUp, key, 1|3<<30)
			time.Sleep(60 * time.Millisecond)
		}
		post(wmKeyDown, vkReturn, 1)
		post(wmKeyUp, vkReturn, 1|3<<30)
		time.Sleep(50 * time.Millisecond)
		modalEnd = time.Now()
		inModal = false
	}()
}

func reportModal() {
	if !modalStart.IsZero() {
		fmt.Printf("modal resize: %d messages posted over %.1fs\n", modalPosted, modalEnd.Sub(modalStart).Seconds())
	}
}

var _ = os.Exit
