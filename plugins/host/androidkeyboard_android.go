//go:build amd64 || arm64

package host

/*
#include <android/looper.h>

#include "keyreading_android.h"
*/
import "C"

import (
	"sync"
	"sync/atomic"
	"unicode"

	"github.com/dvoyni/cog/plugins/input"
)

// Android's KeyCharacterMap's values that host reads the maps with.
const (
	// virtualKeyboardID is KeyCharacterMap.VIRTUAL_KEYBOARD, the device ID of
	// Android's virtual keyboard, which adb's input keyevent types on.
	virtualKeyboardID = -1
	// fullKeyboardType is KeyCharacterMap.FULL, the keyboard type of a full
	// PC-style keyboard.
	fullKeyboardType = 4
	// combiningAccent is KeyCharacterMap.COMBINING_ACCENT, set on a dead
	// key's character, and combiningAccentMask what masks the accent out.
	combiningAccent     = -0x80000000
	combiningAccentMask = 0x7FFFFFFF
)

// androidKeyboard is the input thread's keyboard: what it reads keys with.
// attached is whether the thread is attached to the VM, with
// KeyCharacterMap's methods looked up; eventMap is the character map of the
// device of the last key pressed, and labelMap that of the last full
// physical keyboard a key was pressed on, Android's virtual keyboard's
// before any; pendingAccent is the dead key typed last, while a field is
// edited, 0 for none. Every field is the input thread's alone.
type androidKeyboard struct {
	attached      bool
	eventMap      C.characterMap
	labelMap      C.characterMap
	pendingAccent int32
}

// recordKey records the press or release of the key reading reads, by its
// place, and the text its press types, and answers whether the key is one
// host reports, which the input thread answers handled: a key no table
// names, such as a volume key, stays the system's. A press reloads the
// character map of its device, reading the labels anew where it is another
// full physical keyboard than the last, or its layout changed.
func (k *androidKeyboard) recordKey(reading *C.keyReading) bool {
	key := findAndroidKey(int32(reading.scanCode), int32(reading.keyCode))
	if key == input.KeyUnknown {
		return false
	}
	switch reading.action {
	case C.AKEY_EVENT_ACTION_DOWN:
		if k.attached {
			k.followLayout(reading.deviceID)
		}
		receivedRecords.Push(androidRecord{kind: androidRecordKey, key: key, pressed: true, metaState: int32(reading.metaState)})
		k.typeKey(reading)
	case C.AKEY_EVENT_ACTION_UP:
		receivedRecords.Push(androidRecord{kind: androidRecordKey, key: key, metaState: int32(reading.metaState)})
	}
	return true
}

// followLayout loads the character map of deviceID, the device a key was
// pressed on, and, where it changed and is a full physical keyboard's, makes
// it the labels' map, reading the labels anew where that changed it.
func (k *androidKeyboard) followLayout(deviceID C.int32_t) {
	if C.loadCharacterMap(&k.eventMap, deviceID) == 0 || deviceID == virtualKeyboardID || C.readKeyboardType(&k.eventMap) != fullKeyboardType {
		return
	}
	if C.loadCharacterMap(&k.labelMap, deviceID) == 1 {
		k.readLabels()
	}
}

// typeKey records the text the press reading reads types while a field is
// edited and no Control or Meta is held: its character in its device's
// map, combined with the dead key typed before, if any. A dead key types
// nothing until the next character, then the two combined, or each of them
// where they do not combine. A key that types no character, such as Shift,
// keeps the dead key; a field no longer edited drops it.
func (k *androidKeyboard) typeKey(reading *C.keyReading) {
	if !k.attached || !editedText.Load() {
		k.pendingAccent = 0
		return
	}
	if reading.metaState&(metaControlOn|metaMetaOn) != 0 {
		return
	}
	character := int32(C.readCharacter(&k.eventMap, reading.keyCode, reading.metaState))
	if character == 0 {
		return
	}
	pendingAccent := k.pendingAccent
	k.pendingAccent = 0
	deadKey := character&combiningAccent != 0
	character &= combiningAccentMask
	if pendingAccent != 0 {
		if combined := int32(C.combineDeadCharacter(C.int32_t(pendingAccent), C.int32_t(character))); combined != 0 {
			recordText(combined)
			return
		}
		recordText(pendingAccent)
	}
	if deadKey {
		k.pendingAccent = character
		return
	}
	recordText(character)
}

// readLabels reads the label of every keyboard key from labelMap: the
// character its key code at its US place types with no meta state, a dead
// key's accent, or 0 for one typing a control character, as Enter and Tab,
// or none; and records a layout change where they differ from those read
// last.
func (k *androidKeyboard) readLabels() {
	C.readCharacters(&k.labelMap, &labelKeyCodes[0], C.int32_t(len(labelKeyCodes)), &labelCharacters[0])
	keyboardLabels.mutex.Lock()
	changed := false
	for key, character := range labelCharacters {
		label := rune(character & combiningAccentMask)
		if unicode.IsControl(label) {
			label = 0
		}
		changed = changed || keyboardLabels.labels[key] != label
		keyboardLabels.labels[key] = label
	}
	keyboardLabels.mutex.Unlock()
	if changed {
		receivedRecords.Push(androidRecord{kind: androidRecordLayoutChanged})
	}
}

// recordText records character typed, unless it is a control one, as
// Backspace and Enter type.
func recordText(character int32) {
	if character >= ' ' && character != 0x7F {
		receivedRecords.Push(androidRecord{kind: androidRecordText, character: rune(character)})
	}
}

// labelKeyCodes is the key code of each keyboard key at its US place, 0 for
// none, and labelCharacters what readLabels reads for each, in package
// storage, as every pointer handed to a cgo call is.
var labelKeyCodes = func() (codes [input.KeyMouseLeft]C.int32_t) {
	for key, code := range keyAndroidCodes {
		codes[key] = C.int32_t(code)
	}
	return codes
}()

var labelCharacters [input.KeyMouseLeft]C.int32_t

// keyLabels is the label of each keyboard key, as the input thread read it
// last, under mutex: the input thread writes it, and the pump copies it as it
// decodes the layout change recorded after.
type keyLabels struct {
	mutex  sync.Mutex
	labels [input.KeyMouseLeft]rune
}

// keyboardLabels is the labels the input thread read last: one for the process,
// as the thread is.
var keyboardLabels keyLabels

// editedText is whether a text field is edited in the window open, as input
// last said through SetEdited: keys type text while it is set.
var editedText atomic.Bool

// staleLabelMap is set when the keyboards may have changed, for the input
// thread to reload the labels' map at its next wake.
var staleLabelMap atomic.Bool

// hostReloadKeyboardLabels is called at NativeActivity's
// onConfigurationChanged, as a physical keyboard comes or goes: it has the
// input thread, once started, reload the labels' map.
//
//export hostReloadKeyboardLabels
func hostReloadKeyboardLabels() {
	staleLabelMap.Store(true)
	if processInputThread.looper != nil {
		C.ALooper_wake(processInputThread.looper)
	}
}
