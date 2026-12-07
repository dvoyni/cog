//go:build amd64 || arm64

package appkit

import (
	"errors"
	"fmt"
	"slices"
	"unicode/utf16"
	"unsafe"

	"github.com/ebitengine/purego"
)

// The content view is the windows' NSTextInputClient, its methods in Go: a
// window's view is made its first responder while a text field is edited in
// it, and the pump hands it the keys typed meanwhile through
// interpretKeyEvents:, so the text input system, the layout's dead keys,
// press-and-hold and an input method, calls it back with the text it
// commits, which the methods keep for the pump, and asks it where the field
// lies, which they answer from the area the plugin set. The client keeps no
// text: what it commits is counted, so that the ranges it answers stay where
// the text system expects them, and what an input method marks is kept
// until it commits it.

// nsNotFound is Foundation's NSNotFound, an NSRange's location naming no
// character.
const nsNotFound = 1<<63 - 1

// nsRange is Foundation's NSRange, of UTF-16 code units.
type nsRange struct{ location, length uintptr }

// The selectors of the text input, looked up by loadText.
var (
	selHasMarkedText, selMarkedRange, selSelectedRange, selSetMarkedText        uintptr
	selUnmarkText, selValidAttributesForMarkedText, selAttributedSubstring      uintptr
	selInsertText, selCharacterIndexForPoint, selFirstRectForCharacterRange     uintptr
	selDoCommandBySelector, selInterpretKeyEvents, selMakeFirstResponder        uintptr
	selFirstResponder, selInputContext, selDiscardMarkedText, selIsKindOfClass  uintptr
	selString, selLength, selGetCharactersRange, selRemoveAllObjects, selAddObj uintptr
	selStandardUserDefaults, selRegisterDefaults, selNumberWithBool             uintptr
	selDictionaryWithObjectForKey, selConvertRectFromScreen                     uintptr
)

// textSelectors pairs each selector variable of the text input with its
// name.
var textSelectors = []struct {
	selector *uintptr
	name     string
}{
	{&selHasMarkedText, "hasMarkedText"}, {&selMarkedRange, "markedRange"}, {&selSelectedRange, "selectedRange"},
	{&selSetMarkedText, "setMarkedText:selectedRange:replacementRange:"}, {&selUnmarkText, "unmarkText"},
	{&selValidAttributesForMarkedText, "validAttributesForMarkedText"},
	{&selAttributedSubstring, "attributedSubstringForProposedRange:actualRange:"},
	{&selInsertText, "insertText:replacementRange:"}, {&selCharacterIndexForPoint, "characterIndexForPoint:"},
	{&selFirstRectForCharacterRange, "firstRectForCharacterRange:actualRange:"},
	{&selDoCommandBySelector, "doCommandBySelector:"}, {&selInterpretKeyEvents, "interpretKeyEvents:"},
	{&selMakeFirstResponder, "makeFirstResponder:"}, {&selFirstResponder, "firstResponder"},
	{&selInputContext, "inputContext"}, {&selDiscardMarkedText, "discardMarkedText"},
	{&selIsKindOfClass, "isKindOfClass:"}, {&selString, "string"}, {&selLength, "length"},
	{&selGetCharactersRange, "getCharacters:range:"}, {&selRemoveAllObjects, "removeAllObjects"},
	{&selAddObj, "addObject:"}, {&selStandardUserDefaults, "standardUserDefaults"},
	{&selRegisterDefaults, "registerDefaults:"}, {&selNumberWithBool, "numberWithBool:"},
	{&selDictionaryWithObjectForKey, "dictionaryWithObject:forKey:"},
	{&selConvertRectFromScreen, "convertRectFromScreen:"},
}

// The classes of the text input, looked up by loadText.
var classNSAttributedString, classNSMutableArray, classNSUserDefaults uintptr

// textClasses pairs each class variable of the text input with its name.
var textClasses = []struct {
	class *uintptr
	name  string
}{
	{&classNSAttributedString, "NSAttributedString"}, {&classNSMutableArray, "NSMutableArray"},
	{&classNSUserDefaults, "NSUserDefaults"},
}

// textInputClient is the runtime's NSTextInputClient protocol, found by
// loadText, which the content views conform to.
var textInputClient uintptr

// loadText looks up the selectors, classes and protocol of the text input,
// for Load, before the content views' class is registered with
// addTextInputClient.
func loadText() error {
	startText()
	for _, selector := range textSelectors {
		words[0] = cString(selector.name)
		*selector.selector = call(selRegisterName, 1)
	}
	for _, class := range textClasses {
		words[0] = cString(class.name)
		if *class.class = call(getClass, 1); *class.class == 0 {
			return fmt.Errorf("appkit: no class %s", class.name)
		}
	}
	words[0] = cString("NSTextInputClient")
	if textInputClient = call(getProtocol, 1); textInputClient == 0 {
		return errors.New("appkit: no protocol NSTextInputClient")
	}
	return nil
}

// addTextInputClient adds the NSTextInputClient protocol and its Go methods
// to class, the content views', before it is registered. The methods of
// plain words are callbacks of words alone; the others take or answer an
// NSRange, an NSRect or an NSPoint.
func addTextInputClient(class uintptr) error {
	words[0], words[1] = class, textInputClient
	if !boolResult(call(addProtocol, 2)) {
		return errors.New("appkit: adding NSTextInputClient to the content views")
	}
	for _, method := range []delegateMethod{
		{selHasMarkedText, purego.NewCallback(hasMarkedText), "c@:"},
		{selMarkedRange, purego.NewCallback(markedRange), "{_NSRange=QQ}@:"},
		{selSelectedRange, purego.NewCallback(selectedRange), "{_NSRange=QQ}@:"},
		{selSetMarkedText, purego.NewCallback(setMarkedText), "v@:@{_NSRange=QQ}{_NSRange=QQ}"},
		{selUnmarkText, purego.NewCallback(unmarkText), "v@:"},
		{selValidAttributesForMarkedText, purego.NewCallback(validAttributesForMarkedText), "@@:"},
		{selAttributedSubstring, purego.NewCallback(attributedSubstring), "@@:{_NSRange=QQ}^{_NSRange=QQ}"},
		{selInsertText, purego.NewCallback(insertText), "v@:@{_NSRange=QQ}"},
		{selCharacterIndexForPoint, purego.NewCallback(characterIndexForPoint), "Q@:{CGPoint=dd}"},
		{selFirstRectForCharacterRange, purego.NewCallback(firstRectForCharacterRange), "{CGRect={CGPoint=dd}{CGSize=dd}}@:{_NSRange=QQ}^{_NSRange=QQ}"},
		{selDoCommandBySelector, purego.NewCallback(doCommandBySelector), "v@::"},
	} {
		if !addMethodTo(class, method) {
			return errors.New("appkit: adding the content views' text input methods")
		}
	}
	return nil
}

// keyEvents is the array interpretKeyEvents: is handed, of the one key, and
// noAttributes the empty array validAttributesForMarkedText answers, both
// made by makeTextInput and kept.
var keyEvents, noAttributes uintptr

// pressAndHold is the user default press-and-hold reads, which SDL
// registers on.
const pressAndHold = "ApplePressAndHoldEnabled"

// makeTextInput makes the arrays the text input keeps, and registers
// press-and-hold on by default, as SDL does, so a letter held in a field
// offers its accents, once per process, from StartApplication.
func makeTextInput() {
	keyEvents = send(classNSMutableArray, selNew)
	noAttributes = send(classNSMutableArray, selNew)
	startText()
	on := send1(classNSNumber, selNumberWithBool, 1)
	defaults := send2(classNSDictionary, selDictionaryWithObjectForKey, on, nsString(pressAndHold))
	send1(send(classNSUserDefaults, selStandardUserDefaults), selRegisterDefaults, defaults)
}

// maxMarkedLength is how many UTF-16 code units of the text an input method
// marks are kept, for unmarkText to commit: a composition is a few words.
const maxMarkedLength = 256

// field is a text field edited in a window: the window, its content view,
// the field's area in window space, its cursor's offset from its left edge,
// how many UTF-16 code units were committed since its editing began, the
// text an input method marks after them, with the range of it selected, and,
// of the key Interpret hands the text input system, whether an input method
// took it and whether the text system typed it as the layout types it or
// bound it to a command.
type field struct {
	window, view                uintptr
	x, y, width, height, cursor float64
	committed                   uintptr
	marked                      [maxMarkedLength]uint16
	markedLength                int
	markedSelected              nsRange
	taken, typed                bool
}

// fields are the text fields edited, a window's at most once.
var fields = make([]field, 0, 4)

// fieldOf answers the text field edited whose content view is view, or nil
// where none is.
func fieldOf(view uintptr) *field {
	for index := range fields {
		if fields[index].view == view {
			return &fields[index]
		}
	}
	return nil
}

// fieldIndex answers the index of the text field edited in w among the
// fields, or -1 where none is.
func (w Window) fieldIndex() int {
	for index := range fields {
		if fields[index].window == w.window {
			return index
		}
	}
	return -1
}

// fieldIn answers the text field edited in w, or nil where none is.
func (w Window) fieldIn() *field {
	if index := w.fieldIndex(); index >= 0 {
		return &fields[index]
	}
	return nil
}

// AnyEdited answers whether a text field is edited in any window.
func AnyEdited() bool { return len(fields) > 0 }

// Typed is what the text input committed into a window's edited field, kept
// for the pump: a character, or, where Erased is set, the character before
// the text committed so far taken back, as press-and-hold takes back the
// letter held for the accent chosen.
type Typed struct {
	Window uintptr
	Char   rune
	Erased bool
}

// typed holds what the text input committed since the pump last cleared it,
// in order.
var typed = make([]Typed, 0, maxMarkedLength)

// TypedText answers what the text input committed since ClearTyped, in
// order, valid until the next call of the binding.
func TypedText() []Typed { return typed }

// ClearTyped empties what the text input committed, keeping its buffer.
func ClearTyped() { typed = typed[:0] }

// SetEdited makes w's content view its first responder as a text field
// starts being edited in it, so that the text input system serves it and the
// keys Interpret hands it reach it, counting the text from none, or, where
// edited is false, drops what an input method marks, where it marks any, and
// makes the window its own first responder again, so that no input method
// catches a key. Nothing marked, discardMarkedText is not sent: in a window
// not key it activates the text input system's document, fixes it and
// deactivates it, which held the main thread 5 to 9s on a freshly started
// macOS runner (cog#1325).
func (w Window) SetEdited(edited bool) {
	switch index := w.fieldIndex(); {
	case edited && index < 0:
		view := send(w.window, selContentView)
		fields = append(fields, field{window: w.window, view: view})
		send1(w.window, selMakeFirstResponder, view)
	case !edited && index >= 0:
		view, marked := fields[index].view, fields[index].markedLength > 0
		fields = slices.Delete(fields, index, index+1)
		if marked {
			pool := PushPool()
			send(send(view, selInputContext), selDiscardMarkedText)
			PopPool(pool)
		}
		send1(w.window, selMakeFirstResponder, 0)
	}
}

// SetEditedArea sets where the field edited in w lies, in window space, its
// top left x and y and its size, and its cursor's offset from its left
// edge, where an input method's candidates go. It does nothing while no
// field is edited in w.
func (w Window) SetEditedArea(x, y, width, height, cursor float64) {
	if edited := w.fieldIn(); edited != nil {
		edited.x, edited.y, edited.width, edited.height, edited.cursor = x, y, width, height, cursor
	}
}

// EditedArea answers the area SetEditedArea set for the field edited in w
// and its cursor's offset, and false while none is edited there.
func (w Window) EditedArea() (x, y, width, height, cursor float64, edited bool) {
	field := w.fieldIn()
	if field == nil {
		return 0, 0, 0, 0, 0, false
	}
	return field.x, field.y, field.width, field.height, field.cursor, true
}

// Interpret hands event, a key going down, to w's content view through
// interpretKeyEvents: where a text field is edited in w, so the text input
// system types it, calling back the view with what it commits, and answers
// whether the text input system took the key, an input method's rather than
// the player's: where the field had text marked as it came, a composition
// going on, or an input method marked text while it typed it, a composition
// begun, which SDL reports as no key either; and where the key committed
// text in place of text committed before, as press-and-hold's accent picked,
// or the text system called neither insertText: nor doCommandBySelector:,
// as an input method calls neither for a key it consumes, as press-and-hold's
// menu takes Escape, which SDL reports as a key. A key the layout types, or
// one the text system binds to a command, noop: where to none, is the
// player's.
func (w Window) Interpret(event uintptr) (taken bool) {
	edited := w.fieldIn()
	if edited == nil {
		return false
	}
	edited.taken, edited.typed = edited.markedLength > 0, false
	send1(keyEvents, selAddObj, event)
	send1(edited.view, selInterpretKeyEvents, keyEvents)
	send(keyEvents, selRemoveAllObjects)
	return edited.taken || !edited.typed
}

// hasMarkedText is the content views' hasMarkedText: whether an input
// method marks text in the view's field.
func hasMarkedText(view, _ uintptr) uintptr {
	if edited := fieldOf(view); edited != nil && edited.markedLength > 0 {
		return 1
	}
	return 0
}

// markedRange is the content views' markedRange: the text an input method
// marks, after the text committed, or none.
func markedRange(view, _ uintptr) nsRange {
	edited := fieldOf(view)
	if edited == nil || edited.markedLength == 0 {
		return nsRange{location: nsNotFound}
	}
	return nsRange{location: edited.committed, length: uintptr(edited.markedLength)}
}

// selectedRange is the content views' selectedRange: the range of the
// marked text selected, or the empty range after the text committed, where
// the next is inserted.
func selectedRange(view, _ uintptr) nsRange {
	edited := fieldOf(view)
	switch {
	case edited == nil:
		return nsRange{}
	case edited.markedLength > 0:
		return nsRange{location: edited.committed + edited.markedSelected.location, length: edited.markedSelected.length}
	default:
		return nsRange{location: edited.committed}
	}
}

// setMarkedText is the content views' setMarkedText:selectedRange:
// replacementRange:, an input method's text marked, its composition: it
// takes back the committed text replacement covers, which the marked text
// holds from then on, and keeps text, an NSString or an NSAttributedString,
// and the range of it selected. Text marked makes the key Interpret handed
// the text input system an input method's.
func setMarkedText(view, _, text uintptr, selected, replacement nsRange) {
	edited := fieldOf(view)
	if edited == nil {
		return
	}
	edited.erase(replacement)
	edited.markedLength = copyUnits(plainString(text), 0, edited.marked[:])
	edited.markedSelected = selected
	if edited.markedLength > 0 {
		edited.taken = true
	}
}

// unmarkText is the content views' unmarkText: the marked text accepted as
// it is, committed.
func unmarkText(view, _ uintptr) {
	edited := fieldOf(view)
	if edited == nil || edited.markedLength == 0 {
		return
	}
	edited.commitUnits(0, edited.marked[:edited.markedLength])
	edited.markedLength = 0
}

// validAttributesForMarkedText is the content views'
// validAttributesForMarkedText: none, since the field draws no marked text.
func validAttributesForMarkedText(_, _ uintptr) uintptr { return noAttributes }

// attributedSubstring is the content views'
// attributedSubstringForProposedRange:actualRange:: nil, since the client
// keeps no text.
func attributedSubstring(_, _, _, _, _ uintptr) uintptr { return 0 }

// insertText is the content views' insertText:replacementRange:, text
// committed: it takes back the committed text the replacement, of location
// and length, covers, as press-and-hold replaces the letter held, ends what
// an input method marked, which text replaces, and commits text, an
// NSString or an NSAttributedString, a character at a time. Text replacing
// none types the key Interpret handed the text input system, and text
// replacing some makes the key an input method's.
func insertText(view, _, text, location, length uintptr) {
	edited := fieldOf(view)
	if edited == nil {
		return
	}
	if location == nsNotFound {
		edited.typed = true
	} else {
		edited.taken = true
	}
	edited.erase(nsRange{location: location, length: length})
	edited.markedLength = 0
	plain := plainString(text)
	var high uint16
	for start, length := 0, int(send(plain, selLength)); start < length; start += len(insertedUnits) {
		high = edited.commitUnits(high, insertedUnits[:copyUnits(plain, start, insertedUnits[:])])
	}
}

// insertedUnits is where insertText reads the text committed, a piece at a
// time.
var insertedUnits [maxMarkedLength]uint16

// characterIndexForPoint is the content views' characterIndexForPoint:: no
// character, since the client keeps no text.
func characterIndexForPoint(_, _ uintptr, _ cgPoint) uintptr { return nsNotFound }

// The storage firstRectForCharacterRange: converts its rect through and
// copies the actual range from.
var (
	textRectArgument cgRect
	actualRange      nsRange
)

// firstRectForCharacterRange is the content views'
// firstRectForCharacterRange:actualRange:, where an input method places its
// candidates and press-and-hold its accents: the edited field's area from
// its cursor to its right edge, on the screen, the range asked taken whole.
func firstRectForCharacterRange(view, _, location, length, actual uintptr) cgRect {
	if actual != 0 {
		actualRange = nsRange{location: location, length: length}
		words[0], words[1], words[2] = actual, uintptr(unsafe.Pointer(&actualRange)), unsafe.Sizeof(actualRange)
		call(memoryCopy, 3)
	}
	edited := fieldOf(view)
	if edited == nil {
		return cgRect{}
	}
	bounds := invokeBounds.rectOf(view)
	textRectArgument = cgRect{
		origin: cgPoint{x: edited.x + edited.cursor, y: bounds.size.height - edited.y - edited.height},
		size:   cgSize{width: max(edited.width-edited.cursor, 0), height: edited.height},
	}
	invokeConvertRectToScreen.set(2, unsafe.Pointer(&textRectArgument))
	return invokeConvertRectToScreen.rectOf(edited.window)
}

// doCommandBySelector is the content views' doCommandBySelector:, a key the
// text system binds to a command, as Return or Backspace, or to noop: where
// to none: it notes the key Interpret handed the text input system typed,
// and does nothing more, since the pump reports the key itself, and so it
// reaches no responder that beeps.
func doCommandBySelector(view, _, _ uintptr) {
	if edited := fieldOf(view); edited != nil {
		edited.typed = true
	}
}

// plainString answers text, an NSString or an NSAttributedString, as an
// NSString.
func plainString(text uintptr) uintptr {
	if boolResult(send1(text, selIsKindOfClass, classNSAttributedString)) {
		return send(text, selString)
	}
	return text
}

// copyUnits copies the UTF-16 code units of text, an NSString, from start
// into units, as many as fit, and answers how many it copied.
func copyUnits(text uintptr, start int, units []uint16) int {
	length := max(min(int(send(text, selLength))-start, len(units)), 0)
	if length > 0 {
		send3(text, selGetCharactersRange, uintptr(unsafe.Pointer(&units[0])), uintptr(start), uintptr(length))
	}
	return length
}

// erase takes back the committed text replacement covers, keeping an Erased
// for each of its characters, from the last, where replacement names a
// location.
func (f *field) erase(replacement nsRange) {
	if replacement.location == nsNotFound || replacement.location >= f.committed {
		return
	}
	erased := min(replacement.location+replacement.length, f.committed) - replacement.location
	for range erased {
		typed = append(typed, Typed{Window: f.window, Erased: true})
	}
	f.committed -= erased
}

// commitUnits commits units, the next UTF-16 code units of the text
// committed into f, a character at a time, after high, the high surrogate
// before them or 0, and answers the high surrogate the next units follow, or
// 0: a character is kept once whole.
func (f *field) commitUnits(high uint16, units []uint16) uint16 {
	for _, unit := range units {
		char := rune(unit)
		switch {
		case high != 0:
			char, high = utf16.DecodeRune(rune(high), char), 0
		case utf16.IsSurrogate(char):
			high = unit
			continue
		}
		typed = append(typed, Typed{Window: f.window, Char: char})
	}
	f.committed += uintptr(len(units))
	return high
}
