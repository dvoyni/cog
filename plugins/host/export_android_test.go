//go:build amd64 || arm64

package host

import (
	"sync"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// activitySettled waits once in the process for the activity's launch.
var activitySettled sync.Once

// SettleActivity waits, once in the process, for what the activity's launch
// tells host, the test binary being the game cogship -test launched: it
// pumps a window system of its own, with no window open, until the activity
// has a native window and the focus and no record came for half a second,
// or ten seconds passed, as on a locked screen, so that what a test makes is
// all its pumps decode.
func SettleActivity() {
	activitySettled.Do(func() {
		p := NewPlugin()
		windows := androidWindows{unbuiltWindows: newUnbuiltWindows("Android"), plugin: p}
		lastRecord := time.Now()
		for deadline := lastRecord.Add(10 * time.Second); time.Now().Before(deadline); time.Sleep(10 * time.Millisecond) {
			windows.Pump(nil)
			if len(decodedActivity.records) > 0 {
				lastRecord = time.Now()
			}
			if decodedActivity.window != 0 && decodedActivity.focused && time.Since(lastRecord) > 500*time.Millisecond {
				return
			}
		}
	})
}

// OpenedWindow answers the window p has open, the zero Window while none is.
func OpenedWindow(p *Plugin) platform.Window { return p.native.window }

// IsKeyPlaced reports whether Android places key, by an evdev scan code or
// by a key code at its US place, as the input thread records a key event.
func IsKeyPlaced(key input.Key) bool {
	return key < input.KeyMouseLeft && (keyEvdevCodes[key] != 0 || keyAndroidCodes[key] != 0)
}

// DecodedScale answers the scale the pump last decoded, the activity's
// density over 160, by which a touch's pixels are window space: 1 before
// any.
func DecodedScale() float32 {
	if decodedActivity.sizes.scale == 0 {
		return 1
	}
	return decodedActivity.sizes.scale
}

// RecordKey records key's press, or its release where pressed is false,
// with the meta state of modifiers, as the input thread records a key
// event.
func RecordKey(key input.Key, pressed bool, modifiers input.Modifiers) {
	var metaState int32
	for _, flag := range metaModifierFlags {
		if modifiers&flag.modifier != 0 {
			metaState |= flag.meta
		}
	}
	receivedRecords.Push(androidRecord{kind: androidRecordKey, key: key, pressed: pressed, metaState: metaState})
}

// ModifierOfKey answers the modifier key holds, as host follows the
// modifier keys held, and none for a key no modifier key.
func ModifierOfKey(key input.Key) input.Modifiers {
	if key < input.KeyLeftShift || key > input.KeyRightSuper {
		return 0
	}
	return modifierKeyModifiers[key-input.KeyLeftShift]
}

// RecordTouch records the first finger's touch down at position, in pixels,
// where down is set, else its lift there, as the input thread records them.
func RecordTouch(down bool, position platform.Point) {
	kind := androidRecordTouchUp
	if down {
		kind = androidRecordTouchDown
	}
	receivedRecords.Push(androidRecord{kind: kind, position: position})
}

// RecordTouchMove records the touch's move to position, in pixels, as the
// input thread records it.
func RecordTouchMove(position platform.Point) {
	receivedRecords.Push(androidRecord{kind: androidRecordTouchMove, position: position})
}

// RecordTouchCancel records the touch's cancel, as the input thread records
// a system gesture taking it.
func RecordTouchCancel() { receivedRecords.Push(androidRecord{kind: androidRecordTouchCancel}) }

// RecordFocus records the activity's window gaining the focus, or losing it
// where focused is false, as Java's main thread records it.
func RecordFocus(focused bool) {
	receivedRecords.Push(androidRecord{kind: androidRecordFocus, focused: focused})
}

// RecordCloseRequest records the activity finishing though the game did not
// ask it to, as Java's main thread records a swipe from the recent apps.
func RecordCloseRequest() { receivedRecords.Push(androidRecord{kind: androidRecordCloseRequested}) }

// RecordText records each character of text typed, through the input
// thread's recordText, which a key's character takes.
func RecordText(text string) {
	for _, character := range text {
		recordText(character)
	}
}
