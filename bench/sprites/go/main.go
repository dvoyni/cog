// The proof's benchmark from Go through cgo: the driver bench.c is from C, offscreen, one frame at a time, printing the
// same rows. zig build bench-sprites builds this folder beside cog's headers in include/ and the static library in
// lib/, the world's or v0.1.0's, the latter with the tag nodes. Every call into cog an update makes is counted, as each
// crossing of cgo's border costs.
package main

/*
#cgo CFLAGS: -I${SRCDIR}/include
#cgo LDFLAGS: ${SRCDIR}/lib/libcog.a -lm
#cgo linux LDFLAGS: -lgcc_s -lpthread -ldl
#cgo darwin LDFLAGS: -framework Metal -framework QuartzCore -framework Foundation -framework CoreAudio -framework AudioToolbox -framework AppKit -framework CoreVideo -framework IOKit -framework CoreGraphics -framework Carbon -framework GameController -framework CoreHaptics
#include <cog.h>
#if __has_include(<cog_test.h>)
#include <cog_test.h>
#endif
#include <stdlib.h>
#include <string.h>
#if defined(COG_CORE_API)
// This tree's core, platform and gfx are apis, got right after the composition, whose functions cgo cannot call
// through their pointers, so each goes through a trampoline; v0.1.0's names them flat.
static const cog_core_api *core_api;
static const cog_platform_api *platform_api;
static const cog_gfx_api *gfx_api;
static void benchCompose(void) {
	cog_plugin_register_builtins();
	cog_decoder_register_builtins();
	core_api = cog_core_api_get();
	platform_api = cog_platform_api_get();
	gfx_api = cog_gfx_api_get();
}
static cog_resource benchNewResourceId(void) { return core_api->new_resource_id(); }
static void benchOnUpdate(cog_update_fn fn) { platform_api->on_update(fn, NULL); }
static void benchSetUpdateRate(float rate) { platform_api->set_update_rate(rate, 0); }
static bool benchStep(void) { return platform_api->test_step(); }
static cog_gfx_atlas benchAtlasCreate(cog_resource res, const cog_gfx_atlas_desc *desc) {
	return gfx_api->atlas_create(res, desc);
}
static cog_gfx_sprite benchAtlasInsert(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size) {
	return gfx_api->atlas_insert(res, atlas, pixels, size, NULL);
}
#else
static void benchCompose(void) {}
static cog_resource benchNewResourceId(void) { return cog_new_resource_id(); }
static void benchOnUpdate(cog_update_fn fn) { cog_on_update(fn, NULL); }
static void benchSetUpdateRate(float rate) { cog_set_update_rate(rate, 0); }
static bool benchStep(void) { return cog_test_step(); }
static cog_gfx_atlas benchAtlasCreate(cog_resource res, const cog_gfx_atlas_desc *desc) {
	return cog_gfx_atlas_create(res, desc);
}
static cog_gfx_sprite benchAtlasInsert(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size) {
	return cog_gfx_atlas_insert(res, atlas, pixels, size, NULL);
}
#endif
extern int benchBody(void *payload);
extern void benchUpdate(void *payload);
*/
import "C"

import (
	"fmt"
	"math"
	"os"
	"runtime"
	"time"
	"unsafe"
)

// The scenario's sizes, as bench.h has them.
const (
	viewWidth, viewHeight = 400, 225
	side, top             = viewWidth/2 - 4, viewHeight/2 - 4
	waves, waveUpdates    = 4, 30
	rate                  = 60
	frames                = 8 * waveUpdates
)

var (
	calls uint32 // into cog at this update so far
	spark C.cog_gfx_sprite
	state uint32 = 1569
)

// randomBetween is bench.h's xorshift32.
func randomBetween(min, max float32) float32 {
	state ^= state << 13
	state ^= state >> 17
	state ^= state << 5
	return min + (max-min)*float32(state>>8)/float32(1<<24)
}

func burst() (speed, cos, sin float32) {
	angle, speed := randomBetween(0, 6.2831853), randomBetween(10, 40)
	return speed, float32(math.Cos(float64(angle))), float32(math.Sin(float64(angle)))
}

var measured struct {
	calls   uint64
	most    uint32
	seconds float64
}

//export benchUpdate
func benchUpdate(unsafe.Pointer) {
	calls = 0
	start := time.Now()
	scenarioUpdate()
	measured.seconds += time.Since(start).Seconds()
	measured.calls += uint64(calls)
	measured.most = max(measured.most, calls)
}

//export benchBody
func benchBody(unsafe.Pointer) C.int {
	pixels := C.malloc(16 * 4)
	C.memset(pixels, 255, 16*4)
	atlas := C.benchAtlasCreate(C.benchNewResourceId(), &C.cog_gfx_atlas_desc{
		format: C.COG_GFX_FORMAT_RGBA8_SRGB, filter: C.COG_GFX_FILTER_NEAREST})
	spark = C.benchAtlasInsert(C.benchNewResourceId(), atlas, C.cog_bytes{ptr: pixels, size: 16 * 4}, C.cog_size{w: 4, h: 4})
	C.free(pixels)

	fmt.Printf("%-12s %8s %14s %6s %10s %10s\n", "side", "sprites", "calls a frame", "most", "update ms", "frame ms")
	for _, count := range []uint32{100, 1000, 10000} {
		scenarioStart(count / waves)
		C.benchOnUpdate(C.cog_update_fn(C.benchUpdate))
		for range waves*waveUpdates + 1 {
			C.benchStep()
		}
		measured.calls, measured.most, measured.seconds = 0, 0, 0
		start := time.Now()
		for range frames {
			C.benchStep()
		}
		elapsed := time.Since(start).Seconds()
		C.benchOnUpdate(nil)
		scenarioEnd()
		fmt.Printf("%-12s %8d %14.1f %6d %10.3f %10.3f\n", sideName, count, float64(measured.calls)/frames,
			measured.most, 1e3*measured.seconds/frames, 1e3*elapsed/frames)
	}
	return 0
}

func main() {
	// cog runs its frames on the thread that started it, main's.
	runtime.LockOSThread()
	C.benchCompose()
	C.benchSetUpdateRate(rate)
	desc := C.cog_test_desc{offscreen: true, no_audio: true}
	os.Exit(int(C.cog_test_run(&desc, C.cog_test_fn(C.benchBody), nil)))
}
