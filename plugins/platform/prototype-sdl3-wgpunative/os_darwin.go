package main

import (
	"fmt"
	"syscall"
	"unsafe"

	"github.com/ebitengine/purego"
)

const platformWindowFlags = sdlWindowMetal

var (
	SDL_Metal_CreateView  func(w uintptr) uintptr
	SDL_Metal_GetLayer    func(v uintptr) uintptr
	SDL_Metal_DestroyView func(v uintptr)
	metalViews            = map[uintptr]uintptr{}
)

func registerPlatformSDL(lib uintptr) {
	purego.RegisterLibFunc(&SDL_Metal_CreateView, lib, "SDL_Metal_CreateView")
	purego.RegisterLibFunc(&SDL_Metal_GetLayer, lib, "SDL_Metal_GetLayer")
	purego.RegisterLibFunc(&SDL_Metal_DestroyView, lib, "SDL_Metal_DestroyView")
}

type surfaceSourceMetal struct {
	chain chained
	layer uintptr
}

// The window plugin owns the Metal view, made here and destroyed before the window.
func surfaceSource(w uintptr) (unsafe.Pointer, string) {
	v := SDL_Metal_CreateView(w)
	metalViews[w] = v
	layer := SDL_Metal_GetLayer(v)
	return unsafe.Pointer(&surfaceSourceMetal{chain: chained{sType: 4}, layer: layer}), fmt.Sprintf("SDL_MetalView %#x CAMetalLayer %#x", v, layer)
}

func destroyPlatformView(w uintptr) {
	if v := metalViews[w]; v != 0 {
		SDL_Metal_DestroyView(v)
	}
}

// threadID is thread_selfid, Darwin syscall 372.
func threadID() int { r, _, _ := syscall.RawSyscall(372, 0, 0, 0); return int(r) }
