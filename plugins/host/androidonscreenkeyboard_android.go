//go:build amd64 || arm64

package host

/*
#include <stdint.h>

#include "hostactivity_android.h"
*/
import "C"

import (
	"unicode/utf8"
	"unsafe"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// androidOnScreenKeyboard is the plugin's platform.OnScreenKeyboardSocket on
// Android: the system's on-screen keyboard over host's Java class's hidden
// field, which its edits reach as typed text and Backspace presses, through
// hostRecordTextEdit. It holds nothing, since the activity and what covers
// its window are the process's; platform calls it on any thread.
type androidOnScreenKeyboard struct{}

// Show shows the on-screen keyboard over the activity, posting it to Java's
// main thread, and answers whether it asked: false while no activity lives
// or the activity is the framework's NativeActivity, with no hidden field.
// window and field are not read: Android has one window, and the keyboard
// docks at its bottom, whatever the field.
func (androidOnScreenKeyboard) Show(platform.Window, platform.Rect) bool {
	return setKeyboardShown(true)
}

// Hide hides the on-screen keyboard over the activity, posting it to Java's
// main thread; it does nothing while no activity lives.
func (androidOnScreenKeyboard) Hide(platform.Window) {
	setKeyboardShown(false)
}

// CoveredArea answers the area the on-screen keyboard covers in window, in
// window space, as the pump last decoded it from the insets: a band up from
// the window's bottom, and empty for a window not open.
func (androidOnScreenKeyboard) CoveredArea(window platform.Window) platform.Rect {
	return keyboardCoveredArea.read(window)
}

// setKeyboardShown calls the activity's showKeyboard, where shown is true,
// or hideKeyboard, holding the program's end's mutex, so the activity's
// onDestroy waits for the call, and answers whether it called it.
func setKeyboardShown(shown bool) bool {
	endingProgram.mutex.Lock()
	defer endingProgram.mutex.Unlock()
	return endingProgram.activity != nil && bool(C.hostSetKeyboardShown(endingProgram.activity, C.bool(shown)))
}

// hostRecordTextEdit is the Java class's textEdited, through
// hostactivity_android.c, on Java's main thread: the on-screen keyboard
// deleted deleted characters of the hidden field, and appended the length
// bytes at inserted, UTF-8, which recordTextEdit records.
//
//export hostRecordTextEdit
func hostRecordTextEdit(deleted C.int32_t, inserted *C.char, length C.int32_t) {
	recordTextEdit(int(deleted), unsafe.Slice((*byte)(unsafe.Pointer(inserted)), length))
}

// recordTextEdit records an edit of the hidden field: a Backspace's press and
// release for each of the deleted characters, then each character of
// inserted, UTF-8, as typed text, an invalid byte as utf8.RuneError.
func recordTextEdit(deleted int, inserted []byte) {
	for range deleted {
		receivedRecords.Push(androidRecord{kind: androidRecordKey, key: input.KeyBackspace, pressed: true})
		receivedRecords.Push(androidRecord{kind: androidRecordKey, key: input.KeyBackspace})
	}
	for len(inserted) > 0 {
		character, size := utf8.DecodeRune(inserted)
		receivedRecords.Push(androidRecord{kind: androidRecordText, character: character})
		inserted = inserted[size:]
	}
}
