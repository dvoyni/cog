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

	"github.com/dvoyni/cog/plugins/input"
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
// whatever its entry asks but its orientations, which Android is asked to
// turn the activity to: its title, size, fullscreen and hiding have no
// counterpart on Android. Its handle and its sizes come from the same Pump
// where Android has given the activity its native window, otherwise from
// later ones. It answers an error while another window is open.
func (w androidWindows) Open(window platform.Window, entry platform.WindowEntry) error {
	state := &w.plugin.native
	if state.window != (platform.Window{}) {
		return fmt.Errorf("host: opening %v while %v is open: Android has one window", window, state.window)
	}
	state.window = window
	requestOrientations(entry.Orientations)
	return nil
}

// Change asks Android to turn the activity only to next's orientations
// where they differ from previous's, zero asking nothing; a window's title,
// size, fullscreen and hiding have no counterpart on Android.
func (androidWindows) Change(_ platform.Window, previous, next platform.WindowEntry) error {
	if next.Orientations != previous.Orientations {
		requestOrientations(next.Orientations)
	}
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
// activity is stopped or has no native window; its gains and losses of the
// focus; a forced close request as the activity finishes though the game did
// not ask it to; the application's suspends and resumes; and the system's
// low memory; then which way the display faces, where it differs from the one
// last reported and fits the window's size; then its safe area, where it
// differs from the one last reported and the window has a size; and answers
// it. The orientation goes before the next sizes or safe area reported, or
// waits for sizes it fits, and the safe area follows every record decoded,
// and waits for insets that fit the sizes, so that a quarter turn, whose
// orientation and insets Android tells before its sizes, gives its
// orientation, its sizes and its safe area together. A native window Android
// takes back that it did not report as the window's handle it releases at
// once. The area the on-screen keyboard covers follows the safe area's
// insets, for the on-screen keyboard's CoveredArea, and falls to zero as an
// activity ends that Android makes again, until the next one's insets; an
// activity Android made again is asked again for the on-screen keyboard and
// the orientations host asked of the one before, and reports nothing, so
// the game sees an ordinary trip to the background. The touch, the keys, the
// text typed, the focus and the layout's changes it decodes into the input
// source's changes, which its next AppendChanges reports. It allocates
// nothing once changes, and the input source's, have room.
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
	changes = reportFocus(state, changes)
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
		case androidRecordCloseRequested:
			if state.openReported {
				changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: state.window, Forced: true})
			}
		case androidRecordLowMemory:
			changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeLowMemory})
		case androidRecordInsets:
			decodedActivity.insets = record.insets
		case androidRecordFocus:
			decodedActivity.focused = record.focused
			changes = reportFocus(state, changes)
		case androidRecordLayoutChanged:
			keyboardLabels.mutex.Lock()
			decodedActivity.labels = keyboardLabels.labels
			keyboardLabels.mutex.Unlock()
			if state.inputCollected {
				state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeLayout})
			}
		case androidRecordOrientation:
			decodedActivity.orientation = record.orientation
		case androidRecordActivityDestroyed:
			decodedActivity.insets.keyboard = pixelInsets{}
			keyboardCoveredArea.write(state.window, platform.Rect{})
		case androidRecordActivityCreated:
			currentActivity.repeatRequests()
		default:
			reportInput(state, record)
		}
	}
	// An orientation waits for a framebuffer it fits, as Android tells a
	// turn's before its size, and a window with no size, as while stopped,
	// fits none, unless a resize or a safe area reports it first.
	framebuffer := decodedActivity.sizes.framebuffer
	if decodedActivity.orientation.fits(framebuffer) {
		changes = reportOrientation(state, changes)
	}
	// Insets wait for the framebuffer of the size they were told for, as
	// Android tells a turn's insets before its size, unless told for none.
	insets := decodedActivity.insets
	if (insets.width != 0 || insets.height != 0) && (int(insets.width) != framebuffer.Width || int(insets.height) != framebuffer.Height) {
		return changes
	}
	keyboardCoveredArea.write(state.window, insets.coveredArea(decodedActivity.sizes))
	return reportSafeArea(state, changes)
}

// decodedActivityState is the activity's native window as the pump knows it
// from the records it decoded: the slice it drains receivedRecords into, kept
// for its room, the window, 0 while it has none, the sizes and the insets
// last recorded, whether it has the focus, the keys' labels, and which way
// the display faces as last recorded. It is the kernel's main thread's alone.
type decodedActivityState struct {
	records     []androidRecord
	window      uintptr
	sizes       androidSizes
	insets      androidInsets
	focused     bool
	labels      [input.KeyMouseLeft]rune
	orientation androidOrientation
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
// the sizes last recorded where they differ from those last reported, after
// the orientation, as reportOrientation reports it, and answers it.
func reportSizes(state *nativeState, changes []platform.WindowChange) []platform.WindowChange {
	if !state.openReported || decodedActivity.sizes == state.reportedSizes {
		return changes
	}
	changes = reportOrientation(state, changes)
	state.reportedSizes = decodedActivity.sizes
	return append(changes, platform.WindowChange{
		Kind:            platform.WindowChangeResize,
		Window:          state.window,
		Size:            decodedActivity.sizes.size,
		FramebufferSize: decodedActivity.sizes.framebuffer,
		Scale:           decodedActivity.sizes.scale,
	})
}

// reportFocus appends to changes, for state's window once reported open,
// the activity's gain of the focus, or its loss, where it differs from what
// was last reported, and answers it. It reports it from the input source's
// next AppendChanges too, once the input source was asked for its changes,
// so a loss releases the keys held; a loss forgets the modifiers held, and a
// gain has the next key's meta state tell those held before it.
func reportFocus(state *nativeState, changes []platform.WindowChange) []platform.WindowChange {
	focused := decodedActivity.focused
	if !state.openReported || focused == state.reportedFocus {
		return changes
	}
	state.reportedFocus = focused
	state.heldModifierKeys = 0
	state.modifiersBeforeFocus = 0
	state.focusGained = focused
	if state.inputCollected {
		state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeFocus, Window: state.window, Focused: focused})
	}
	return append(changes, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: state.window, Focused: focused})
}

// reportInput appends to the input source's changes, for state's window
// once reported open, what record, a touch's, a key's or typed text's, tells, once
// the input source was asked for its changes: a touch down as the pointer's
// enter and KeyMouseLeft's press, its move, its lift as the release and the
// leave, each as touch, a cancel as the leave alone, a key's press or
// release with the modifiers followModifiers finds, and a character typed.
// A touch's position in pixels is in window space at the scale last
// recorded.
func reportInput(state *nativeState, record androidRecord) {
	if !state.openReported || !state.inputCollected {
		return
	}
	scale := decodedActivity.sizes.scale
	if scale == 0 {
		scale = 1
	}
	position := platform.Point{X: record.position.X / scale, Y: record.position.Y / scale}
	touch := input.Change{Window: state.window, Key: input.KeyMouseLeft, Position: position, PointerKind: input.PointerKindTouch}
	switch record.kind {
	case androidRecordTouchDown:
		touch.Kind = input.ChangePointerEnter
		state.inputChanges = append(state.inputChanges, touch)
		touch.Kind = input.ChangeKey
		touch.Pressed = true
		state.inputChanges = append(state.inputChanges, touch)
	case androidRecordTouchMove:
		touch.Kind = input.ChangePointerMove
		state.inputChanges = append(state.inputChanges, touch)
	case androidRecordTouchUp:
		touch.Kind = input.ChangeKey
		state.inputChanges = append(state.inputChanges, touch)
		touch.Kind = input.ChangePointerLeave
		state.inputChanges = append(state.inputChanges, touch)
	case androidRecordTouchCancel:
		touch.Kind = input.ChangePointerLeave
		state.inputChanges = append(state.inputChanges, touch)
	case androidRecordKey:
		modifiers := followModifiers(state, record)
		state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeKey, Window: state.window, Key: record.key, Pressed: record.pressed, Modifiers: modifiers})
	case androidRecordText:
		state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeText, Window: state.window, Char: record.character})
	}
}

// reportSafeArea appends to changes, for state's window once reported open
// and while it has a size, the safe area the insets last recorded leave of
// the sizes last recorded, where it differs from the one last reported,
// after the orientation, as reportOrientation reports it, and answers it.
func reportSafeArea(state *nativeState, changes []platform.WindowChange) []platform.WindowChange {
	if !state.openReported || decodedActivity.sizes.size == (platform.Size{}) {
		return changes
	}
	area := decodedActivity.insets.safeArea(decodedActivity.sizes)
	if area == state.reportedSafeArea {
		return changes
	}
	changes = reportOrientation(state, changes)
	state.reportedSafeArea = area
	return append(changes, platform.WindowChange{Kind: platform.WindowChangeSafeArea, Window: state.window, SafeArea: area})
}

// followModifiers follows the modifier keys held through record, a key's
// press or release, and answers the modifiers in force once it is applied:
// those of the modifier keys held, those the meta state of the first key
// after a focus gain held, each until a key of it is released, and the Caps
// Lock and Num Lock states of record's meta state. Android's meta state is
// otherwise not read for what is held: a key adb sends holds none.
func followModifiers(state *nativeState, record androidRecord) input.Modifiers {
	if state.focusGained {
		state.focusGained = false
		state.modifiersBeforeFocus = readMetaModifiers(record.metaState) &^ (input.ModifierCapsLock | input.ModifierNumLock)
	}
	if record.key >= input.KeyLeftShift && record.key <= input.KeyRightSuper {
		index := record.key - input.KeyLeftShift
		if record.pressed {
			state.heldModifierKeys |= 1 << index
		} else {
			state.heldModifierKeys &^= 1 << index
			state.modifiersBeforeFocus &^= modifierKeyModifiers[index]
		}
	}
	modifiers := state.modifiersBeforeFocus | readMetaModifiers(record.metaState)&(input.ModifierCapsLock|input.ModifierNumLock)
	for index, modifier := range modifierKeyModifiers {
		if state.heldModifierKeys&(1<<index) != 0 {
			modifiers |= modifier
		}
	}
	return modifiers
}

// reportOrientation appends to changes, for state's window once reported
// open, which way the display faces as last recorded, where it differs from
// the one last reported, and answers it.
func reportOrientation(state *nativeState, changes []platform.WindowChange) []platform.WindowChange {
	orientation := decodedActivity.orientation
	if !state.openReported || orientation == (androidOrientation{}) || orientation == state.reportedOrientation {
		return changes
	}
	state.reportedOrientation = orientation
	return append(changes, platform.WindowChange{
		Kind:        platform.WindowChangeOrientation,
		Window:      state.window,
		Orientation: orientation.flag,
		Reversed:    orientation.reversed,
	})
}

// forgetWindow forgets state's window and what the plugin reported of it,
// releasing the native window whose empty handle it reported, and the input
// changes not yet reported, keeping their room.
func forgetWindow(state *nativeState) {
	if state.unreleased.window != 0 {
		releaseNativeWindow(state.unreleased)
	}
	*state = nativeState{inputChanges: state.inputChanges[:0], inputCollected: state.inputCollected}
}

// releaseNativeWindow lets go of the reference host holds to the native
// window of destroyed, an androidRecordWindowDestroyed, and acknowledges its
// loss to Java's main thread.
func releaseNativeWindow(destroyed androidRecord) {
	C.releaseNativeWindow(C.uintptr_t(destroyed.window))
	shownWindow.acknowledgeRelease(destroyed.loss)
}
