//go:build amd64 || arm64

package appkit

import (
	"errors"
	"unicode/utf16"
	"unsafe"

	"github.com/ebitengine/purego"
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

// An input method is stood in for platformnative's tests, since no test
// drives a real one unattended: a window's content view is made, for the
// while, of a subclass of the content views' class whose
// interpretKeyEvents: hands the key's code to a Go function first, which
// takes it, calling the view back as an input method does, through
// MarkText, CommitText and ReplaceText, or calling nothing as an input
// method consumes a key, or leaves it to the text input system, which types
// it as the layout does or binds it to a command. The pump, the key's event
// and the text input client's methods stay the plugin's own.

// inputMethodViewClassName names the content views' subclass standing an
// input method in.
const inputMethodViewClassName = "CogPlatformNativeInputMethodView"

// The subclass standing an input method in, the runtime's object_setClass,
// which makes the content view of it and of its own class again, and
// objc_msgSendSuper, which leaves a key to the text input system, and the
// invocation MarkText sends, made by StandInInputMethod on its first call,
// the Go function taking the keys, the storage of objc_msgSendSuper's
// receiver and of MarkText's arguments.
var (
	inputMethodViewClass uintptr
	objectSetClass       uintptr
	msgSendSuper         uintptr
	inputMethod          func(code uint16) (took bool)
	superArgument        struct{ receiver, class uintptr }
	invokeMarkText       invocation
	markArgument         uintptr
	markSelected         nsRange
	markReplacement      nsRange
)

// StandInInputMethod hands method, before the text input system, each key
// going down the pump hands w's content view while a field is edited there,
// by its key code: the text input system gets the key where method answers
// it did not take it. StandInInputMethod with nil gives every key back to
// the text input system.
func (w Window) StandInInputMethod(method func(code uint16) (took bool)) error {
	if err := startKeyMaking(); err != nil {
		return err
	}
	if inputMethodViewClass == 0 {
		var err error
		if objectSetClass, err = symbol(purego.RTLD_DEFAULT, "object_setClass"); err != nil {
			return err
		}
		if msgSendSuper, err = symbol(purego.RTLD_DEFAULT, "objc_msgSendSuper"); err != nil {
			return err
		}
		startText()
		words[0], words[1], words[2] = contentViewClass, cString(inputMethodViewClassName), 0
		class := call(allocateClassPair, 3)
		if class == 0 || !addMethodTo(class, delegateMethod{selInterpretKeyEvents, purego.NewCallback(interpretByStandIn), "v@:@"}) {
			return errors.New("appkit: making the class standing an input method in")
		}
		words[0] = class
		call(registerClassPair, 1)
		inputMethodViewClass = class
		invokeMarkText = newInvocation(contentViewClass, selSetMarkedText)
	}
	class := inputMethodViewClass
	if method == nil {
		class = contentViewClass
	}
	inputMethod = method
	words[0], words[1] = send(w.window, selContentView), class
	call(objectSetClass, 2)
	return nil
}

// interpretByStandIn is the standing in views' interpretKeyEvents:, handing
// the key going down to the input method stood in, and to the text input
// system, the content views' own interpretKeyEvents:, where it does not take
// it.
func interpretByStandIn(view, _, events uintptr) {
	if inputMethod != nil && inputMethod(KeyCode(send(events, selFirstObject))) {
		return
	}
	superArgument.receiver, superArgument.class = view, contentViewClass
	words[0], words[1], words[2] = uintptr(unsafe.Pointer(&superArgument)), selInterpretKeyEvents, events
	call(msgSendSuper, 3)
}

// MarkText marks text in the field edited in w, as an input method marks
// its composition: setMarkedText:selectedRange:replacementRange: of w's
// content view, the empty range after text selected, replacing nothing.
func (w Window) MarkText(text string) {
	pool := PushPool()
	defer PopPool(pool)
	startText()
	markArgument = nsString(text)
	markSelected = nsRange{location: send(markArgument, selLength)}
	markReplacement = nsRange{location: nsNotFound}
	invokeMarkText.set(2, unsafe.Pointer(&markArgument))
	invokeMarkText.set(3, unsafe.Pointer(&markSelected))
	invokeMarkText.set(4, unsafe.Pointer(&markReplacement))
	invokeMarkText.invoke(send(w.window, selContentView))
}

// CommitText commits text into the field edited in w, as an input method
// commits it: insertText:replacementRange: of w's content view, replacing
// nothing.
func (w Window) CommitText(text string) {
	pool := PushPool()
	defer PopPool(pool)
	startText()
	send3(send(w.window, selContentView), selInsertText, nsString(text), nsNotFound, 0)
}

// ReplaceText commits text into the field edited in w in place of the
// length UTF-16 code units committed from location, as press-and-hold
// commits the accent chosen in place of the letter held:
// insertText:replacementRange: of w's content view.
func (w Window) ReplaceText(text string, location, length int) {
	pool := PushPool()
	defer PopPool(pool)
	startText()
	send3(send(w.window, selContentView), selInsertText, nsString(text), uintptr(location), uintptr(length))
}

// Composing answers whether an input method marks text in the field edited
// in w, as its content view answers hasMarkedText.
func (w Window) Composing() bool {
	return boolResult(send(send(w.window, selContentView), selHasMarkedText))
}
