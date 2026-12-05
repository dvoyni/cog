//go:build windows && amd64

// PROTOTYPE, throwaway: the wgpu-native spike of cog#1180, under the map
// cog#1175. It answers whether wgpu-native's adapter, device and callbacks work
// through purego on Windows amd64 at CGO_ENABLED=0. Not production code; it
// lives only on the branch prototype/wgpu-native-purego.
//
// Run, from the repository root:
//
//	CGO_ENABLED=0 go run ./plugins/gfx/prototype-wgpunative-purego -dll path/to/wgpu_native.dll [-backend dx12|vulkan] [-fallback] [-lose]

package main

import (
	"flag"
	"fmt"
	"os"
	"runtime"
	"syscall"
	"time"
	"unsafe"

	"github.com/ebitengine/purego"
)

// C layouts from webgpu.h at webgpu-headers 673658b, as wgpu-native v29.0.1.1
// ships it. Go lays these out as C does on amd64.

type stringView struct {
	data   uintptr
	length uintptr
}

// callbackInfo is every …CallbackInfo that has a mode: 40 bytes.
type callbackInfo struct {
	nextInChain uintptr
	mode        uint32
	callback    uintptr
	userdata1   uintptr
	userdata2   uintptr
}

type uncapturedErrorCallbackInfo struct {
	nextInChain uintptr
	callback    uintptr
	userdata1   uintptr
	userdata2   uintptr
}

type queueDescriptor struct {
	nextInChain uintptr
	label       stringView
}

type deviceDescriptor struct {
	nextInChain          uintptr
	label                stringView
	requiredFeatureCount uintptr
	requiredFeatures     uintptr
	requiredLimits       uintptr
	defaultQueue         queueDescriptor
	deviceLost           callbackInfo
	uncapturedError      uncapturedErrorCallbackInfo
}

type requestAdapterOptions struct {
	nextInChain          uintptr
	featureLevel         uint32
	powerPreference      uint32
	forceFallbackAdapter uint32
	backendType          uint32
	compatibleSurface    uintptr
}

type adapterInfo struct {
	nextInChain     uintptr
	vendor          stringView
	architecture    stringView
	device          stringView
	description     stringView
	backendType     uint32
	adapterType     uint32
	vendorID        uint32
	deviceID        uint32
	subgroupMinSize uint32
	subgroupMaxSize uint32
}

type bufferDescriptor struct {
	nextInChain      uintptr
	label            stringView
	usage            uint64
	size             uint64
	mappedAtCreation uint32
}

const (
	featureLevelCore        = 2
	callbackModeSpontaneous = 3
	backendD3D12            = 4
	backendVulkan           = 6
	statusSuccess           = 1
	errorFilterValidation   = 1
	bufferUsageMapRead      = 0x1
	bufferUsageCopyDst      = 0x8
	bufferUsageStorage      = 0x80
)

var fns = map[string]*uintptr{}

func proc(name string) *uintptr { p := new(uintptr); fns[name] = p; return p }

var (
	createInstance         = proc("wgpuCreateInstance")
	instanceRequestAdapter = proc("wgpuInstanceRequestAdapter")
	adapterGetInfo         = proc("wgpuAdapterGetInfo")
	adapterInfoFree        = proc("wgpuAdapterInfoFreeMembers")
	adapterRequestDevice   = proc("wgpuAdapterRequestDevice")
	deviceGetQueue         = proc("wgpuDeviceGetQueue")
	deviceCreateBuffer     = proc("wgpuDeviceCreateBuffer")
	bufferRelease          = proc("wgpuBufferRelease")
	devicePushErrorScope   = proc("wgpuDevicePushErrorScope")
	devicePopErrorScope    = proc("wgpuDevicePopErrorScope")
	deviceCreateEncoder    = proc("wgpuDeviceCreateCommandEncoder")
	encoderFinish          = proc("wgpuCommandEncoderFinish")
	encoderRelease         = proc("wgpuCommandEncoderRelease")
	commandBufferRelease   = proc("wgpuCommandBufferRelease")
	queueSubmitForIndex    = proc("wgpuQueueSubmitForIndex")
	queueOnWorkDone        = proc("wgpuQueueOnSubmittedWorkDone")
	devicePoll             = proc("wgpuDevicePoll")
	deviceDestroy          = proc("wgpuDeviceDestroy")
	deviceRelease          = proc("wgpuDeviceRelease")
	queueRelease           = proc("wgpuQueueRelease")
	adapterRelease         = proc("wgpuAdapterRelease")
	instanceRelease        = proc("wgpuInstanceRelease")
	getVersion             = proc("wgpuGetVersion")
)

// call is purego.SyscallN, which on Windows is Go's syscall.SyscallN.
func call(fn *uintptr, args ...uintptr) uintptr {
	r, _, _ := purego.SyscallN(*fn, args...)
	return r
}

// str reads a WGPUStringView that Windows x64 passes into a callback as a
// pointer to a caller-made copy.
func str(view uintptr) string {
	if view == 0 {
		return "<nil view>"
	}
	v := (*stringView)(unsafe.Pointer(view))
	if v.data == 0 {
		return ""
	}
	n := int(v.length)
	if v.length == ^uintptr(0) { // WGPU_STRLEN: null-terminated
		n = 0
		for *(*byte)(unsafe.Add(unsafe.Pointer(v.data), n)) != 0 {
			n++
		}
	}
	return string(unsafe.Slice((*byte)(unsafe.Pointer(v.data)), n))
}

// State the callbacks write, keyed by userdata, never a Go pointer handed to C.
var (
	gotAdapter, gotDevice uintptr
	lostMessages          []string
	errorMessages         []string
	scopeMessages         []string
	newestDone            uint64
	callbackThreads       = map[string]int{}
)

func threadID() int { return int(getCurrentThreadID()) }

var kernel32 = syscall.NewLazyDLL("kernel32.dll")
var procGetCurrentThreadID = kernel32.NewProc("GetCurrentThreadId")

func getCurrentThreadID() uintptr { r, _, _ := procGetCurrentThreadID.Call(); return r }

// One callback per type, made once: Windows callbacks are never freed.
var (
	onAdapter = purego.NewCallback(func(status, adapter, message, ud1, ud2 uintptr) uintptr {
		callbackThreads["requestAdapter"] = threadID()
		if status != statusSuccess {
			fmt.Printf("  adapter request failed: status %d: %s\n", status, str(message))
		}
		gotAdapter = adapter
		return 0
	})
	onDevice = purego.NewCallback(func(status, device, message, ud1, ud2 uintptr) uintptr {
		callbackThreads["requestDevice"] = threadID()
		if status != statusSuccess {
			fmt.Printf("  device request failed: status %d: %s\n", status, str(message))
		}
		gotDevice = device
		return 0
	})
	onLost = purego.NewCallback(func(device, reason, message, ud1, ud2 uintptr) uintptr {
		callbackThreads["deviceLost"] = threadID()
		lostMessages = append(lostMessages, fmt.Sprintf("reason %d: %s", reason, str(message)))
		return 0
	})
	onError = purego.NewCallback(func(device, kind, message, ud1, ud2 uintptr) uintptr {
		callbackThreads["uncapturedError"] = threadID()
		errorMessages = append(errorMessages, fmt.Sprintf("type %d: %s", kind, firstLine(str(message))))
		return 0
	})
	onScope = purego.NewCallback(func(status, kind, message, ud1, ud2 uintptr) uintptr {
		callbackThreads["popErrorScope"] = threadID()
		scopeMessages = append(scopeMessages, fmt.Sprintf("status %d type %d: %s", status, kind, firstLine(str(message))))
		return 0
	})
	onWorkDone = purego.NewCallback(func(status, message, ud1, ud2 uintptr) uintptr {
		callbackThreads["workDone"] = threadID()
		if status != statusSuccess {
			fmt.Printf("  work done status %d: %s\n", status, str(message))
		}
		if uint64(ud1) > newestDone {
			newestDone = uint64(ud1)
		}
		return 0
	})
)

func firstLine(s string) string {
	for i := 0; i < len(s); i++ {
		if s[i] == '\n' {
			return s[:i] + " | " + firstLine(s[i+1:])
		}
	}
	return s
}

func main() {
	dll := flag.String("dll", "wgpu_native.dll", "path to wgpu_native.dll")
	backend := flag.String("backend", "dx12", "dx12 or vulkan")
	fallback := flag.Bool("fallback", false, "force the fallback adapter")
	lose := flag.Bool("lose", false, "destroy the device, then call into it")
	flag.Parse()

	runtime.LockOSThread()
	fmt.Printf("main thread %d, CGO_ENABLED via build: purego on %s/%s\n", threadID(), runtime.GOOS, runtime.GOARCH)

	lib, err := syscall.LoadLibrary(*dll)
	if err != nil {
		fmt.Println("load:", err)
		os.Exit(1)
	}
	for name, p := range fns {
		a, err := syscall.GetProcAddress(lib, name)
		if err != nil {
			fmt.Println("symbol:", name, err)
			os.Exit(1)
		}
		*p = a
	}
	v := call(getVersion)
	fmt.Printf("wgpu-native version 0x%08x\n", v)

	instance := call(createInstance, 0)
	fmt.Printf("instance %#x\n", instance)

	// The adapter.
	opts := requestAdapterOptions{featureLevel: featureLevelCore, backendType: backendD3D12}
	if *backend == "vulkan" {
		opts.backendType = backendVulkan
	}
	if *fallback {
		opts.forceFallbackAdapter = 1
	}
	adapterCB := callbackInfo{mode: callbackModeSpontaneous, callback: onAdapter}
	// A 40-byte struct by value is, on Windows x64, a pointer to a copy.
	call(instanceRequestAdapter, instance, uintptr(unsafe.Pointer(&opts)), uintptr(unsafe.Pointer(&adapterCB)))
	if gotAdapter == 0 {
		fmt.Println("no adapter; the callback had run before the call returned:", callbackThreads["requestAdapter"] != 0)
		os.Exit(1)
	}
	var info adapterInfo
	call(adapterGetInfo, gotAdapter, uintptr(unsafe.Pointer(&info)))
	fmt.Printf("adapter %q (vendor field %q), backend %d, type %d, vendorID %#x deviceID %#x\n",
		str(uintptr(unsafe.Pointer(&info.device))), str(uintptr(unsafe.Pointer(&info.vendor))), info.backendType, info.adapterType, info.vendorID, info.deviceID)
	infoCopy := info
	call(adapterInfoFree, uintptr(unsafe.Pointer(&infoCopy))) // 96 bytes by value: a pointer to a copy

	// The device, its label a Go string pinned for the call.
	label := []byte("spike device")
	var pinner runtime.Pinner
	pinner.Pin(&label[0])
	desc := deviceDescriptor{
		label:           stringView{uintptr(unsafe.Pointer(&label[0])), uintptr(len(label))},
		deviceLost:      callbackInfo{mode: callbackModeSpontaneous, callback: onLost},
		uncapturedError: uncapturedErrorCallbackInfo{callback: onError},
	}
	deviceCB := callbackInfo{mode: callbackModeSpontaneous, callback: onDevice}
	call(adapterRequestDevice, gotAdapter, uintptr(unsafe.Pointer(&desc)), uintptr(unsafe.Pointer(&deviceCB)))
	pinner.Unpin()
	if gotDevice == 0 {
		fmt.Println("no device")
		os.Exit(1)
	}
	device := gotDevice
	queue := call(deviceGetQueue, device)
	fmt.Printf("device %#x queue %#x\n", device, queue)

	// An error to the uncaptured-error callback: MapRead with Storage is invalid.
	bad := bufferDescriptor{usage: bufferUsageMapRead | bufferUsageStorage, size: 256}
	b := call(deviceCreateBuffer, device, uintptr(unsafe.Pointer(&bad)))
	call(bufferRelease, b)
	fmt.Printf("uncaptured errors: %q\n", errorMessages)

	// The same error as a value, through an error scope.
	call(devicePushErrorScope, device, errorFilterValidation)
	b = call(deviceCreateBuffer, device, uintptr(unsafe.Pointer(&bad)))
	call(bufferRelease, b)
	scopeCB := callbackInfo{mode: callbackModeSpontaneous, callback: onScope}
	call(devicePopErrorScope, device, uintptr(unsafe.Pointer(&scopeCB)))
	fmt.Printf("scoped errors (answered before PopErrorScope returned): %q\n", scopeMessages)

	// An empty command buffer, submitted and polled until its index is done.
	submit := func() uint64 {
		enc := call(deviceCreateEncoder, device, 0)
		cmd := call(encoderFinish, enc, 0)
		call(encoderRelease, enc)
		index := uint64(call(queueSubmitForIndex, queue, 1, uintptr(unsafe.Pointer(&cmd))))
		call(commandBufferRelease, cmd)
		done := callbackInfo{mode: callbackModeSpontaneous, callback: onWorkDone, userdata1: uintptr(index)}
		call(queueOnWorkDone, queue, uintptr(unsafe.Pointer(&done)))
		return index
	}
	index := submit()
	polls := 0
	start := time.Now()
	for newestDone < index {
		call(devicePoll, device, 0, 0)
		polls++
		if time.Since(start) > 5*time.Second {
			fmt.Println("timed out waiting for", index)
			os.Exit(1)
		}
	}
	fmt.Printf("submitted index %d, done after %d polls, %v\n", index, polls, time.Since(start))

	// Times per call, against the map's purego and cgo measurements.
	measure := func(name string, n int, f func()) {
		var before, after runtime.MemStats
		runtime.GC()
		runtime.ReadMemStats(&before)
		t := time.Now()
		for i := 0; i < n; i++ {
			f()
		}
		d := time.Since(t)
		runtime.ReadMemStats(&after)
		fmt.Printf("  %-46s %9.0f ns/op  %5.2f allocs/op\n", name, float64(d.Nanoseconds())/float64(n), float64(after.Mallocs-before.Mallocs)/float64(n))
	}
	fmt.Println("timings:")
	measure("wgpuGetVersion (SyscallN, no work)", 1_000_000, func() { call(getVersion) })
	args := make([]uintptr, 3)
	args[0] = device
	measure("wgpuDevicePoll(device, false, NULL)", 200_000, func() { purego.SyscallN(*devicePoll, args...) })
	var getVersionRF func() uint32
	purego.RegisterLibFunc(&getVersionRF, uintptr(lib), "wgpuGetVersion")
	measure("wgpuGetVersion (RegisterLibFunc)", 1_000_000, func() { getVersionRF() })
	measure("encoder, finish, submit, work-done register", 20_000, func() { submit() })
	measure("poll until the newest submit is done", 1, func() {
		for newestDone < uint64(index) {
			call(devicePoll, device, 0, 0)
		}
	})
	index = submit()
	for newestDone < index {
		call(devicePoll, device, 0, 0)
	}
	fmt.Printf("after timings: newest done %d\n", newestDone)

	fmt.Println("callback threads (main is", threadID(), "):", callbackThreads)

	if *lose {
		fmt.Println("destroying the device, then calling into it…")
		call(deviceDestroy, device)
		good := bufferDescriptor{usage: bufferUsageCopyDst, size: 256}
		b = call(deviceCreateBuffer, device, uintptr(unsafe.Pointer(&good)))
		fmt.Printf("  create after destroy: buffer %#x, lost %q, errors %d\n", b, lostMessages, len(errorMessages))
		fmt.Println("  submit after destroy…")
		index = submit()
		fmt.Printf("  submit answered %d; lost %q\n", index, lostMessages)
		fmt.Println("  poll after destroy…")
		call(devicePoll, device, 0, 0)
		fmt.Printf("  poll returned; lost %q\n", lostMessages)
	}

	call(queueRelease, queue)
	call(deviceRelease, device)
	call(adapterRelease, gotAdapter)
	call(instanceRelease, instance)
	fmt.Println("released; lost messages", lostMessages)
}
