//go:build amd64 || arm64

package host

/*
#include <stdbool.h>
#include <stdint.h>

#include "hostactivity_android.h"
*/
import "C"

import "github.com/dvoyni/cog/plugins/platform"

// androidOrientation is which way the display faces: flag, one of
// platform's orientation flags, turned to its other side where reversed is
// set, as platform.OrientationEvent carries them. The zero value is not
// known.
type androidOrientation struct {
	flag     platform.OrientationFlags
	reversed bool
}

// makeAndroidOrientation answers which way a display faces at rotation, the
// quarter turns of Surface's ROTATION_ values, for a display wider than tall
// at ROTATION_0 where naturalLandscape is set. ROTATION_90 is the device
// turned a quarter counterclockwise from its natural orientation, so a
// phone's is landscape, its top on the player's left; a display natural in
// landscape is landscape at ROTATION_0, upright portrait at ROTATION_270.
func makeAndroidOrientation(rotation int32, naturalLandscape bool) androidOrientation {
	// fromPortrait is the quarter turns counterclockwise from upright
	// portrait.
	fromPortrait := rotation & 3
	if naturalLandscape {
		fromPortrait = (fromPortrait + 1) & 3
	}
	orientation := androidOrientation{flag: platform.OrientationFlagPortrait, reversed: fromPortrait >= 2}
	if fromPortrait&1 != 0 {
		orientation.flag = platform.OrientationFlagLandscape
	}
	return orientation
}

// fits answers whether a framebuffer of size can face o: landscape one no
// taller than wide, portrait one no wider than tall, and no orientation one
// with no size.
func (o androidOrientation) fits(size platform.Size) bool {
	if size == (platform.Size{}) {
		return false
	}
	switch o.flag {
	case platform.OrientationFlagLandscape:
		return size.Width >= size.Height
	case platform.OrientationFlagPortrait:
		return size.Height >= size.Width
	}
	return false
}

// The orientations an activity may be turned to, ActivityInfo's
// SCREEN_ORIENTATION_ values, each within the player's rotation lock.
const (
	screenOrientationUserLandscape = 11
	screenOrientationUserPortrait  = 12
	screenOrientationFullUser      = 13
)

// requestOrientations asks Android to turn the activity alive only to
// orientations, posted to Java's main thread: both flags as fullUser, one as
// userLandscape or userPortrait. Zero asks nothing, and nor does a call made
// while no activity lives.
func requestOrientations(orientations platform.OrientationFlags) {
	var screenOrientation C.int32_t
	switch orientations {
	case platform.OrientationFlagLandscape:
		screenOrientation = screenOrientationUserLandscape
	case platform.OrientationFlagPortrait:
		screenOrientation = screenOrientationUserPortrait
	case platform.OrientationFlagLandscape | platform.OrientationFlagPortrait:
		screenOrientation = screenOrientationFullUser
	default:
		return
	}
	endingProgram.mutex.Lock()
	defer endingProgram.mutex.Unlock()
	if endingProgram.activity == nil {
		return
	}
	C.hostRequestOrientations(endingProgram.activity, screenOrientation)
}

// hostRecordRotation is the Java class's rotationChanged, through
// hostactivity_android.c, on Java's main thread: it records which way the
// display faces at rotation, one of Surface's ROTATION_ values, for a display
// wider than tall at ROTATION_0 where naturalLandscape is set.
//
//export hostRecordRotation
func hostRecordRotation(rotation C.int32_t, naturalLandscape C.bool) {
	receivedRecords.Push(androidRecord{kind: androidRecordOrientation, orientation: makeAndroidOrientation(int32(rotation), bool(naturalLandscape))})
}
