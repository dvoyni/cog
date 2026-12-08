//go:build amd64 || arm64

package host

/*
#include <stdint.h>
#include <android/native_window.h>

// releaseNativeWindow lets go of the reference host holds to the
// ANativeWindow* window.
static void releaseNativeWindow(uintptr_t window) {
	ANativeWindow_release((ANativeWindow*)window);
}
*/
import "C"

import (
	"errors"
	"fmt"

	"github.com/dvoyni/cog/plugins/platform"
)

// androidWindows is the plugin's platform.WindowsSocket on Android: its one
// window is the activity's, drawn into through the activity's native window,
// which NativeActivity's callbacks tell through receivedRecords. platform
// calls it on the main thread alone.
type androidWindows struct {
	unbuiltWindows
	// plugin holds the window open.
	plugin *Plugin
}

// Open opens window as the activity's, the one window there is, and reports
// it open from the next Pump with an empty native handle and zero sizes,
// whatever its entry asks: its title, size, fullscreen and hiding have no
// counterpart on Android. Its handle and its sizes come from the same Pump
// where Android has given the activity its native window, otherwise from
// later ones. It answers an error while another window is open.
func (w androidWindows) Open(window platform.Window, _ platform.WindowEntry) error {
	state := &w.plugin.native
	if state.window != (platform.Window{}) {
		return fmt.Errorf("host: opening %v while %v is open: Android has one window", window, state.window)
	}
	state.window = window
	return nil
}

// Change does nothing: a window's title, size, fullscreen and hiding have no
// counterpart on Android.
func (androidWindows) Change(platform.Window, platform.WindowEntry, platform.WindowEntry) error {
	return nil
}

// SetCursor does nothing: Android shows no cursor.
func (androidWindows) SetCursor(platform.Window, platform.CursorRequest) error { return nil }

// SetCursorPosition answers errors.ErrUnsupported: Android shows no cursor.
func (androidWindows) SetCursorPosition(platform.Window, platform.Point) error {
	return errors.ErrUnsupported
}

// Close forgets window and what the plugin reported of it, releasing the
// native window whose empty handle it reported, leaving the activity's
// current native window as it is. It reports nothing, as
// platform.WindowsSocket says; a window not open is left alone.
func (w androidWindows) Close(window platform.Window) error {
	if w.plugin.native.window == window {
		forgetWindow(&w.plugin.native)
	}
	return nil
}

// ReleaseNativeHandle releases the native window whose empty handle the
// plugin reported last for window, so the Java thread waiting in
// onNativeWindowDestroyed returns; the next Pump reports the activity's next
// native window, if Android has given one.
func (w androidWindows) ReleaseNativeHandle(window platform.Window) {
	state := &w.plugin.native
	if state.window != window || state.unreleased.window == 0 {
		return
	}
	releaseNativeWindow(state.unreleased)
	state.unreleased = androidRecord{}
}

// Pump appends to changes, for the window open, its open, with an empty
// native handle and zero sizes, from the first Pump after Open, followed by
// the activity's native window as its handle, if Android has given one, and
// its sizes; then, in the order Android told them, the activity's native
// window as its handle, when it comes, released before it is reported
// while the window's last one is not; an empty handle as Android takes it
// back; its sizes where they differ from those last reported, zero while the
// activity is stopped or has no native window; and the application's
// suspends and resumes; then its safe area, where it differs from the one
// last reported and the window has a size; and answers it. The safe area
// follows every record decoded, and waits for insets that fit the sizes, so
// that a turn, whose insets Android tells before its sizes, gives one. A
// native window Android takes back that it did not report
// as the window's handle it releases at once. It allocates nothing once
// changes has room.
func (w androidWindows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	state := &w.plugin.native
	if state.window != (platform.Window{}) && !state.openReported {
		state.openReported = true
		changes = append(changes, platform.WindowChange{
			Kind:   platform.WindowChangeOpened,
			Window: state.window,
			Native: platform.NativeHandle{System: platform.WindowSystemAndroid},
		})
	}
	changes = reportHandle(state, changes)
	changes = reportSizes(state, changes)
	decodedActivity.records = receivedRecords.Drain(decodedActivity.records[:0])
	for _, record := range decodedActivity.records {
		switch record.kind {
		case androidRecordWindowCreated:
			decodedActivity.window = record.window
			changes = reportHandle(state, changes)
		case androidRecordWindowDestroyed:
			decodedActivity.window = 0
			if state.reportedHandle != record.window {
				releaseNativeWindow(record)
				continue
			}
			state.reportedHandle = 0
			state.unreleased = record
			changes = append(changes, platform.WindowChange{
				Kind:   platform.WindowChangeNativeHandle,
				Window: state.window,
				Native: platform.NativeHandle{System: platform.WindowSystemAndroid},
			})
		case androidRecordResize:
			decodedActivity.sizes = record.sizes
			changes = reportSizes(state, changes)
		case androidRecordSuspended:
			changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeApplicationSuspended})
		case androidRecordResumed:
			changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeApplicationResumed})
		case androidRecordInsets:
			decodedActivity.insets = record.insets
		}
	}
	// Insets wait for the framebuffer of the size they were told for, as
	// Android tells a turn's insets before its size, unless told for none.
	insets := decodedActivity.insets
	framebuffer := decodedActivity.sizes.framebuffer
	if (insets.width != 0 || insets.height != 0) && (int(insets.width) != framebuffer.Width || int(insets.height) != framebuffer.Height) {
		return changes
	}
	decodedActivity.coveredArea = insets.coveredArea(decodedActivity.sizes)
	return reportSafeArea(state, changes)
}

// decodedActivityState is the activity's native window as the pump knows it
// from the records it decoded: the slice it drains receivedRecords into, kept
// for its room, the window, 0 while it has none, the sizes and the insets
// last recorded, and the area the on-screen keyboard covers, in window space,
// which follows them where they fit. It is the kernel's main thread's alone.
type decodedActivityState struct {
	records     []androidRecord
	window      uintptr
	sizes       androidSizes
	insets      androidInsets
	coveredArea platform.Rect
}

// decodedActivity is the activity's native window as the pump knows it: one
// for the process, as receivedRecords is.
var decodedActivity = decodedActivityState{records: make([]androidRecord, 0, decodedRecordCapacity)}

// decodedRecordCapacity is the room the pump's slice starts with, more than a
// beat receives, so draining receivedRecords allocates nothing.
const decodedRecordCapacity = 256

// reportHandle appends to changes, for state's window once reported open,
// the activity's native window as its handle where it differs from the
// handle last reported and none waits for its release, and answers it.
func reportHandle(state *nativeState, changes []platform.WindowChange) []platform.WindowChange {
	if !state.openReported || state.unreleased.window != 0 || decodedActivity.window == 0 || decodedActivity.window == state.reportedHandle {
		return changes
	}
	state.reportedHandle = decodedActivity.window
	return append(changes, platform.WindowChange{
		Kind:   platform.WindowChangeNativeHandle,
		Window: state.window,
		Native: platform.NativeHandle{System: platform.WindowSystemAndroid, Window: decodedActivity.window},
	})
}

// reportSizes appends to changes, for state's window once reported open,
// the sizes last recorded where they differ from those last reported, and
// answers it.
func reportSizes(state *nativeState, changes []platform.WindowChange) []platform.WindowChange {
	if !state.openReported || decodedActivity.sizes == state.reportedSizes {
		return changes
	}
	state.reportedSizes = decodedActivity.sizes
	return append(changes, platform.WindowChange{
		Kind:            platform.WindowChangeResize,
		Window:          state.window,
		Size:            decodedActivity.sizes.size,
		FramebufferSize: decodedActivity.sizes.framebuffer,
		Scale:           decodedActivity.sizes.scale,
	})
}

// reportSafeArea appends to changes, for state's window once reported open
// and while it has a size, the safe area the insets last recorded leave of
// the sizes last recorded, where it differs from the one last reported, and
// answers it.
func reportSafeArea(state *nativeState, changes []platform.WindowChange) []platform.WindowChange {
	if !state.openReported || decodedActivity.sizes.size == (platform.Size{}) {
		return changes
	}
	area := decodedActivity.insets.safeArea(decodedActivity.sizes)
	if area == state.reportedSafeArea {
		return changes
	}
	state.reportedSafeArea = area
	return append(changes, platform.WindowChange{Kind: platform.WindowChangeSafeArea, Window: state.window, SafeArea: area})
}

// forgetWindow forgets state's window and what the plugin reported of it,
// releasing the native window whose empty handle it reported.
func forgetWindow(state *nativeState) {
	if state.unreleased.window != 0 {
		releaseNativeWindow(state.unreleased)
	}
	*state = nativeState{}
}

// releaseNativeWindow lets go of the reference host holds to the native
// window of destroyed, an androidRecordWindowDestroyed, and acknowledges its
// loss to Java's main thread.
func releaseNativeWindow(destroyed androidRecord) {
	C.releaseNativeWindow(C.uintptr_t(destroyed.window))
	shownWindow.acknowledgeRelease(destroyed.loss)
}
