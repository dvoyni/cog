//go:build amd64 || arm64

package host

/*
#include <stdint.h>
*/
import "C"

import (
	"unsafe"

	"github.com/dvoyni/cog/plugins/platform"
)

// androidInsets is what covers the activity's window at its edges, in
// pixels, as host's Java class tells it: the display cutout, the visible
// system bars, and the on-screen keyboard; and the width and the height of
// the window they are for, in pixels, zero where Android does not tell it, as
// at API 29. Its layout is the fourteen ints the class's insetsChanged takes,
// in their order.
type androidInsets struct {
	cutout, bars, keyboard pixelInsets
	width, height          int32
}

// safeArea answers the part of a window of sizes the insets leave clear, in
// window space: the window less the cutout and the bars, the deeper of the
// two at each edge.
func (insets androidInsets) safeArea(sizes androidSizes) platform.Rect {
	left := float32(max(insets.cutout.left, insets.bars.left)) / sizes.scale
	top := float32(max(insets.cutout.top, insets.bars.top)) / sizes.scale
	right := float32(max(insets.cutout.right, insets.bars.right)) / sizes.scale
	bottom := float32(max(insets.cutout.bottom, insets.bars.bottom)) / sizes.scale
	return platform.Rect{
		X:      left,
		Y:      top,
		Width:  float32(sizes.size.Width) - left - right,
		Height: float32(sizes.size.Height) - top - bottom,
	}
}

// coveredArea answers the part of a window of sizes the on-screen keyboard
// covers, in window space: the band its bottom inset reaches up from the
// window's bottom, empty when it covers none or the window has no size.
func (insets androidInsets) coveredArea(sizes androidSizes) platform.Rect {
	if insets.keyboard.bottom <= 0 || sizes.size == (platform.Size{}) {
		return platform.Rect{}
	}
	height := float32(insets.keyboard.bottom) / sizes.scale
	return platform.Rect{
		Y:      float32(sizes.size.Height) - height,
		Width:  float32(sizes.size.Width),
		Height: height,
	}
}

// hostRecordInsets is the Java class's insetsChanged, through
// hostactivity_android.c, on Java's main thread: it records insets, fourteen
// ints laid out as androidInsets is.
//
//export hostRecordInsets
func hostRecordInsets(insets *C.int32_t) {
	receivedRecords.Push(androidRecord{kind: androidRecordInsets, insets: *(*androidInsets)(unsafe.Pointer(insets))})
}

// pixelInsets is how far something covers a window from each edge, in
// pixels.
type pixelInsets struct {
	left, top, right, bottom int32
}
