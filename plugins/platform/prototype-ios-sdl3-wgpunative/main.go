//go:build ios

// PROTOTYPE, throwaway: the iOS spike of cog#1182, under the map cog#1175. A Go
// c-archive whose export SDL_RunApp calls as the app's main: one SDL3 window
// with a Metal view, a wgpu-native surface on its CAMetalLayer, cleared to a
// colour that changes each second and presented every beat of a loop the
// program owns, with SDL_PollEvent pumping. Every SDL3 and wgpu-native call
// goes through purego, its symbols found with Dlsym(RTLD_DEFAULT, …) in the
// process: SDL3.framework is linked into the app, libwgpu_native.a into its
// executable. cgo is here only for the export and pthread's thread ids. Not
// production code; it lives only on the branch prototype/ios-sdl3-wgpu-native.
// Build with build.sh.
package main

/*
#include <pthread.h>
#include <stdint.h>
static uint64_t spike_thread_id(void) { uint64_t t = 0; pthread_threadid_np(NULL, &t); return t; }
static int spike_is_main(void) { return pthread_main_np(); }
*/
import "C"

import (
	"fmt"
	"os"
	"runtime"
	"sort"
	"strings"
	"time"
	"unsafe"

	"github.com/ebitengine/purego"
)

func main() {} // a c-archive's main.main never runs

// ---- SDL3 (release-3.4.22 headers) ----

const (
	sdlInitVideo         = 0x20
	sdlWindowHighDensity = 0x2000
	sdlWindowMetal       = 0x20000000

	sdlEventQuit                = 0x100
	sdlEventTerminating         = 0x101
	sdlEventLowMemory           = 0x102
	sdlEventWillEnterBackground = 0x103
	sdlEventDidEnterBackground  = 0x104
	sdlEventWillEnterForeground = 0x105
	sdlEventDidEnterForeground  = 0x106
	sdlEventWindowPixels        = 0x207
)

var eventNames = map[uint32]string{
	sdlEventQuit: "QUIT", sdlEventTerminating: "TERMINATING", sdlEventLowMemory: "LOW_MEMORY",
	sdlEventWillEnterBackground: "WILL_ENTER_BACKGROUND", sdlEventDidEnterBackground: "DID_ENTER_BACKGROUND",
	sdlEventWillEnterForeground: "WILL_ENTER_FOREGROUND", sdlEventDidEnterForeground: "DID_ENTER_FOREGROUND",
	0x202: "WINDOW_SHOWN", 0x203: "WINDOW_HIDDEN", 0x204: "WINDOW_EXPOSED", 0x205: "WINDOW_MOVED",
	0x206: "WINDOW_RESIZED", 0x207: "WINDOW_PIXEL_SIZE_CHANGED", 0x208: "WINDOW_METAL_VIEW_RESIZED",
	0x209: "WINDOW_MINIMIZED", 0x20A: "WINDOW_MAXIMIZED", 0x20B: "WINDOW_RESTORED", 0x20C: "WINDOW_MOUSE_ENTER",
	0x20D: "WINDOW_MOUSE_LEAVE", 0x20E: "WINDOW_FOCUS_GAINED", 0x20F: "WINDOW_FOCUS_LOST",
	0x210: "WINDOW_CLOSE_REQUESTED", 0x211: "WINDOW_HIT_TEST", 0x212: "WINDOW_ICCPROF_CHANGED",
	0x213: "WINDOW_DISPLAY_CHANGED", 0x214: "WINDOW_DISPLAY_SCALE_CHANGED", 0x215: "WINDOW_SAFE_AREA_CHANGED",
	0x216: "WINDOW_OCCLUDED", 0x217: "WINDOW_ENTER_FULLSCREEN", 0x218: "WINDOW_LEAVE_FULLSCREEN",
	0x219: "WINDOW_DESTROYED", 0x21A: "WINDOW_HDR_STATE_CHANGED",
}

func eventName(t uint32) string {
	if n, ok := eventNames[t]; ok {
		return n
	}
	return fmt.Sprintf("%#x", t)
}

var (
	SDL_Init                  func(flags uint32) bool
	SDL_GetError              func() string
	SDL_GetVersion            func() int32
	SDL_GetCurrentVideoDriver func() string
	SDL_CreateWindow          func(title string, w, h int32, flags uint64) uintptr
	SDL_GetWindowID           func(w uintptr) uint32
	SDL_GetWindowSizeInPixels func(w uintptr, wp, hp *int32) bool
	SDL_GetWindowSize         func(w uintptr, wp, hp *int32) bool
	SDL_PollEvent             func(ev unsafe.Pointer) bool
	SDL_AddEventWatch         func(filter uintptr, userdata uintptr) bool
	SDL_Metal_CreateView      func(w uintptr) uintptr
	SDL_Metal_GetLayer        func(v uintptr) uintptr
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

type surfaceSourceMetal struct {
	chain chained
	layer uintptr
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
	usageRenderAttach   = 0x10
	presentFifo         = 1
	loadOpClear         = 2
	storeOpStore        = 1
	depthSliceUndefined = 0xFFFFFFFF
	formatBGRA8Unorm    = 0x1B
	formatRGBA8Unorm    = 0x16
	sTypeMetalLayer     = 4
	userdataMagic1      = 0xC0FFEE01
	userdataMagic2      = 0xC0FFEE02
)

var (
	wgpuGetVersion                     func() uint32
	wgpuCreateInstance                 func(desc uintptr) uintptr
	wgpuInstanceCreateSurface          func(inst uintptr, desc *surfaceDescriptor) uintptr
	wgpuInstanceRequestAdapter         func(inst uintptr, opts *requestAdapterOptions, cb callbackInfo) uint64
	wgpuAdapterGetInfo                 func(a uintptr, info *adapterInfo) uint32
	wgpuAdapterInfoFreeMembers         func(info adapterInfo)
	wgpuAdapterRequestDevice           func(a uintptr, desc *deviceDescriptor, cb callbackInfo) uint64
	wgpuDeviceGetQueue                 func(d uintptr) uintptr
	wgpuSurfaceGetCapabilities         func(s, a uintptr, caps *surfaceCapabilities) uint32
	wgpuSurfaceCapabilitiesFreeMembers func(caps surfaceCapabilities)
	wgpuSurfaceConfigure               func(s uintptr, cfg *surfaceConfiguration)
	wgpuSurfaceGetCurrentTexture       func(s uintptr, st *surfaceTexture)
	wgpuSurfacePresent                 func(s uintptr) uint32
	wgpuTextureCreateView              func(t, desc uintptr) uintptr
	wgpuTextureViewRelease             func(v uintptr)
	wgpuTextureRelease                 func(t uintptr)
	wgpuDeviceCreateCommandEncoder     func(d, desc uintptr) uintptr
	wgpuCommandEncoderBeginRenderPass  func(e uintptr, desc *renderPassDescriptor) uintptr
	wgpuRenderPassEncoderEnd           func(p uintptr)
	wgpuRenderPassEncoderRelease       func(p uintptr)
	wgpuCommandEncoderFinish           func(e, desc uintptr) uintptr
	wgpuCommandEncoderRelease          func(e uintptr)
	wgpuQueueSubmit                    func(q, n uintptr, cmds *uintptr)
	wgpuCommandBufferRelease           func(c uintptr)
)

// bind finds every symbol in the process with Dlsym(RTLD_DEFAULT, …) and
// registers it, reporting each one Dlsym cannot find before giving up.
func bind(what string, fns map[string]any) {
	var missing []string
	names := make([]string, 0, len(fns))
	for n := range fns {
		names = append(names, n)
	}
	sort.Strings(names)
	for _, name := range names {
		sym, err := purego.Dlsym(purego.RTLD_DEFAULT, name)
		if err != nil {
			missing = append(missing, fmt.Sprintf("%s: %v", name, err))
			continue
		}
		purego.RegisterFunc(fns[name], sym)
	}
	if len(missing) > 0 {
		fail("%s: Dlsym(RTLD_DEFAULT) found %d of %d symbols; missing:\n  %s", what, len(fns)-len(missing), len(fns), strings.Join(missing, "\n  "))
	}
	logf("%s: Dlsym(RTLD_DEFAULT) found all %d symbols", what, len(fns))
}

func viewString(v stringView) string {
	if v.data == 0 {
		return ""
	}
	return string(unsafe.Slice((*byte)(unsafe.Pointer(v.data)), int(v.length)))
}

// ---- the spike ----

var (
	start                            = time.Now()
	mainThread                       uint64
	instance, adapter, device, queue uintptr
	window, surface                  uintptr
	format                           uint32
	width, height                    int32
	reconfigs                        int
	keepDrawing                      = os.Getenv("SPIKE_KEEP_DRAWING") == "1"
	paused                           bool // between WILL_ENTER_BACKGROUND and DID_ENTER_FOREGROUND
	errorsSeen                       []string

	// counts for the current second, logged and reset once a second
	secBeats, secFrames int
	secAcquire          = map[uint32]int{}
	secPresent          = map[uint32]int{}
	// totals
	totalBeats, totalFrames int
	totalAcquire            = map[uint32]int{}
	totalPresent            = map[uint32]int{}
	watchThreads            = map[uint64]int{}
)

var palette = []struct {
	name string
	c    color
}{
	{"red", color{0.85, 0.15, 0.15, 1}},
	{"green", color{0.15, 0.75, 0.25, 1}},
	{"blue", color{0.15, 0.25, 0.85, 1}},
	{"yellow", color{0.9, 0.8, 0.1, 1}},
	{"magenta", color{0.8, 0.2, 0.75, 1}},
	{"cyan", color{0.1, 0.75, 0.8, 1}},
}

func threadID() uint64 { return uint64(C.spike_thread_id()) }

func logf(format string, args ...any) {
	fmt.Printf("[spike %7.3fs] "+format+"\n", append([]any{time.Since(start).Seconds()}, args...)...)
}

func fail(format string, args ...any) {
	logf("FAIL: "+format, args...)
	os.Exit(1)
}

func configure() {
	var pw, ph int32
	SDL_GetWindowSizeInPixels(window, &pw, &ph)
	if pw <= 0 || ph <= 0 {
		return
	}
	width, height = pw, ph
	cfg := surfaceConfiguration{device: device, format: format, usage: usageRenderAttach,
		width: uint32(pw), height: uint32(ph), presentMode: presentFifo}
	wgpuSurfaceConfigure(surface, &cfg)
	reconfigs++
	logf("surface configured %dx%d px, format %#x, Fifo (configure #%d)", pw, ph, format, reconfigs)
}

func draw(clear color) {
	var st surfaceTexture
	wgpuSurfaceGetCurrentTexture(surface, &st)
	secAcquire[st.status]++
	totalAcquire[st.status]++
	if st.status == 4 || st.status == 5 { // Outdated or Lost
		if st.texture != 0 {
			wgpuTextureRelease(st.texture)
		}
		configure()
		return
	}
	if st.status != 1 && st.status != 2 { // neither SuccessOptimal nor SuboptimalOptimal
		return
	}
	view := wgpuTextureCreateView(st.texture, 0)
	enc := wgpuDeviceCreateCommandEncoder(device, 0)
	attachment := &colorAttachment{view: view, depthSlice: depthSliceUndefined, loadOp: loadOpClear, storeOp: storeOpStore, clearValue: clear}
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
	p := wgpuSurfacePresent(surface)
	secPresent[p]++
	totalPresent[p]++
	wgpuTextureViewRelease(view)
	wgpuTextureRelease(st.texture)
	secFrames++
	totalFrames++
}

// onWatch is SDL's event watch. The application lifecycle events reach only a
// watch or the filter, never SDL_PollEvent.
var onWatch = purego.NewCallback(func(userdata, event uintptr) uintptr {
	e := (*sdlWindowEvent)(unsafe.Pointer(event))
	t := threadID()
	watchThreads[t]++
	switch {
	case e.typ >= sdlEventTerminating && e.typ <= sdlEventDidEnterForeground:
		logf("WATCH lifecycle %s, event timestamp %d ns, on thread %d (main thread %d, pthread_main_np %d)", eventName(e.typ), e.timestamp, t, mainThread, int(C.spike_is_main()))
		switch e.typ {
		case sdlEventWillEnterBackground:
			if !keepDrawing {
				paused = true
				logf("WATCH paused drawing")
			}
		case sdlEventDidEnterForeground:
			if paused {
				paused = false
				logf("WATCH resumed drawing")
			}
		}
	case e.typ == sdlEventWindowPixels:
		logf("WATCH %s %dx%d on thread %d", eventName(e.typ), e.data1, e.data2, t)
		configure()
	case e.typ >= 0x200 && e.typ < 0x300:
		logf("WATCH %s on thread %d", eventName(e.typ), t)
	}
	return 1
})

var (
	gotAdapter, gotDevice uintptr
	adapterCallbackSeen   string
	// The adapter callback takes the WGPUStringView message by value, as a
	// struct: purego's struct arguments in callbacks. The two userdata words
	// after it show whether the struct took the right registers.
	onAdapter = purego.NewCallback(func(status uint32, a uintptr, message stringView, ud1, ud2 uintptr) {
		gotAdapter = a
		adapterCallbackSeen = fmt.Sprintf("status %d, message %q, userdata %#x %#x (want %#x %#x), thread %d",
			status, viewString(message), ud1, ud2, userdataMagic1, userdataMagic2, threadID())
	})
	onDevice = purego.NewCallback(func(status uint32, d uintptr, message stringView, ud1, ud2 uintptr) {
		gotDevice = d
		logf("device callback: status %d, message %q, userdata %#x %#x", status, viewString(message), ud1, ud2)
	})
	onLost = purego.NewCallback(func(device uintptr, reason uint32, message stringView, ud1, ud2 uintptr) {
		errorsSeen = append(errorsSeen, fmt.Sprintf("lost %d: %s", reason, viewString(message)))
		logf("DEVICE LOST %d: %s", reason, viewString(message))
	})
	onError = purego.NewCallback(func(device uintptr, typ uint32, message stringView, ud1, ud2 uintptr) {
		errorsSeen = append(errorsSeen, fmt.Sprintf("error %d: %s", typ, viewString(message)))
		logf("UNCAPTURED ERROR %d: %s", typ, viewString(message))
	})
)

// SpikeMain is the function the C main hands SDL_RunApp. SDL calls it on the
// main thread from postFinishLaunch, once UIKit has launched.
//
//export SpikeMain
func SpikeMain(argc C.int, argv **C.char) C.int {
	runtime.LockOSThread()
	mainThread = threadID()
	logf("SpikeMain: %s/%s, %s, thread %d, pthread_main_np %d, argc %d, keep drawing in background %v",
		runtime.GOOS, runtime.GOARCH, runtime.Version(), mainThread, int(C.spike_is_main()), int(argc), keepDrawing)

	bind("SDL3", map[string]any{
		"SDL_Init": &SDL_Init, "SDL_GetError": &SDL_GetError, "SDL_GetVersion": &SDL_GetVersion,
		"SDL_GetCurrentVideoDriver": &SDL_GetCurrentVideoDriver, "SDL_CreateWindow": &SDL_CreateWindow,
		"SDL_GetWindowID": &SDL_GetWindowID, "SDL_GetWindowSizeInPixels": &SDL_GetWindowSizeInPixels,
		"SDL_GetWindowSize": &SDL_GetWindowSize, "SDL_PollEvent": &SDL_PollEvent,
		"SDL_AddEventWatch": &SDL_AddEventWatch, "SDL_Metal_CreateView": &SDL_Metal_CreateView,
		"SDL_Metal_GetLayer": &SDL_Metal_GetLayer,
	})
	bind("wgpu-native", map[string]any{
		"wgpuGetVersion": &wgpuGetVersion, "wgpuCreateInstance": &wgpuCreateInstance,
		"wgpuInstanceCreateSurface": &wgpuInstanceCreateSurface, "wgpuInstanceRequestAdapter": &wgpuInstanceRequestAdapter,
		"wgpuAdapterGetInfo": &wgpuAdapterGetInfo, "wgpuAdapterInfoFreeMembers": &wgpuAdapterInfoFreeMembers,
		"wgpuAdapterRequestDevice": &wgpuAdapterRequestDevice, "wgpuDeviceGetQueue": &wgpuDeviceGetQueue,
		"wgpuSurfaceGetCapabilities": &wgpuSurfaceGetCapabilities, "wgpuSurfaceCapabilitiesFreeMembers": &wgpuSurfaceCapabilitiesFreeMembers,
		"wgpuSurfaceConfigure": &wgpuSurfaceConfigure, "wgpuSurfaceGetCurrentTexture": &wgpuSurfaceGetCurrentTexture,
		"wgpuSurfacePresent": &wgpuSurfacePresent, "wgpuTextureCreateView": &wgpuTextureCreateView,
		"wgpuTextureViewRelease": &wgpuTextureViewRelease, "wgpuTextureRelease": &wgpuTextureRelease,
		"wgpuDeviceCreateCommandEncoder": &wgpuDeviceCreateCommandEncoder, "wgpuCommandEncoderBeginRenderPass": &wgpuCommandEncoderBeginRenderPass,
		"wgpuRenderPassEncoderEnd": &wgpuRenderPassEncoderEnd, "wgpuRenderPassEncoderRelease": &wgpuRenderPassEncoderRelease,
		"wgpuCommandEncoderFinish": &wgpuCommandEncoderFinish, "wgpuCommandEncoderRelease": &wgpuCommandEncoderRelease,
		"wgpuQueueSubmit": &wgpuQueueSubmit, "wgpuCommandBufferRelease": &wgpuCommandBufferRelease,
	})
	v := SDL_GetVersion()
	wv := wgpuGetVersion()
	logf("SDL %d.%d.%d, wgpu-native %d.%d.%d.%d", v/1000000, v/1000%1000, v%1000, wv>>24, wv>>16&0xff, wv>>8&0xff, wv&0xff)

	if !SDL_Init(sdlInitVideo) {
		fail("SDL_Init: %s", SDL_GetError())
	}
	if !SDL_AddEventWatch(onWatch, 0) {
		fail("SDL_AddEventWatch: %s", SDL_GetError())
	}
	logf("SDL video driver %q", SDL_GetCurrentVideoDriver())
	window = SDL_CreateWindow("cog iOS spike", 0, 0, sdlWindowMetal|sdlWindowHighDensity)
	if window == 0 {
		fail("SDL_CreateWindow: %s", SDL_GetError())
	}
	var ww, wh, pw, ph int32
	SDL_GetWindowSize(window, &ww, &wh)
	SDL_GetWindowSizeInPixels(window, &pw, &ph)
	view := SDL_Metal_CreateView(window)
	layer := SDL_Metal_GetLayer(view)
	logf("window %#x: %dx%d points, %dx%d px; SDL_MetalView %#x, CAMetalLayer %#x", window, ww, wh, pw, ph, view, layer)
	if layer == 0 {
		fail("no CAMetalLayer: %s", SDL_GetError())
	}

	instance = wgpuCreateInstance(0)
	source := &surfaceSourceMetal{chain: chained{sType: sTypeMetalLayer}, layer: layer}
	var pin runtime.Pinner
	pin.Pin(source)
	surface = wgpuInstanceCreateSurface(instance, &surfaceDescriptor{nextInChain: uintptr(unsafe.Pointer(source))})
	pin.Unpin()
	if surface == 0 {
		fail("wgpuInstanceCreateSurface returned no surface")
	}

	opts := requestAdapterOptions{featureLevel: featureLevelCore, compatibleSurface: surface}
	wgpuInstanceRequestAdapter(instance, &opts, callbackInfo{mode: callbackSpontaneous, callback: onAdapter, userdata1: userdataMagic1, userdata2: userdataMagic2})
	logf("adapter callback: %s", adapterCallbackSeen)
	if gotAdapter == 0 {
		fail("no adapter")
	}
	adapter = gotAdapter
	var info adapterInfo
	wgpuAdapterGetInfo(adapter, &info)
	logf("adapter %q, vendor %q, architecture %q, description %q, backend %d (5 = Metal), type %d (1 discrete, 2 integrated, 3 CPU)",
		viewString(info.device), viewString(info.vendor), viewString(info.architecture), viewString(info.description), info.backendType, info.adapterType)
	wgpuAdapterInfoFreeMembers(info) // 96-byte struct by value
	desc := deviceDescriptor{
		deviceLost:      callbackInfo{mode: callbackSpontaneous, callback: onLost},
		uncapturedError: uncapturedErrorCallbackInfo{callback: onError},
	}
	wgpuAdapterRequestDevice(adapter, &desc, callbackInfo{mode: callbackSpontaneous, callback: onDevice, userdata1: userdataMagic1, userdata2: userdataMagic2})
	if gotDevice == 0 {
		fail("no device")
	}
	device = gotDevice
	queue = wgpuDeviceGetQueue(device)

	var caps surfaceCapabilities
	wgpuSurfaceGetCapabilities(surface, adapter, &caps)
	formats := append([]uint32(nil), unsafe.Slice((*uint32)(unsafe.Pointer(caps.formats)), int(caps.formatCount))...)
	modes := append([]uint32(nil), unsafe.Slice((*uint32)(unsafe.Pointer(caps.presentModes)), int(caps.presentModeCount))...)
	alphas := append([]uint32(nil), unsafe.Slice((*uint32)(unsafe.Pointer(caps.alphaModes)), int(caps.alphaModeCount))...)
	wgpuSurfaceCapabilitiesFreeMembers(caps) // 64-byte struct by value
	format = formats[0]
	for _, f := range formats {
		if f == formatBGRA8Unorm {
			format = f
			break
		}
		if f == formatRGBA8Unorm {
			format = f
		}
	}
	logf("surface formats %#x, present modes %v (1 Fifo, 2 FifoRelaxed, 3 Immediate, 4 Mailbox), alpha modes %v (1 Opaque, 2 Premultiplied, 3 Unpremultiplied, 4 Inherit), usages %#x -> format %#x",
		formats, modes, alphas, caps.usages, format)
	configure()

	var event [128]byte
	lastLog := time.Now()
	for {
		for SDL_PollEvent(unsafe.Pointer(&event)) {
			e := (*sdlWindowEvent)(unsafe.Pointer(&event))
			switch {
			case e.typ == sdlEventQuit:
				logf("POLL QUIT")
			case e.typ >= 0x200 && e.typ < 0x300, e.typ < 0x200:
				logf("POLL %s", eventName(e.typ))
			}
		}
		elapsed := time.Since(start)
		if paused {
			time.Sleep(16 * time.Millisecond)
		} else {
			draw(palette[int(elapsed.Seconds())%len(palette)].c)
		}
		secBeats++
		totalBeats++
		if time.Since(lastLog) >= time.Second {
			lastLog = time.Now()
			logf("second: %d beats, %d frames, colour %s, paused %v, acquire %v, present %v | totals: %d beats, %d frames, acquire %v, present %v, watch threads %v, errors %q",
				secBeats, secFrames, palette[int(elapsed.Seconds())%len(palette)].name, paused, secAcquire, secPresent,
				totalBeats, totalFrames, totalAcquire, totalPresent, watchThreads, errorsSeen)
			secBeats, secFrames = 0, 0
			clear(secAcquire)
			clear(secPresent)
		}
	}
}
