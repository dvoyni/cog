// PROTOTYPE, throwaway: the SDL3 and wgpu-native spike of cog#1181, under the
// map cog#1175. Two SDL3 windows, each with a wgpu-native surface, cleared and
// presented every beat from a loop the program owns, one resized, a Windows
// modal resize drawn from SDL's event watch, both closed. purego, no cgo. Not
// production code; it lives only on the branch prototype/sdl3-wgpu-native-windows.
//
//	CGO_ENABLED=0 go run ./plugins/platform/prototype-sdl3-wgpunative -sdl path/to/SDL3 -wgpu path/to/wgpu_native
package main

import (
	"flag"
	"fmt"
	"os"
	"runtime"
	"time"
	"unsafe"

	"github.com/ebitengine/purego"
)

func init() { runtime.LockOSThread() } // main runs on the process's main thread

// ---- SDL3 (release-3.4.22 headers) ----

const (
	sdlInitVideo          = 0x20
	sdlWindowResizable    = 0x20
	sdlWindowHighDensity  = 0x2000
	sdlWindowMetal        = 0x20000000
	sdlEventQuit          = 0x100
	sdlEventWindowShown   = 0x202
	sdlEventWindowExposed = 0x204
	sdlEventWindowResized = 0x206
	sdlEventWindowPixels  = 0x207
	sdlEventWindowClose   = 0x210
	sdlEventWindowOcclude = 0x216
)

var (
	SDL_Init                  func(flags uint32) bool
	SDL_Quit                  func()
	SDL_GetError              func() string
	SDL_GetCurrentVideoDriver func() string
	SDL_CreateWindow          func(title string, w, h int32, flags uint64) uintptr
	SDL_DestroyWindow         func(w uintptr)
	SDL_GetWindowID           func(w uintptr) uint32
	SDL_GetWindowProperties   func(w uintptr) uint32
	SDL_GetPointerProperty    func(props uint32, name string, def uintptr) uintptr
	SDL_GetNumberProperty     func(props uint32, name string, def int64) int64
	SDL_GetWindowSizeInPixels func(w uintptr, wp, hp *int32) bool
	SDL_SetWindowSize         func(w uintptr, x, y int32) bool
	SDL_SetWindowPosition     func(w uintptr, x, y int32) bool
	SDL_PollEvent             func(ev unsafe.Pointer) bool
	SDL_AddEventWatch         func(filter uintptr, userdata uintptr) bool
)

type sdlWindowEvent struct {
	typ       uint32
	reserved  uint32
	timestamp uint64
	windowID  uint32
	data1     int32
	data2     int32
}

// ---- wgpu-native v29.0.1.1 (webgpu.h at 673658b) ----

type stringView struct{ data, length uintptr }

type chained struct {
	next  uintptr
	sType uint32
}

type callbackInfo struct {
	nextInChain uintptr
	mode        uint32
	callback    uintptr
	userdata1   uintptr
	userdata2   uintptr
}

type uncapturedErrorCallbackInfo struct{ nextInChain, callback, userdata1, userdata2 uintptr }

type requestAdapterOptions struct {
	nextInChain          uintptr
	featureLevel         uint32
	powerPreference      uint32
	forceFallbackAdapter uint32
	backendType          uint32
	compatibleSurface    uintptr
}

type deviceDescriptor struct {
	nextInChain          uintptr
	label                stringView
	requiredFeatureCount uintptr
	requiredFeatures     uintptr
	requiredLimits       uintptr
	queueNext            uintptr
	queueLabel           stringView
	deviceLost           callbackInfo
	uncapturedError      uncapturedErrorCallbackInfo
}

type adapterInfo struct {
	nextInChain                                  uintptr
	vendor, architecture, device, description    stringView
	backendType, adapterType, vendorID, deviceID uint32
	subgroupMinSize, subgroupMaxSize             uint32
}

type surfaceDescriptor struct {
	nextInChain uintptr
	label       stringView
}

type surfaceCapabilities struct {
	nextInChain      uintptr
	usages           uint64
	formatCount      uintptr
	formats          uintptr
	presentModeCount uintptr
	presentModes     uintptr
	alphaModeCount   uintptr
	alphaModes       uintptr
}

type surfaceConfiguration struct {
	nextInChain     uintptr
	device          uintptr
	format          uint32
	usage           uint64
	width, height   uint32
	viewFormatCount uintptr
	viewFormats     uintptr
	alphaMode       uint32
	presentMode     uint32
}

type surfaceTexture struct {
	nextInChain uintptr
	texture     uintptr
	status      uint32
}

type color struct{ r, g, b, a float64 }

type colorAttachment struct {
	nextInChain   uintptr
	view          uintptr
	depthSlice    uint32
	resolveTarget uintptr
	loadOp        uint32
	storeOp       uint32
	clearValue    color
}

type renderPassDescriptor struct {
	nextInChain          uintptr
	label                stringView
	colorAttachmentCount uintptr
	colorAttachments     *colorAttachment
	depthStencil         uintptr
	occlusionQuerySet    uintptr
	timestampWrites      uintptr
}

const (
	featureLevelCore    = 2
	callbackSpontaneous = 3
	statusSuccess       = 1
	usageRenderAttach   = 0x10
	presentFifo         = 1
	loadOpClear         = 2
	storeOpStore        = 1
	depthSliceUndefined = 0xFFFFFFFF
	formatBGRA8Unorm    = 0x1B
	formatRGBA8Unorm    = 0x16
)

var (
	wgpuCreateInstance                func(desc uintptr) uintptr
	wgpuInstanceCreateSurface         func(inst uintptr, desc *surfaceDescriptor) uintptr
	wgpuInstanceRequestAdapter        func(inst uintptr, opts *requestAdapterOptions, cb callbackInfo) uint64
	wgpuAdapterGetInfo                func(a uintptr, info *adapterInfo) uint32
	wgpuAdapterRequestDevice          func(a uintptr, desc *deviceDescriptor, cb callbackInfo) uint64
	wgpuDeviceGetQueue                func(d uintptr) uintptr
	wgpuSurfaceGetCapabilities        func(s, a uintptr, caps *surfaceCapabilities) uint32
	wgpuSurfaceConfigure              func(s uintptr, cfg *surfaceConfiguration)
	wgpuSurfaceUnconfigure            func(s uintptr)
	wgpuSurfaceGetCurrentTexture      func(s uintptr, st *surfaceTexture)
	wgpuSurfacePresent                func(s uintptr) uint32
	wgpuSurfaceRelease                func(s uintptr)
	wgpuTextureCreateView             func(t, desc uintptr) uintptr
	wgpuTextureViewRelease            func(v uintptr)
	wgpuTextureRelease                func(t uintptr)
	wgpuDeviceCreateCommandEncoder    func(d, desc uintptr) uintptr
	wgpuCommandEncoderBeginRenderPass func(e uintptr, desc *renderPassDescriptor) uintptr
	wgpuRenderPassEncoderEnd          func(p uintptr)
	wgpuRenderPassEncoderRelease      func(p uintptr)
	wgpuCommandEncoderFinish          func(e, desc uintptr) uintptr
	wgpuCommandEncoderRelease         func(e uintptr)
	wgpuQueueSubmit                   func(q, n uintptr, cmds *uintptr)
	wgpuCommandBufferRelease          func(c uintptr)
	wgpuDevicePoll                    func(d uintptr, wait uint32, index uintptr) uint32
	wgpuQueueRelease                  func(q uintptr)
	wgpuDeviceRelease                 func(d uintptr)
	wgpuAdapterRelease                func(a uintptr)
	wgpuInstanceRelease               func(i uintptr)
)

func register(lib uintptr, fns map[string]any) {
	for name, fn := range fns {
		purego.RegisterLibFunc(fn, lib, name)
	}
}

func viewString(v stringView) string {
	if v.data == 0 {
		return ""
	}
	return string(unsafe.Slice((*byte)(unsafe.Pointer(v.data)), int(v.length)))
}

// ---- the spike ----

type window struct {
	name        string
	handle      uintptr
	id          uint32
	surface     uintptr
	clear       color
	format      uint32
	width       int32
	height      int32
	loopFrames  int
	watchFrames int
	modalFrames int
	statuses    map[uint32]int
	presents    map[uint32]int
	reconfigs   int
	closed      bool
}

var (
	instance, adapter, device, queue uintptr
	windows                          []*window
	inModal                          bool
	watchEvents                      = map[uint32]int{}
	watchThreads                     = map[int]int{}
	errorsSeen                       []string
)

func byID(id uint32) *window {
	for _, w := range windows {
		if w.id == id && !w.closed {
			return w
		}
	}
	return nil
}

func configure(w *window) {
	var pw, ph int32
	SDL_GetWindowSizeInPixels(w.handle, &pw, &ph)
	if pw <= 0 || ph <= 0 {
		return
	}
	w.width, w.height = pw, ph
	cfg := surfaceConfiguration{device: device, format: w.format, usage: usageRenderAttach,
		width: uint32(pw), height: uint32(ph), presentMode: presentFifo}
	wgpuSurfaceConfigure(w.surface, &cfg)
	w.reconfigs++
}

func draw(w *window, from string) {
	if w == nil || w.closed {
		return
	}
	var st surfaceTexture
	wgpuSurfaceGetCurrentTexture(w.surface, &st)
	w.statuses[st.status]++
	if st.status == 4 || st.status == 5 { // Outdated or Lost
		if st.texture != 0 {
			wgpuTextureRelease(st.texture)
		}
		configure(w)
		return
	}
	if st.status != 1 && st.status != 2 {
		return
	}
	view := wgpuTextureCreateView(st.texture, 0)
	enc := wgpuDeviceCreateCommandEncoder(device, 0)
	attachment := &colorAttachment{view: view, depthSlice: depthSliceUndefined, loadOp: loadOpClear, storeOp: storeOpStore, clearValue: w.clear}
	var pin runtime.Pinner
	pin.Pin(attachment)
	pass := wgpuCommandEncoderBeginRenderPass(enc, &renderPassDescriptor{colorAttachmentCount: 1, colorAttachments: attachment})
	pin.Unpin()
	wgpuRenderPassEncoderEnd(pass)
	wgpuRenderPassEncoderRelease(pass)
	cmd := wgpuCommandEncoderFinish(enc, 0)
	wgpuCommandEncoderRelease(enc)
	wgpuQueueSubmit(queue, 1, &cmd)
	wgpuCommandBufferRelease(cmd)
	w.presents[wgpuSurfacePresent(w.surface)]++
	wgpuTextureViewRelease(view)
	wgpuTextureRelease(st.texture)
	switch from {
	case "loop":
		w.loopFrames++
	case "watch":
		w.watchFrames++
		if inModal {
			w.modalFrames++
		}
	}
}

// onWatch is SDL's event watch: it runs inside SDL's pump, and during a Windows
// modal loop or a macOS live resize it is the only code that runs.
var onWatch = purego.NewCallback(func(userdata, event uintptr) uintptr {
	e := (*sdlWindowEvent)(unsafe.Pointer(event))
	watchEvents[e.typ]++
	watchThreads[threadID()]++
	switch e.typ {
	case sdlEventWindowPixels:
		if w := byID(e.windowID); w != nil {
			configure(w)
		}
	case sdlEventWindowExposed:
		draw(byID(e.windowID), "watch")
	}
	return 1
})

var (
	gotAdapter, gotDevice uintptr
	onAdapter             = purego.NewCallback(func(status, a uintptr) uintptr { gotAdapter = a; return 0 })
	onDevice              = purego.NewCallback(func(status, d uintptr) uintptr { gotDevice = d; return 0 })
)

func fail(format string, args ...any) {
	fmt.Printf("FAIL: "+format+"\n", args...)
	os.Exit(1)
}

func main() {
	sdlPath := flag.String("sdl", "", "path to SDL3's shared library")
	wgpuPath := flag.String("wgpu", "", "path to wgpu-native's shared library")
	seconds := flag.Float64("seconds", 10, "how long the run lasts")
	backend := flag.Uint("backend", 0, "WGPUBackendType: 0 any, 4 D3D12, 5 Metal, 6 Vulkan")
	flag.Parse()

	sdl := openLib(*sdlPath)
	register(sdl, map[string]any{
		"SDL_Init": &SDL_Init, "SDL_Quit": &SDL_Quit, "SDL_GetError": &SDL_GetError,
		"SDL_GetCurrentVideoDriver": &SDL_GetCurrentVideoDriver, "SDL_CreateWindow": &SDL_CreateWindow,
		"SDL_DestroyWindow": &SDL_DestroyWindow, "SDL_GetWindowID": &SDL_GetWindowID,
		"SDL_GetWindowProperties": &SDL_GetWindowProperties, "SDL_GetPointerProperty": &SDL_GetPointerProperty,
		"SDL_GetNumberProperty": &SDL_GetNumberProperty, "SDL_GetWindowSizeInPixels": &SDL_GetWindowSizeInPixels,
		"SDL_SetWindowSize": &SDL_SetWindowSize, "SDL_SetWindowPosition": &SDL_SetWindowPosition,
		"SDL_PollEvent": &SDL_PollEvent, "SDL_AddEventWatch": &SDL_AddEventWatch,
	})
	registerPlatformSDL(sdl)
	wgpu := openLib(*wgpuPath)
	register(wgpu, map[string]any{
		"wgpuCreateInstance": &wgpuCreateInstance, "wgpuInstanceCreateSurface": &wgpuInstanceCreateSurface,
		"wgpuInstanceRequestAdapter": &wgpuInstanceRequestAdapter, "wgpuAdapterGetInfo": &wgpuAdapterGetInfo,
		"wgpuAdapterRequestDevice": &wgpuAdapterRequestDevice, "wgpuDeviceGetQueue": &wgpuDeviceGetQueue,
		"wgpuSurfaceGetCapabilities": &wgpuSurfaceGetCapabilities, "wgpuSurfaceConfigure": &wgpuSurfaceConfigure,
		"wgpuSurfaceUnconfigure": &wgpuSurfaceUnconfigure, "wgpuSurfaceGetCurrentTexture": &wgpuSurfaceGetCurrentTexture,
		"wgpuSurfacePresent": &wgpuSurfacePresent, "wgpuSurfaceRelease": &wgpuSurfaceRelease,
		"wgpuTextureCreateView": &wgpuTextureCreateView, "wgpuTextureViewRelease": &wgpuTextureViewRelease,
		"wgpuTextureRelease": &wgpuTextureRelease, "wgpuDeviceCreateCommandEncoder": &wgpuDeviceCreateCommandEncoder,
		"wgpuCommandEncoderBeginRenderPass": &wgpuCommandEncoderBeginRenderPass, "wgpuRenderPassEncoderEnd": &wgpuRenderPassEncoderEnd,
		"wgpuRenderPassEncoderRelease": &wgpuRenderPassEncoderRelease, "wgpuCommandEncoderFinish": &wgpuCommandEncoderFinish,
		"wgpuCommandEncoderRelease": &wgpuCommandEncoderRelease, "wgpuQueueSubmit": &wgpuQueueSubmit,
		"wgpuCommandBufferRelease": &wgpuCommandBufferRelease, "wgpuDevicePoll": &wgpuDevicePoll,
		"wgpuQueueRelease": &wgpuQueueRelease, "wgpuDeviceRelease": &wgpuDeviceRelease,
		"wgpuAdapterRelease": &wgpuAdapterRelease, "wgpuInstanceRelease": &wgpuInstanceRelease,
	})

	mainThread := threadID()
	fmt.Printf("os %s/%s, main thread %d\n", runtime.GOOS, runtime.GOARCH, mainThread)
	if !SDL_Init(sdlInitVideo) {
		fail("SDL_Init: %s", SDL_GetError())
	}
	fmt.Printf("SDL video driver %q\n", SDL_GetCurrentVideoDriver())
	instance = wgpuCreateInstance(0)

	specs := []struct {
		name  string
		x, y  int32
		clear color
	}{
		{"spike A (red)", 100, 120, color{0.85, 0.15, 0.15, 1}},
		{"spike B (blue)", 560, 120, color{0.15, 0.25, 0.85, 1}},
	}
	for _, s := range specs {
		h := SDL_CreateWindow(s.name, 400, 300, sdlWindowResizable|sdlWindowHighDensity|platformWindowFlags)
		if h == 0 {
			fail("SDL_CreateWindow: %s", SDL_GetError())
		}
		SDL_SetWindowPosition(h, s.x, s.y)
		w := &window{name: s.name, handle: h, id: SDL_GetWindowID(h), clear: s.clear, statuses: map[uint32]int{}, presents: map[uint32]int{}}
		var source unsafe.Pointer
		source, desc := surfaceSource(h)
		fmt.Printf("%s: native %s\n", s.name, desc)
		var pin runtime.Pinner
		pin.Pin(source)
		w.surface = wgpuInstanceCreateSurface(instance, &surfaceDescriptor{nextInChain: uintptr(source)})
		pin.Unpin()
		if w.surface == 0 {
			fail("no surface for %s", s.name)
		}
		windows = append(windows, w)
	}

	opts := requestAdapterOptions{featureLevel: featureLevelCore, backendType: uint32(*backend), compatibleSurface: windows[0].surface}
	wgpuInstanceRequestAdapter(instance, &opts, callbackInfo{mode: callbackSpontaneous, callback: onAdapter})
	if gotAdapter == 0 {
		fail("no adapter")
	}
	adapter = gotAdapter
	var info adapterInfo
	wgpuAdapterGetInfo(adapter, &info)
	fmt.Printf("adapter %q, backend %d, type %d\n", viewString(info.device), info.backendType, info.adapterType)
	desc := deviceDescriptor{
		deviceLost:      callbackInfo{mode: callbackSpontaneous, callback: onLost},
		uncapturedError: uncapturedErrorCallbackInfo{callback: onError},
	}
	wgpuAdapterRequestDevice(adapter, &desc, callbackInfo{mode: callbackSpontaneous, callback: onDevice})
	if gotDevice == 0 {
		fail("no device")
	}
	device = gotDevice
	queue = wgpuDeviceGetQueue(device)

	for _, w := range windows {
		var caps surfaceCapabilities
		wgpuSurfaceGetCapabilities(w.surface, adapter, &caps)
		formats := unsafe.Slice((*uint32)(unsafe.Pointer(caps.formats)), int(caps.formatCount))
		modes := unsafe.Slice((*uint32)(unsafe.Pointer(caps.presentModes)), int(caps.presentModeCount))
		alphas := unsafe.Slice((*uint32)(unsafe.Pointer(caps.alphaModes)), int(caps.alphaModeCount))
		w.format = formats[0]
		for _, f := range formats {
			if f == formatBGRA8Unorm {
				w.format = f
				break
			}
			if f == formatRGBA8Unorm {
				w.format = f
			}
		}
		fmt.Printf("%s: formats %#x, present modes %v, alpha modes %v, usages %#x -> format %#x\n", w.name, formats, modes, alphas, caps.usages, w.format)
		configure(w)
	}

	if !SDL_AddEventWatch(onWatch, 0) {
		fail("SDL_AddEventWatch: %s", SDL_GetError())
	}

	var event [128]byte
	start := time.Now()
	resized, modalStarted, beats := false, false, 0
	var holdAt []time.Duration
	quit := false
	for !quit {
		elapsed := time.Since(start)
		for SDL_PollEvent(unsafe.Pointer(&event)) {
			e := (*sdlWindowEvent)(unsafe.Pointer(&event))
			switch e.typ {
			case sdlEventQuit:
				quit = true
			case sdlEventWindowClose:
				if w := byID(e.windowID); w != nil {
					fmt.Printf("%s: close requested\n", w.name)
				}
			case sdlEventWindowOcclude:
				fmt.Printf("window %d occluded\n", e.windowID)
			}
		}
		for _, w := range windows {
			draw(w, "loop")
		}
		beats++
		switch {
		case !resized && elapsed > 4*time.Second:
			resized = true
			fmt.Printf("%.1fs: resizing A to 560x380 with SDL_SetWindowSize\n", elapsed.Seconds())
			SDL_SetWindowSize(windows[0].handle, 560, 380)
		case !modalStarted && elapsed > 5*time.Second:
			modalStarted = true
			startModalResize(windows[1].handle)
		}
		if len(holdAt) == 0 && elapsed > 2*time.Second || len(holdAt) == 1 && elapsed > 8*time.Second {
			holdAt = append(holdAt, elapsed)
			fmt.Printf("%.1fs: HOLD %d (screenshot now)\n", elapsed.Seconds(), len(holdAt))
		}
		if elapsed > time.Duration(*seconds*float64(time.Second)) {
			quit = true
		}
	}
	elapsed := time.Since(start)

	fmt.Printf("ran %.1fs, %d beats of the loop\n", elapsed.Seconds(), beats)
	for _, w := range windows {
		fmt.Printf("%s: %dx%d px, frames from the loop %d, from the watch %d (%d during the modal loop), reconfigured %d, acquire statuses %v, present statuses %v\n",
			w.name, w.width, w.height, w.loopFrames, w.watchFrames, w.modalFrames, w.reconfigs, w.statuses, w.presents)
	}
	fmt.Printf("watch saw events %v on threads %v (main %d)\n", hexKeys(watchEvents), watchThreads, mainThread)
	fmt.Printf("errors %q\n", errorsSeen)
	reportModal()

	for _, w := range windows {
		wgpuSurfaceUnconfigure(w.surface)
		wgpuSurfaceRelease(w.surface)
		w.closed = true
		destroyPlatformView(w.handle)
		SDL_DestroyWindow(w.handle)
	}
	wgpuQueueRelease(queue)
	wgpuDeviceRelease(device)
	wgpuAdapterRelease(adapter)
	wgpuInstanceRelease(instance)
	SDL_Quit()
	fmt.Println("closed both windows and quit cleanly")
}

func hexKeys(m map[uint32]int) map[string]int {
	out := map[string]int{}
	for k, v := range m {
		out[fmt.Sprintf("%#x", k)] = v
	}
	return out
}
