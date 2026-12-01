package ui_test

import (
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// pressFieldAt presses the left button at x units from the left of the field, on its line.
func (h *fieldHarness) pressFieldAt(x float32, line int) {
	h.movePointerOverField(x, line)
	h.KeyboardMouse().PressKey(h.window, input.KeyMouseLeft)
}

// movePointerOverField moves the pointer to x units from the left of the field, on its line.
func (h *fieldHarness) movePointerOverField(x float32, line int) {
	box, _ := h.Rect(fieldID)
	lineHeight := box.Height / float32(strings.Count(h.params.Text, "\n")+1)
	h.KeyboardMouse().MovePointer(h.window, platform.Point{X: box.X + x, Y: box.Y + (float32(line)+0.5)*lineHeight})
}

// clickFieldAt clicks the field where pressFieldAt presses it.
func (h *fieldHarness) clickFieldAt(x float32, line int) {
	h.pressFieldAt(x, line)
	h.KeyboardMouse().ReleaseKey(h.window, input.KeyMouseLeft)
}

func TestAPressPlacesTheCaretInTheTextAsItIsAligned(t *testing.T) {
	const start, end = canvas.TextAlignStart, canvas.TextAlignEnd
	letter := layOutTexts(t, canvas.Text{String: "a"})[0].Size().X
	for _, test := range []struct {
		name      string
		text      string
		alignment canvas.TextAlign
		x         float32
		line      int
		want      string
	}{
		{"before a letter's middle", "aaaa", start, 1.4 * letter, 0, "1-1"},
		{"past it", "aaaa", start, 1.6 * letter, 0, "2-2"},
		{"behind the text", "aaaa", start, 95, 0, "4-4"},
		{"to its end", "aaaa", end, 100 - 1.1*letter, 0, "3-3"},
		{"before the text", "aaaa", end, 1, 0, "0-0"},
		{"centred", "aaaa", canvas.TextAlignCenter, 50 - 1.1*letter, 0, "1-1"},
		{"right to left", rightToLeftMark + "aa", start, 100 - 0.9*letter, 0, "4-4"},
		{"right to left, at its left", rightToLeftMark + "aa", start, 1, 0, "5-5"},
		{"the second line", "aaaa\naa", start, 0.9 * letter, 1, "6-6"},
		{"behind the first line", "aaaa\naa", start, 95, 0, "4-4"},
		{"no text", "", start, 50, 0, "0-0"},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newFieldHarness(t, nil, ui.TextParams{Text: test.text, Alignment: test.alignment}, nil)
			h.pressFieldAt(test.x, test.line)
			if got := h.findSelection(); got != test.want {
				t.Errorf("selected is %s, want %s", got, test.want)
			}
		})
	}
}

func TestTheMouseSelects(t *testing.T) {
	const text = "one two, ét"
	layout := layOutTexts(t, canvas.Text{String: text})[0]
	place := func(cluster int) float32 { return layout.ClusterPosition(cluster).X }
	h := newFieldHarness(t, nil, ui.TextParams{Text: text}, nil)
	for _, step := range []struct {
		doing string
		do    func()
		want  string
	}{
		{"pressed", func() { h.pressFieldAt(place(2), 0) }, "2-2"},
		{"dragged", func() { h.movePointerOverField(place(6), 0) }, "2-6"},
		{"dragged on", func() { h.movePointerOverField(place(10), 0) }, "2-11"},
		{"dragged off the field", func() { h.movePointerOverField(-200, 5) }, "2-0"},
		{"released", func() { h.KeyboardMouse().ReleaseKey(h.window, input.KeyMouseLeft) }, "2-0"},
		{"moved", func() { h.movePointerOverField(place(5), 0) }, "2-0"},
		{"clicked", func() { h.clickFieldAt(place(5), 0) }, "5-5"},
		{"clicked with Shift", func() {
			h.KeyboardMouse().PressKey(h.window, input.KeyRightShift)
			h.clickFieldAt(place(3), 0)
			h.KeyboardMouse().ReleaseKey(h.window, input.KeyRightShift)
		}, "5-3"},
		// A Shift whose key no window was told of is held too.
		{"clicked with Shift elsewhere", func() {
			h.KeyboardMouse().SetModifiers(input.ModifierShift)
			h.clickFieldAt(place(7), 0)
			h.KeyboardMouse().SetModifiers(0)
		}, "5-7"},
		{"clicked without it", func() { h.clickFieldAt(place(1), 0) }, "1-1"},
		{"clicked again", func() { h.clickFieldAt(place(1), 0) }, "0-3"},
		{"and a third time", func() { h.clickFieldAt(place(1), 0) }, "0-12"},
		{"clicked twice elsewhere", func() {
			h.clickFieldAt(place(5), 0)
			h.clickFieldAt(place(5), 0)
		}, "4-7"},
		{"pressed a third time there", func() { h.pressFieldAt(place(5), 0) }, "0-12"},
		{"released", func() { h.KeyboardMouse().ReleaseKey(h.window, input.KeyMouseLeft) }, "0-12"},
		{"clicked twice behind a comma", func() {
			h.clickFieldAt(place(8)+1, 0)
			h.clickFieldAt(place(8)+1, 0)
		}, "4-7"},
	} {
		step.do()
		if got := h.findSelection(); got != step.want {
			t.Errorf("%s: selected is %s, want %s", step.doing, got, step.want)
		}
	}
}

func TestADragSelectsFromLineToLine(t *testing.T) {
	letter := layOutTexts(t, canvas.Text{String: "a"})[0].Size().X
	h := newFieldHarness(t, nil, ui.TextParams{Text: "aaaa\naaaa"}, nil)
	h.pressFieldAt(1.1*letter, 0)
	h.movePointerOverField(2.1*letter, 1)
	if got := h.findSelection(); got != "1-7" {
		t.Errorf("selected is %s", got)
	}
	h.movePointerOverField(2.1*letter, 0)
	if got := h.findSelection(); got != "1-2" {
		t.Errorf("back on the first line, selected is %s", got)
	}
}

// The word is found from the character the pointer is inside, whichever half of it, and not from the
// place a press there puts the caret, here the next word's start.
func TestTwoClicksSelectTheWordUnderThePointer(t *testing.T) {
	const text = "aa bb"
	layout := layOutTexts(t, canvas.Text{String: text})[0]
	h := newFieldHarness(t, nil, ui.TextParams{Text: text}, nil)
	for _, want := range []string{"3-3", "0-2"} {
		h.clickFieldAt(layout.ClusterPosition(3).X-0.5, 0)
		if got := h.findSelection(); got != want {
			t.Errorf("selected is %s, want %s", got, want)
		}
	}
}

func TestADragPastAFieldsSideSelectsOnAsTimePasses(t *testing.T) {
	text := strings.Repeat("word ", 40)
	h := newFieldHarness(t, nil, ui.TextParams{Text: text}, nil)
	h.pressFieldAt(1, 0)
	h.movePointerOverField(150, 0)
	h.Step()
	atSide := h.findSelection()
	for range 10 {
		h.Step()
	}
	if got := h.findSelection(); got == atSide || !strings.HasPrefix(got, "0-") {
		t.Errorf("selected is %s, and %s as the pointer got there", got, atSide)
	}
	h.KeyboardMouse().ReleaseKey(h.window, input.KeyMouseLeft)
	released := h.findSelection()
	h.Step()
	if got := h.findSelection(); got != released {
		t.Errorf("released, selected is %s, want %s still", got, released)
	}
}

func TestAFieldOfASizeBelowZeroIsPressed(t *testing.T) {
	h := newFieldHarness(t, &ui.Config{DoubleClickTime: time.Minute}, ui.TextParams{Text: "abc", Size: -1},
		func(field element) element { return field.Height(20) })
	for _, want := range []string{"3-3", "0-3", "0-3"} {
		h.clickFieldAt(5, 0)
		if got := h.findSelection(); got != want {
			t.Errorf("selected is %s, want %s", got, want)
		}
	}
}
