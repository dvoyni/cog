package main

import (
	"fmt"
	"syscall"
	"unsafe"
)

const platformWindowFlags = 0

func registerPlatformSDL(uintptr) {}
func destroyPlatformView(uintptr) {}

type surfaceSourceXlib struct {
	chain   chained
	display uintptr
	window  uint64
}

type surfaceSourceWayland struct {
	chain   chained
	display uintptr
	surface uintptr
}

// surfaceSource picks the wgpu-native source by the driver SDL chose at run
// time: what platform.NativeHandle cannot tell today.
func surfaceSource(w uintptr) (unsafe.Pointer, string) {
	props := SDL_GetWindowProperties(w)
	switch SDL_GetCurrentVideoDriver() {
	case "wayland":
		d := SDL_GetPointerProperty(props, "SDL.window.wayland.display", 0)
		s := SDL_GetPointerProperty(props, "SDL.window.wayland.surface", 0)
		return unsafe.Pointer(&surfaceSourceWayland{chain: chained{sType: 7}, display: d, surface: s}), fmt.Sprintf("wl_display %#x wl_surface %#x", d, s)
	default:
		d := SDL_GetPointerProperty(props, "SDL.window.x11.display", 0)
		x := SDL_GetNumberProperty(props, "SDL.window.x11.window", 0)
		return unsafe.Pointer(&surfaceSourceXlib{chain: chained{sType: 6}, display: d, window: uint64(x)}), fmt.Sprintf("Display %#x Window %#x", d, x)
	}
}

func threadID() int { return syscall.Gettid() }
