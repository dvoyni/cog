//go:build amd64 || arm64

package appkit

import (
	"math"
	"slices"
	"testing"
	"unsafe"

	"github.com/ebitengine/purego"
)

// editedWindow opens a hidden window with a text field edited in it, for
// run, on the main thread, and closes it after, with what it committed
// cleared before and after.
func editedWindow(t *testing.T, run func(window Window, view uintptr)) {
	t.Helper()
	onMainThread(t, func() {
		window, err := OpenWindow(1, "appkit test", 200, 100, true)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		defer ClearTyped()
		window.SetEdited(true)
		ClearTyped()
		run(window, send(window.window, selContentView))
	})
}

// pumpKeys reads every event pending, handing each key going down to w's
// view as the plugin's pump does while a field is edited there.
func pumpKeys(w Window) {
	pool := PushPool()
	defer PopPool(pool)
	for event := NextEvent(); event != 0; event = NextEvent() {
		if TypeOf(event) == EventKeyDown {
			w.Interpret(event)
		}
	}
}

// typedText answers what the text input committed, as the pump takes it.
func typedText() []Typed { return slices.Clone(TypedText()) }

// insert sends view insertText:replacementRange: with text, as the text
// input system does.
func insert(view uintptr, text string, replacement nsRange) {
	pool := PushPool()
	defer PopPool(pool)
	startText()
	send3(view, selInsertText, nsString(text), replacement.location, replacement.length)
}

// rangeOf answers what view answers to selector, a message answering an
// NSRange, in the two registers it comes back in.
func rangeOf(view, selector uintptr) nsRange {
	location, length, _ := purego.SyscallN(msgSend, view, selector)
	return nsRange{location: location, length: length}
}

func TestTextPostedIntoAFieldEditedIsCommittedACharacterAtATime(t *testing.T) {
	var typed []Typed
	var window uintptr
	editedWindow(t, func(edited Window, _ uintptr) {
		window = edited.window
		if err := PostText(edited, "a😀"); err != nil {
			t.Error(err)
		}
		pumpKeys(edited)
		typed = typedText()
	})

	want := []Typed{{Window: window, Char: 'a'}, {Window: window, Char: '😀'}}
	if !slices.Equal(typed, want) {
		t.Errorf("the text posted committed %+v, want %+v", typed, want)
	}
}

func TestAKeyPostedTypingNothingCommitsNothing(t *testing.T) {
	var typed []Typed
	editedWindow(t, func(edited Window, _ uintptr) {
		if err := PostKey(edited, EventKeyDown, 0x0E, 0, false, TypesNothing); err != nil {
			t.Error(err)
		}
		pumpKeys(edited)
		typed = typedText()
	})

	if len(typed) != 0 {
		t.Errorf("a key posted typing nothing committed %+v, want nothing", typed)
	}
}

func TestAReplacementTakesBackTheTextCommittedItCovers(t *testing.T) {
	var typed []Typed
	var window uintptr
	var selected nsRange
	editedWindow(t, func(edited Window, view uintptr) {
		window = edited.window
		// Press-and-hold replaces the letter held with the accent chosen.
		insert(view, "e", nsRange{location: nsNotFound})
		insert(view, "é", nsRange{location: 0, length: 1})
		selected = rangeOf(view, selSelectedRange)
		typed = typedText()
	})

	want := []Typed{{Window: window, Char: 'e'}, {Window: window, Erased: true}, {Window: window, Char: 'é'}}
	if !slices.Equal(typed, want) {
		t.Errorf("the accent replacing the letter held committed %+v, want %+v", typed, want)
	}
	if selected != (nsRange{location: 1}) {
		t.Errorf("after the replacement the selected range is %+v, want the empty range after the one character", selected)
	}
}

func TestMarkedTextIsCommittedOnlyAsTheInputMethodCommitsIt(t *testing.T) {
	var typed, typedWhileMarked []Typed
	var window uintptr
	var markedWhileMarked, markedAfter bool
	var marked, selected nsRange
	editedWindow(t, func(edited Window, view uintptr) {
		window = edited.window
		setMarked := newInvocation(contentViewClass, selSetMarkedText)
		defer Release(uintptr(setMarked))
		pool := PushPool()
		defer PopPool(pool)
		startText()
		composition := nsString("にほn")
		chosen, notFound := nsRange{location: 3}, nsRange{location: nsNotFound}
		setMarked.set(2, unsafe.Pointer(&composition))
		setMarked.set(3, unsafe.Pointer(&chosen))
		setMarked.set(4, unsafe.Pointer(&notFound))
		setMarked.invoke(view)
		markedWhileMarked = boolResult(send(view, selHasMarkedText))
		marked, selected = rangeOf(view, selMarkedRange), rangeOf(view, selSelectedRange)
		typedWhileMarked = typedText()

		insert(view, "日本", notFound)
		markedAfter = boolResult(send(view, selHasMarkedText))
		typed = typedText()
	})

	if !markedWhileMarked || marked != (nsRange{length: 3}) || selected != (nsRange{location: 3}) || len(typedWhileMarked) != 0 {
		t.Errorf("while the input method marks text the view has marked text %v, of %+v, selecting %+v, having committed %+v, want marked text of the 3 code units, selecting the empty range after them, nothing committed",
			markedWhileMarked, marked, selected, typedWhileMarked)
	}
	want := []Typed{{Window: window, Char: '日'}, {Window: window, Char: '本'}}
	if markedAfter || !slices.Equal(typed, want) {
		t.Errorf("the commit left marked text %v and committed %+v, want none and %+v", markedAfter, typed, want)
	}
}

func TestTheFirstRectIsTheEditedAreaFromItsCursorOnTheScreen(t *testing.T) {
	var x, y, width, height float64
	var actual nsRange
	editedWindow(t, func(edited Window, view uintptr) {
		edited.SetEditedArea(40, 60, 120, 24, 30)
		x, y, width, height = edited.FirstRect()

		asked, actualAddress := nsRange{location: 3, length: 2}, uintptr(unsafe.Pointer(&actual))
		firstRect := newInvocation(contentViewClass, selFirstRectForCharacterRange)
		defer Release(uintptr(firstRect))
		firstRect.set(2, unsafe.Pointer(&asked))
		firstRect.set(3, unsafe.Pointer(&actualAddress))
		firstRect.invoke(view)
	})

	if math.Abs(x-70) > 0.01 || math.Abs(y-60) > 0.01 || math.Abs(width-90) > 0.01 || math.Abs(height-24) > 0.01 {
		t.Errorf("the first rect, read back into window space, is at %v,%v of %vx%v, want the area from its cursor on, at 70,60 of 90x24", x, y, width, height)
	}
	if actual != (nsRange{location: 3, length: 2}) {
		t.Errorf("the actual range answered is %+v, want the range asked, {3 2}", actual)
	}
}
