//go:build amd64 || arm64

package appkit

import (
	"errors"
	"unicode/utf16"
	"unsafe"
)

// Text committed is made for platformnative's tests as a layout types it: a
// key's event carrying the text as its characters, posted to the
// application's queue, which the pump hands the text input system while a
// field is edited.

// TextKeyCode is the key code of the events PostText posts: 0x46, a code no
// Apple keyboard gives a key, so the pump reports no key of them.
const TextKeyCode = 0x46

// maxTextLength is how many UTF-16 code units the text PostText posts may
// hold.
const maxTextLength = 64

// textUnits is the storage of the text PostText posts.
var textUnits [maxTextLength]uint16

// errTextTooLong is what PostText answers for text longer than it posts.
var errTextTooLong = errors.New("appkit: the text is longer than PostText posts")

// PostText posts to the application's queue a key going down in w, of
// TextKeyCode and no modifier, typing text, which the text input system
// commits into the field edited in w as the pump hands it the key.
func PostText(w Window, text string) error {
	if err := startKeyMaking(); err != nil {
		return err
	}
	units := textUnits[:0]
	for _, char := range text {
		if len(units)+utf16.RuneLen(char) > len(textUnits) {
			return errTextTooLong
		}
		units = utf16.AppendRune(units, char)
	}
	if len(units) == 0 {
		return nil
	}
	return postKeyEvent(w, EventKeyDown, TextKeyCode, 0, false, units)
}

// TextInputOn answers whether the text input system serves w: whether its
// content view, the text input client, is its first responder.
func (w Window) TextInputOn() bool {
	return send(w.window, selFirstResponder) == send(w.window, selContentView)
}

// The invocations FirstRect asks the content view and converts back
// through, made on its first call, and the storage of their arguments.
var (
	invokeFirstRect         invocation
	invokeConvertFromScreen invocation
	firstRectRange          nsRange
	firstRectActual         uintptr
	firstRectScreen         cgRect
)

// FirstRect answers what w's content view answers AppKit as an input method
// asks where the text before the cursor ends, firstRectForCharacterRange:
// of the empty range at the start, read back from the screen into window
// space: its top left x and y and its size.
func (w Window) FirstRect() (x, y, width, height float64) {
	if invokeFirstRect == 0 {
		invokeFirstRect = newInvocation(contentViewClass, selFirstRectForCharacterRange)
		invokeConvertFromScreen = newInvocation(classNSWindow, selConvertRectFromScreen)
	}
	view := send(w.window, selContentView)
	firstRectRange, firstRectActual = nsRange{}, 0
	invokeFirstRect.set(2, unsafe.Pointer(&firstRectRange))
	invokeFirstRect.set(3, unsafe.Pointer(&firstRectActual))
	firstRectScreen = invokeFirstRect.rectOf(view)
	invokeConvertFromScreen.set(2, unsafe.Pointer(&firstRectScreen))
	inWindow := invokeConvertFromScreen.rectOf(w.window)
	bounds := invokeBounds.rectOf(view)
	return inWindow.origin.x, bounds.size.height - inWindow.origin.y - inWindow.size.height, inWindow.size.width, inWindow.size.height
}
