package ui_test

import (
	"fmt"
	"reflect"
	"runtime"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// newMultilineHarness answers a field harness whose field is multi-line, set up by set where that is
// not nil, edited, with its caret at the end of its text.
func newMultilineHarness(t *testing.T, params ui.TextParams, set func(field element) element) *fieldHarness {
	t.Helper()
	h := newFieldHarness(t, &ui.Config{SteadyCaret: true}, params, func(field element) element {
		field = field.Multiline()
		if set != nil {
			field = set(field)
		}
		return field
	})
	h.Click(fieldID)
	h.Step()
	if runtime.GOOS == "darwin" {
		h.tapWith(input.KeyDown, input.KeyLeftSuper)
	} else {
		h.tapWith(input.KeyEnd, input.KeyLeftControl)
	}
	h.Step()
	return h
}

// expectCaretAt fails the test unless the caret is all that was drawn as a shape, within a unit of
// (x, y), and height high.
func (h *fieldHarness) expectCaretAt(doing string, x, y, height float32) {
	h.t.Helper()
	carets := h.findCarets()
	if len(carets) != 1 {
		h.t.Errorf("%s: drew %+v, want a caret alone", doing, carets)
		return
	}
	rect := carets[0].Rect
	for _, apart := range [...]float32{rect.X - x, rect.Y - y, rect.Height - height} {
		if apart < -1 || apart > 1 {
			h.t.Errorf("%s: the caret is at %v, want it at (%v, %v), %v high", doing, rect, x, y, height)
			return
		}
	}
}

func TestAMultilineFieldsTextWrapsAsALabelsDoesAndLiesAtItsTop(t *testing.T) {
	for _, alignment := range []canvas.TextAlign{canvas.TextAlignStart, canvas.TextAlignCenter, canvas.TextAlignEnd} {
		params := ui.TextParams{
			Text: "a text that wraps in it\nand breaks", Size: 12, Color: green, Alignment: alignment,
			LineHeight: 1.5, Profile: canvas.Outline(2, blue),
		}
		wrapped := params
		wrapped.WordWrapping = true
		h := newHarness(t)
		h.Declare(func(tree tree) {
			tree.Add(0,
				tree.TextField(1, params).Multiline().Width(100),
				tree.Label(wrapped).ID(2).Width(100).Left(100),
				tree.TextField(3, params).Multiline().Width(100).Left(200).Height(200),
			)
		})
		h.Step()
		field, _ := h.Rect(1)
		label, _ := h.Rect(2)
		if field.Size() != label.Size() || field.Height < 50 {
			t.Errorf("the field is at %v, and a label at %v", field, label)
		}
		texts := expectTexts(t, h, 3)
		top := func(text canvas.Text) float32 { return text.Transform.TransformPoint(m.Vec2{}).Y }
		// The label is whole pixels high, and its text centred in that.
		for _, index := range [...]int{0, 2} {
			if apart := top(texts[index]) - top(texts[1]); apart < -0.5 || apart > 0.5 {
				t.Errorf("the text of field %d is drawn as %+v, want it at its top, as %+v", index, texts[index], texts[1])
			}
			texts[index].Transform = texts[1].Transform
			if !reflect.DeepEqual(texts[index], texts[1]) {
				t.Errorf("the text of field %d is drawn as %+v, want a label's, %+v", index, texts[index], texts[1])
			}
		}
	}
}

func TestAMultilineFieldSitsOnItsFirstLinesBaseline(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Horizontal(
			tree.Label(ui.TextParams{Text: "Note"}).ID(1),
			tree.TextField(2, ui.TextParams{Text: "a\nb"}).Multiline().Width(50).Height(200),
		).ChildrenAlignmentY(ui.AlignBaseline))
	})
	h.Step()
	label, _ := h.Rect(1)
	field, _ := h.Rect(2)
	if apart := label.Y - field.Y; apart < -1 || apart > 1 {
		t.Errorf("the label lies at %v, and the field at %v", label, field)
	}
}

func TestAMultilineFieldGrowsAsItIsTypedIntoAndThenScrolls(t *testing.T) {
	h := newMultilineHarness(t, ui.TextParams{}, func(field element) element { return field.MaxHeight(60) })
	line := layOutTexts(t, canvas.Text{String: ""})[0].Size().Y
	expectRect(t, h.Harness, fieldID, m.Rect{X: 100, Y: 50, Width: 100, Height: roundUpAt(1, line)})
	h.expectCaretAt("with nothing", 100, 50, line)
	for range 5 {
		h.tap(input.KeyEnter)
		h.Step()
	}
	if want := strings.Repeat("\n", 5); h.params.Text != want || h.editedID != fieldID {
		t.Errorf("the text is %q, and edited is %d (one is: %v)", h.params.Text, h.editedID, h.isEditing)
	}
	expectRect(t, h.Harness, fieldID, m.Rect{X: 100, Y: 50, Width: 100, Height: 60})
	h.expectCaretAt("at the end", 100, 110-line, line)
	for range 5 {
		h.tap(input.KeyUp)
	}
	h.Step()
	h.expectCaretAt("at the start", 100, 50, line)
	// The wheel leaves the caret where it is, out of sight.
	h.scroll(500)
	if carets := h.findCarets(); len(carets) != 0 {
		t.Errorf("scrolled away from the caret, drew %+v", carets)
	}
	h.Type(fieldID, "x")
	h.Step()
	width := layOutTexts(t, canvas.Text{String: "x"})[0].Size().X
	h.expectCaretAt("typed at", 100+width, 50, line)
}

// scroll turns the wheel over the field by points, down where positive, and steps.
func (h *fieldHarness) scroll(points float32) {
	h.KeyboardMouse().MovePointer(h.window, platform.Point{X: 150, Y: 60})
	h.Step()
	h.KeyboardMouse().Scroll(h.window, platform.Point{Y: points}, false)
	h.Step()
}

func TestAMultilineFieldsCaretIsMovedWithItsText(t *testing.T) {
	h := newMultilineHarness(t, ui.TextParams{Text: strings.Repeat("a\n", 9) + "a"}, func(field element) element { return field.MaxHeight(100) })
	before := h.findCarets()
	h.scroll(-10)
	after := h.findCarets()
	if len(before) != 1 || len(after) != 1 || after[0].Rect.Y != before[0].Rect.Y+10 {
		t.Errorf("the caret was drawn as %+v, and then as %+v, want it ten lower", before, after)
	}
}

func TestShiftBreaksTheLineOfAFieldEnterSubmits(t *testing.T) {
	h := newMultilineHarness(t, ui.TextParams{Text: "a"}, func(field element) element { return field.SubmitOnEnter() })
	h.tapWith(input.KeyEnter, input.KeyLeftShift)
	h.stepAndExpect("a\n", "edit")
	h.tap(input.KeyNumpadEnter)
	h.stepAndExpect("a\n", "submit", "end", "out")
}

// The lines are of words of three letters, two of them to a line.
func TestTheKeyboardMovesByTheLinesOfAMultilineField(t *testing.T) {
	const text = "aaa aaa aaa aaa\nb"
	layouts := layOutTexts(t, canvas.Text{String: "aaa aaa"}, canvas.Text{String: "b"})
	h := newMultilineHarness(t, ui.TextParams{Text: text}, func(field element) element {
		return field.Width(layouts[0].Size().X + 2)
	})
	line := layouts[0].Size().Y
	h.expectCaretAt("at the end", 100+layouts[1].Size().X, 50+2*line, line)
	for _, move := range []struct {
		doing string
		do    func()
		want  string
	}{
		{"up", func() { h.tap(input.KeyUp) }, "9-9"},
		{"home", func() { h.tap(input.KeyHome) }, "8-8"},
		{"end", func() { h.tap(input.KeyEnd) }, "15-15"},
		{"up from the end", func() { h.tap(input.KeyUp) }, "7-7"},
		{"end there", func() { h.tap(input.KeyEnd) }, "7-7"},
		{"down to a short line", func() { h.tap(input.KeyDown); h.tap(input.KeyDown) }, "17-17"},
		{"with Shift to its place", func() { h.tapWith(input.KeyUp, input.KeyLeftShift) }, "17-15"},
		{"home with Shift", func() { h.tapWith(input.KeyHome, input.KeyLeftShift) }, "17-8"},
	} {
		move.do()
		if got := h.findSelection(); got != move.want {
			t.Errorf("%s: selected is %s, want %s", move.doing, got, move.want)
		}
	}
	// A stretch on each of two lines.
	if drawn := h.findSelections(); len(drawn) != 2 || drawn[1].Rect.Y < drawn[0].Rect.Y+line-1 {
		t.Errorf("the selection is drawn as %+v", drawn)
	}
}

// Nothing breaks a line of one word but its length.
func TestTheKeyboardMovesByLinesThatWrapWithNoSpace(t *testing.T) {
	ten := layOutTexts(t, canvas.Text{String: strings.Repeat("a", 10)})[0].Size()
	h := newMultilineHarness(t, ui.TextParams{Text: strings.Repeat("a", 25)}, func(field element) element {
		return field.Width(ten.X + 2)
	})
	for _, move := range []struct {
		doing string
		do    func()
		want  string
	}{
		{"home", func() { h.tap(input.KeyHome) }, "20-20"},
		{"up", func() { h.tap(input.KeyUp) }, "10-10"},
		{"end with Shift", func() { h.tapWith(input.KeyEnd, input.KeyLeftShift) }, "10-20"},
		{"left twice", func() { h.tap(input.KeyLeft); h.tap(input.KeyLeft) }, "9-9"},
		{"down", func() { h.tap(input.KeyDown) }, "19-19"},
		{"up again", func() { h.tap(input.KeyUp) }, "9-9"},
		{"down to the last", func() { h.tap(input.KeyDown); h.tap(input.KeyDown) }, "25-25"},
		{"up from the last", func() { h.tap(input.KeyUp) }, "19-19"},
	} {
		move.do()
		if got := h.findSelection(); got != move.want {
			t.Errorf("%s: selected is %s, want %s", move.doing, got, move.want)
		}
	}
}

func TestALineOfAMultilineFieldThatReadsRightToLeftEndsAtItsLeft(t *testing.T) {
	const text = rightToLeftMark + "ab\ncd"
	h := newMultilineHarness(t, ui.TextParams{Text: text}, nil)
	line := layOutTexts(t, canvas.Text{String: ""})[0].Size().Y
	h.tap(input.KeyUp)
	h.tap(input.KeyHome)
	if got := h.findSelection(); got != "0-0" {
		t.Errorf("at its start, selected is %s", got)
	}
	h.expectCaretAt("at its start", 199, 50, line)
	h.tap(input.KeyEnd)
	if got := h.findSelection(); got != fmt.Sprint(len(rightToLeftMark)+2, "-", len(rightToLeftMark)+2) {
		t.Errorf("at its end, selected is %s", got)
	}
}

// Of the lines, each of a byte and a break, the field shows three whole.
func TestThePageKeysMoveByTheLinesThatShow(t *testing.T) {
	line := layOutTexts(t, canvas.Text{String: ""})[0].Size().Y
	for _, height := range [...]float32{3 * line, 3.9 * line} {
		h := newMultilineHarness(t, ui.TextParams{Text: strings.Repeat("a\n", 9) + "a"}, func(field element) element {
			return field.Height(height)
		})
		for _, move := range []struct {
			doing string
			do    func()
			want  string
		}{
			{"up", func() { h.tap(input.KeyPageUp) }, "13-13"},
			{"up with Shift", func() { h.tapWith(input.KeyPageUp, input.KeyLeftShift) }, "13-7"},
			{"down", func() { h.tap(input.KeyPageDown) }, "13-13"},
			{"down to the last line", func() { h.tap(input.KeyPageDown); h.tap(input.KeyPageDown) }, "19-19"},
		} {
			move.do()
			if got := h.findSelection(); got != move.want {
				t.Errorf("%v high, %s: selected is %s, want %s", height, move.doing, got, move.want)
			}
		}
	}
}

// The mark, which is of no width, has two places at one.
func TestAPageFromTheOnlyLineLeavesTheCaretWhereItIs(t *testing.T) {
	h := newMultilineHarness(t, ui.TextParams{Text: rightToLeftMark + "ab"}, nil)
	for _, offset := range [...]int{0, len(rightToLeftMark), len(rightToLeftMark) + 1, len(rightToLeftMark) + 2} {
		for _, key := range [...]input.Key{input.KeyPageUp, input.KeyPageDown} {
			h.request = func(tree tree) { tree.SetSelection(fieldID, offset, offset) }
			h.Step()
			h.tap(key)
			if got, want := h.findSelection(), fmt.Sprint(offset, "-", offset); got != want {
				t.Errorf("key %v at %s: selected is %s", key, want, got)
			}
		}
	}
}

// What is not drawn is edited all the same.
func TestAMultilineFieldOfASizeBelowZeroIsEdited(t *testing.T) {
	h := newMultilineHarness(t, ui.TextParams{Text: "ab\ncd", Size: -1}, func(field element) element { return field.Height(20) })
	for _, key := range [...]input.Key{input.KeyLeft, input.KeyUp, input.KeyDown, input.KeyPageUp, input.KeyPageDown} {
		h.tap(key)
		h.Step()
	}
	if runtime.GOOS != "darwin" && h.selection != "4-4" {
		t.Errorf("selected is %s", h.selection)
	}
	h.tap(input.KeyHome)
	h.tap(input.KeyEnter)
	h.stepAndExpect("ab\n\ncd", "edit")
	expectTexts(t, h.Harness, 0)
}

func TestAMultilineFieldsParamsForAStateWrapWhateverTheySay(t *testing.T) {
	h := newMultilineHarness(t, ui.TextParams{Text: "a text that wraps in its field"}, func(field element) element {
		return field.TextStateParams(ui.VisualStateFlagEditing, ui.TextParams{Color: red, Markup: true})
	})
	if drawn := expectTexts(t, h.Harness, 1)[0]; drawn.WrapWidth == 0 || drawn.Markup || drawn.Tint != red {
		t.Errorf("the text is drawn as %+v", drawn)
	}
}

// A drag below the field selects on from line to line, the faster the shorter Config has its time.
func TestADragBelowAMultilineFieldSelectsOnAsTimePasses(t *testing.T) {
	selected := map[time.Duration]int{}
	for _, scrollTime := range [...]time.Duration{0, 50 * time.Millisecond} {
		h := newFieldHarness(t, &ui.Config{TextDragScrollTime: scrollTime}, ui.TextParams{Text: strings.Repeat("\n", 99)}, func(field element) element {
			return field.Multiline().Height(60)
		})
		h.KeyboardMouse().MovePointer(h.window, platform.Point{X: 110, Y: 55})
		h.KeyboardMouse().PressKey(h.window, input.KeyMouseLeft)
		h.KeyboardMouse().MovePointer(h.window, platform.Point{X: 110, Y: 130})
		for range 30 {
			h.Step()
		}
		var to int
		if _, err := fmt.Sscanf(h.findSelection(), "0-%d", &to); err != nil {
			t.Errorf("selected is %s", h.selection)
		}
		selected[scrollTime] = to
	}
	if slow, fast := selected[0], selected[50*time.Millisecond]; slow < 4 || fast < 2*slow {
		t.Errorf("%d lines are selected by default, and %d at four times the speed", slow, fast)
	}
}
