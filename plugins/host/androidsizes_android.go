//go:build amd64 || arm64

package host

/*
#include <android/configuration.h>
#include <android/native_activity.h>
#include <android/native_window.h>
*/
import "C"

import (
	"math"

	"github.com/dvoyni/cog/plugins/platform"
)

// defaultDensity is the density, in dots per inch, at which one window-space
// point covers one pixel: Android's medium density.
const defaultDensity = 160

// androidSizes is a window's size in window space, its framebuffer's in
// pixels, and its scale, the density over 160.
type androidSizes struct {
	size, framebuffer platform.Size
	scale             float32
}

// readSizes answers window's sizes: its buffer's size in pixels as its
// framebuffer's, and divided by its scale, the density of activity's
// configuration over 160, in window space. A density the configuration does
// not give is 160's.
func readSizes(activity *C.ANativeActivity, window *C.ANativeWindow) androidSizes {
	configuration := C.AConfiguration_new()
	C.AConfiguration_fromAssetManager(configuration, activity.assetManager)
	density := C.AConfiguration_getDensity(configuration)
	C.AConfiguration_delete(configuration)
	if density == C.ACONFIGURATION_DENSITY_DEFAULT || density == C.ACONFIGURATION_DENSITY_ANY || density == C.ACONFIGURATION_DENSITY_NONE {
		density = defaultDensity
	}
	scale := float64(density) / defaultDensity
	width := C.ANativeWindow_getWidth(window)
	height := C.ANativeWindow_getHeight(window)
	return androidSizes{
		size:        platform.Size{Width: int(math.Round(float64(width) / scale)), Height: int(math.Round(float64(height) / scale))},
		framebuffer: platform.Size{Width: int(width), Height: int(height)},
		scale:       float32(scale),
	}
}
