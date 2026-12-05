package plugin_test

import (
	"slices"
	"strconv"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/cmd/uidemo/plugin"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// configuredPlugin is the demo's plugin, initialized with a config in place of the
// kernel's, which the harness fills for its own plugins alone. initError takes what
// Init answered.
type configuredPlugin struct {
	*plugin.Plugin
	config    *plugin.Config
	initError *error
}

func (p configuredPlugin) Init(configurator *kernel.Configurator, _ any) error {
	err := p.Plugin.Init(configurator, p.config)
	if p.initError != nil {
		*p.initError = err
		return nil
	}
	return err
}

// newScreenHarness answers a harness showing screen, its window open.
func newScreenHarness(t *testing.T, screen string) (*uitest.Harness[plugin.ElementID], platform.Window) {
	t.Helper()
	h := uitest.NewHarness[plugin.ElementID](t)
	h.Spawn(nil, nil, nil, configuredPlugin{Plugin: plugin.NewPlugin(), config: &plugin.Config{Screen: screen}})
	return h, h.OpenWindow(platform.Size{Width: 960, Height: 640})
}

// stepGlide steps until what glides is where it is headed.
func stepGlide(h *uitest.Harness[plugin.ElementID]) {
	for range 10 {
		h.Step()
	}
}

// tapKey presses key in window and releases it, for the next update.
func tapKey(h *uitest.Harness[plugin.ElementID], window platform.Window, key input.Key) {
	h.KeyboardMouse().PressKey(window, key)
	h.KeyboardMouse().ReleaseKey(window, key)
}

// findScrollPositions answers where the scroll areas of the last frame are.
func findScrollPositions(h *uitest.Harness[plugin.ElementID]) map[plugin.ElementID]m.Vec2 {
	positions := map[plugin.ElementID]m.Vec2{}
	inspections := h.Inspections()
	for _, tree := range inspections[len(inspections)-1].Trees {
		for index := range tree.Elements {
			element := &tree.Elements[index]
			if area, ok := element.ScrollArea.Get(); ok {
				id, _ := element.ID.Get()
				positions[id] = area.Position
			}
		}
	}
	return positions
}

func TestEachScreenShowsWithNoReport(t *testing.T) {
	for _, screen := range []string{"", "panels", "images", "states", "labels", "buttons", "drags", "hovers", "tooltips", "focus", "dialogs", "settings", "textfields", "passwords", "multiline", "scrolling", "coasting", "scrollbars", "inspection"} {
		t.Run(screen, func(t *testing.T) {
			h, _ := newScreenHarness(t, screen)

			h.Step()
			h.Step()

			frames := h.Frames()
			cameras := frames[len(frames)-1].Cameras
			if len(cameras) == 0 || len(cameras[len(cameras)-1].Batches) == 0 {
				t.Errorf("the screen was drawn through %+v, want entries drawn", cameras)
			}
		})
	}
}

func TestAScreenThereIsNotFailsInit(t *testing.T) {
	var initError error
	h := uitest.NewHarness[plugin.ElementID](t)
	h.Spawn(nil, nil, nil, configuredPlugin{Plugin: plugin.NewPlugin(), config: &plugin.Config{Screen: "no such"}, initError: &initError})

	if initError == nil {
		t.Error("Init answered no error")
	}
}

func TestTheButtonsScreenShowsAClickAtOnce(t *testing.T) {
	h, _ := newScreenHarness(t, "buttons")
	h.Step()
	countBefore := countDrawnEntries(h)
	h.Click(1)

	h.Step()

	// What was told is listed at once.
	if count := countDrawnEntries(h); count <= countBefore {
		t.Errorf("the frame of the click drew %d entries, and the one before %d", count, countBefore)
	}
}

func TestTheScrollingScreensButtonsScroll(t *testing.T) {
	const addButtonID, lastRowID = 103, 321
	h, _ := newScreenHarness(t, "scrolling")
	h.Step()
	if _, found := h.Rect(lastRowID); found {
		t.Fatal("the row is there before it is added")
	}
	h.Click(addButtonID)

	stepGlide(h)

	list, _ := h.Rect(200)
	row, _ := h.Rect(lastRowID)
	if row.Height == 0 || row.Max().Y > list.Max().Y || row.Max().Y < list.Max().Y-20 {
		t.Errorf("the row added lies at %+v, and the list at %+v, want it at the list's end", row, list)
	}
}

// The list in the page takes the wheel until its end, and then the page does, which keeps it
// from the strip.
func TestTheScrollingScreensPageTakesTheWheelOfTheListInIt(t *testing.T) {
	const pageID, nestedID, pageStripID = 204, 205, 206
	h, window := newScreenHarness(t, "scrolling")
	h.Step()
	expectMoved := func(id plugin.ElementID, notches float32, want ...plugin.ElementID) {
		t.Helper()
		earlier := findScrollPositions(h)
		rect, _ := h.Rect(id)
		h.KeyboardMouse().MovePointer(window, platform.Point{X: rect.X + 3, Y: rect.Y + 3})
		h.KeyboardMouse().Scroll(window, platform.Point{Y: notches}, true)
		stepGlide(h)
		later := findScrollPositions(h)
		var moved []plugin.ElementID
		for _, id := range []plugin.ElementID{pageID, nestedID, pageStripID} {
			if later[id] != earlier[id] {
				moved = append(moved, id)
			}
		}
		if !slices.Equal(moved, want) {
			t.Errorf("the wheel over %d moved %v, want %v", id, moved, want)
		}
	}
	expectMoved(pageID, 2.5, pageID)
	expectMoved(nestedID, 1, nestedID)
	expectMoved(nestedID, 100, nestedID)
	expectMoved(nestedID, 0.5, pageID)
	expectMoved(pageStripID, 100, pageID)
	expectMoved(pageStripID, 1)
}

// Each coasts on once dragged, and a press then stops it. The draggable panel and the strip
// keep theirs from the list they are in.
func TestTheCoastingScreensContentIsDragged(t *testing.T) {
	const listID, stripID, pictureID, draggedID, buttonID = 1, 2, 3, 4, 5
	for _, test := range []struct {
		id       plugin.ElementID
		movement platform.Point
		// moved is the area that is, zero for none.
		moved plugin.ElementID
	}{
		{draggedID, platform.Point{Y: -10}, 0},
		{stripID, platform.Point{X: -10}, stripID},
		{pictureID, platform.Point{X: -10, Y: -10}, pictureID},
		{buttonID, platform.Point{Y: -10}, listID},
	} {
		h, window := newScreenHarness(t, "coasting")
		h.Step()
		h.Drag(test.id, test.movement)
		h.Step()
		h.Drop()
		h.Step()
		dragged := findScrollPositions(h)
		h.Step()
		h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
		h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
		h.Step()
		stopped := findScrollPositions(h)
		stepGlide(h)
		for id, position := range findScrollPositions(h) {
			if isMoved := position != (m.Vec2{}); isMoved != (id == test.moved) {
				t.Errorf("a drag of %d moved %d to %v", test.id, id, position)
			}
			if id == test.moved && (stopped[id] == dragged[id] || position != stopped[id]) {
				t.Errorf("%d was dragged to %v, stopped at %v and is at %v", id, dragged[id], stopped[id], position)
			}
		}
	}
}

// The list's bar is at its right, its thumb at the top, and a press near its track's end brings the
// list near its own.
func TestTheScrollbarsScreensListIsScrolledByItsBar(t *testing.T) {
	const listID plugin.ElementID = 1
	h, window := newScreenHarness(t, "scrollbars")
	h.Step()
	list, _ := h.Rect(listID)
	x := list.X + list.Width - 11
	h.KeyboardMouse().MovePointer(window, platform.Point{X: x, Y: list.Y + 10})
	h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
	h.KeyboardMouse().MovePointer(window, platform.Point{X: x, Y: list.Y + 11})
	h.Step()
	dragged := findScrollPositions(h)[listID]
	if dragged.Y <= 1 || dragged.Y > 10 {
		t.Errorf("the thumb moved by a point scrolled the list to %v", dragged)
	}
	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
	h.KeyboardMouse().MovePointer(window, platform.Point{X: x, Y: list.Y + list.Height - 10})
	h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
	h.Step()
	if jumped := findScrollPositions(h)[listID]; jumped.Y < 150 {
		t.Errorf("the track's end pressed scrolled the list to %v", jumped)
	}
}

// The button that focuses a cell is clicked, and the keyboard's arrow moves focus on.
func TestTheFocusScreenMovesFocusByAKey(t *testing.T) {
	h, window := newScreenHarness(t, "focus")
	h.Step()
	h.Click(130)
	h.Step()
	if id, found := h.Focused(window); !found || id != 100 {
		t.Fatalf("%d has focus (there is one: %v), want the first cell", id, found)
	}

	for range 2 {
		tapKey(h, window, input.KeyDown)
		h.Step()
	}

	// The first press only shows focus.
	if id, _ := h.Focused(window); id != 103 {
		t.Errorf("%d has focus, want the cell under the first", id)
	}
	h.Click(131)
	h.Step()
	if id, found := h.Focused(window); found {
		t.Errorf("%d has focus, cleared", id)
	}
}

// The IDs are the demo's own, those of the dialogs screen in the order of its constants.
func TestTheDialogsScreenIsPlayedByKeys(t *testing.T) {
	h, window := newScreenHarness(t, "dialogs")
	h.Step()
	expectFocused := func(doing string, want plugin.ElementID) {
		t.Helper()
		h.Step()
		if id, found := h.Focused(window); !found || id != want {
			t.Errorf("%s: %d has focus (there is one: %v), want %d", doing, id, found, want)
		}
	}
	tap := func(key input.Key) { tapKey(h, window, key) }
	expectFocused("opened", 1)
	// The first press only shows focus, and counts nothing.
	tap(input.KeyEnter)
	tap(input.KeyDown)
	expectFocused("moved down", 2)
	tap(input.KeyEnter)
	expectFocused("options pressed", 7)
	tap(input.KeyUp)
	expectFocused("moved up", 6)
	tap(input.KeyEnter)
	expectFocused("reset pressed", 9)
	tap(input.KeyEscape)
	expectFocused("the question dismissed", 6)
	tap(input.KeyEscape)
	expectFocused("the options dismissed", 2)
	tap(input.KeyEscape)
	expectFocused("escape on the menu", 2)
	tap(input.KeyDown)
	tap(input.KeyEnter)
	expectFocused("message pressed", 11)
	tap(input.KeyEscape)
	expectFocused("the message dismissed", 3)

	var kinds []ui.InteractionKind
	for _, told := range slices.Concat(h.Interactions()...) {
		if told.Kind == ui.InteractionClick || told.Kind == ui.InteractionDismiss {
			kinds = append(kinds, told.Kind)
		}
	}
	want := []ui.InteractionKind{
		ui.InteractionClick, ui.InteractionClick, ui.InteractionDismiss, ui.InteractionDismiss, ui.InteractionClick, ui.InteractionDismiss,
	}
	if !slices.Equal(kinds, want) {
		t.Errorf("the clicks and dismissals are %v, want %v", kinds, want)
	}
}

// The IDs are the demo's own: 1 is the name's field, 2 the chat's and 6 the button.
func TestTheTextFieldsScreenIsTypedInto(t *testing.T) {
	h, window := newScreenHarness(t, "textfields")
	h.Step()
	h.Type(1, " and w")
	h.Step()
	if shown := findShownTexts(h); !slices.Contains(shown, "Zoë and w") {
		t.Errorf("the screen shows %q, want the name typed on", shown)
	}
	tap := func(key input.Key) { tapKey(h, window, key) }
	// Keys that play as a gamepad's, or move focus, only type.
	for _, key := range []input.Key{input.KeyDown, input.KeyS, input.KeyPageDown, input.KeyBackspace} {
		tap(key)
		h.Step()
	}
	if id, _ := h.Editing(window); id != 1 {
		t.Errorf("%d is edited, want the name still", id)
	}
	tap(input.KeyTab)
	h.Step()
	if id, isEditing := h.Editing(window); isEditing {
		t.Errorf("%d is edited after focus was moved", id)
	}
	if id, _ := h.Focused(window); id != 2 {
		t.Errorf("%d has focus, want the chat", id)
	}
	// Enter edits the chat as it is released, and says what is typed.
	tap(input.KeyEnter)
	h.Step()
	h.Type(2, "hi")
	h.Step()
	tap(input.KeyEnter)
	h.Step()
	h.Step()
	if id, isEditing := h.Editing(window); isEditing {
		t.Errorf("%d is edited after it was submitted", id)
	}
	if shown := findShownTexts(h); !slices.Contains(shown, "hi") || !slices.Contains(shown, "say something") {
		t.Errorf("the screen shows %q, want what was said, and the placeholder", shown)
	}
	tap(input.KeyEnter)
	tap(input.KeyEscape)
	h.Step()
	if id, isEditing := h.Editing(window); isEditing {
		t.Errorf("%d is edited after escape", id)
	}
	// 7 is the one that reads right to left, whose text's start a mark of three bytes is.
	h.Click(7)
	tap(input.KeyHome)
	tap(input.KeyLeft)
	h.KeyboardMouse().PressKey(window, input.KeyLeftShift)
	tap(input.KeyLeft)
	tap(input.KeyLeft)
	h.KeyboardMouse().ReleaseKey(window, input.KeyLeftShift)
	h.Step()
	if shown := findShownTexts(h); !slices.Contains(shown, `selected is "ri"`) {
		t.Errorf("the screen shows %q, want what is selected", shown)
	}
}

// The IDs are the demo's own: 1 is the notes and 2 the message.
func TestTheMultilineScreensFieldsBreakLinesScrollAndSubmit(t *testing.T) {
	h, window := newScreenHarness(t, "multiline")
	h.Step()
	lower, _ := h.Rect(1)
	h.Type(1, "")
	for range 2 {
		tapKey(h, window, input.KeyEnter)
		h.Step()
	}
	higher, _ := h.Rect(1)
	if higher.Height <= lower.Height+20 {
		t.Errorf("the notes are %v high with two lines more, and were %v", higher.Height, lower.Height)
	}
	for range 10 {
		tapKey(h, window, input.KeyEnter)
		h.Step()
	}
	if notes, _ := h.Rect(1); notes.Height != 140 || findScrollPositions(h)[1].Y < 100 {
		t.Errorf("the notes are %v high, scrolled to %v", notes.Height, findScrollPositions(h)[1])
	}
	tapKey(h, window, input.KeyUp)
	for range 3 {
		tapKey(h, window, input.KeyPageUp)
	}
	h.Step()
	if id, _ := h.Editing(window); id != 1 || findScrollPositions(h)[1].Y != 0 {
		t.Errorf("%d is edited, the notes scrolled to %v, want them, at their start", id, findScrollPositions(h)[1])
	}

	h.Type(2, "first")
	h.Step()
	h.KeyboardMouse().PressKey(window, input.KeyLeftShift)
	tapKey(h, window, input.KeyEnter)
	h.KeyboardMouse().ReleaseKey(window, input.KeyLeftShift)
	h.Step()
	h.Type(2, "second")
	tapKey(h, window, input.KeyEnter)
	h.Step()
	h.Step()
	if shown := findShownTexts(h); !slices.Contains(shown, "first\nsecond") || !slices.Contains(shown, "write a message") {
		t.Errorf("the screen shows %q, want the message, and the placeholder", shown)
	}
}

// 9 is the first field of the list, 8, whose content is dragged. Its text ends before its middle.
func TestTheTextFieldsScreensFieldsAreSelectedInByTheMouse(t *testing.T) {
	h, window := newScreenHarness(t, "textfields")
	h.Step()
	expectSelected := func(doing, want string) {
		t.Helper()
		h.Step()
		if shown := findShownTexts(h); !slices.Contains(shown, "selected is "+strconv.Quote(want)) {
			t.Errorf("%s: the screen shows %q, want %q selected", doing, shown, want)
		}
	}
	rect, _ := h.Rect(9)
	place := platform.Point{X: rect.X + 11, Y: rect.Y + rect.Height/2}
	h.KeyboardMouse().MovePointer(window, place)
	h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
	h.KeyboardMouse().MovePointer(window, platform.Point{X: rect.Max().X + 400, Y: place.Y - 30})
	for range 30 {
		h.Step()
	}
	expectSelected("dragged past its end", "field 1 of 8")
	if position := findScrollPositions(h)[8]; position != (m.Vec2{}) {
		t.Errorf("the drag scrolled the list to %v", position)
	}
	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
	for range 60 {
		h.Step()
	}
	h.KeyboardMouse().MovePointer(window, place)
	for _, want := range []string{"", "field", "field 1 of 8"} {
		h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
		h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
		expectSelected("clicked", want)
	}
}

// 11 is the third field of the list, which the keyboard covers from its top down.
func TestTheTextFieldsScreensFieldIsScrolledAboveTheOnScreenKeyboard(t *testing.T) {
	keyboard := headless.NewOnScreenKeyboard()
	h := uitest.NewHarness[plugin.ElementID](t)
	h.Spawn(nil, nil, nil, configuredPlugin{Plugin: plugin.NewPlugin(), config: &plugin.Config{Screen: "textfields"}}, keyboardPlugin{keyboard: keyboard})
	window := h.OpenWindow(platform.Size{Width: 960, Height: 640})
	h.Step()
	rect, _ := h.Rect(11)
	keyboard.SetCoveredArea(window, platform.Rect{Y: rect.Y, Width: 960, Height: 640 - rect.Y})
	h.Click(11)
	stepGlide(h)
	if shown, _ := h.Rect(11); shown.Max().Y > rect.Y {
		t.Errorf("the field edited lies at %+v, into the keyboard from %v down", shown, rect.Y)
	}
}

// The panels screen lies inside the safe area of a phone turned either way, its cutout of 40
// on the left and then on the right and its navigation bar of 24 at the bottom, while the
// background still covers the whole screen.
func TestThePanelsScreenLiesInsideTheSafeAreaOverABackgroundCoveringTheScreen(t *testing.T) {
	var windows *headless.Windows
	h := uitest.NewHarness[plugin.ElementID](t)
	h.Spawn(nil, nil, nil, configuredPlugin{Plugin: plugin.NewPlugin(), config: &plugin.Config{Screen: "panels"}}, windowsPlugin{windows: &windows})
	window := h.OpenWindow(platform.Size{Width: 960, Height: 640})
	for _, safeArea := range []m.Rect{{X: 40, Width: 920, Height: 616}, {Width: 920, Height: 616}} {
		windows.SetSafeArea(window, platform.Rect(safeArea))
		h.Step()

		inspections := h.Inspections()
		var elements []ui.InspectedElement[plugin.ElementID]
		for _, tree := range inspections[len(inspections)-1].Trees {
			elements = append(elements, tree.Elements...)
		}
		coveringRootCount := 0
		insideRootCount := 0
		for _, element := range elements {
			switch {
			case element.ParentIndex >= 0:
			case element.Declaration.CoverScreen:
				coveringRootCount++
				if element.Box != (m.Rect{Width: 960, Height: 640}) {
					t.Errorf("with the safe area at %+v, the background lies at %+v, want the whole screen", safeArea, element.Box)
				}
			default:
				insideRootCount++
				if element.Box != safeArea {
					t.Errorf("with the safe area at %+v, the screen lies at %+v, want it filled", safeArea, element.Box)
				}
			}
		}
		if coveringRootCount != 1 || insideRootCount != 1 {
			t.Errorf("the screen has %d roots covering the screen and %d inside the safe area, want 1 and 1", coveringRootCount, insideRootCount)
		}
	}
}

// The IDs are the demo's own: 1 is the password, 2 the button that shows it, 3 the PIN, 4 the field
// answered late, 6 the button that selects the PIN, 7 the one that deletes, and 8 and up the digits.
func TestThePasswordsScreenIsTypedIntoAndDriven(t *testing.T) {
	h, _ := newScreenHarness(t, "passwords")
	h.Step()
	expect := func(doing string, want ...string) {
		t.Helper()
		// What was clicked is done in the next update.
		h.Step()
		shown := findShownTexts(h)
		for _, text := range want {
			if !slices.Contains(shown, text) {
				t.Errorf("%s: the screen shows %q, want %q", doing, shown, text)
			}
		}
	}
	click := func(id plugin.ElementID) {
		h.Click(id)
		h.Step()
	}
	expect("opened", "•••••••••••", "show")
	h.Type(1, "! and more")
	expect("typed", "••••••••••••••••", "edited is the password")
	click(2)
	expect("shown", "open sésame! and", "hide", "edited is nothing")

	for digit := range plugin.ElementID(3) {
		click(8 + digit)
	}
	expect("entered by buttons", "***", "edited is nothing")
	click(7)
	expect("deleted by a button", "**")
	h.Type(3, "x5")
	expect("typed", "***", "edited is the PIN")
	h.Type(3, "67")
	h.Step()
	expect("entered", "****", "edited is nothing")
	click(6)
	expect("selected", "****", "edited is the PIN")
	h.Type(3, "9")
	expect("typed over", "*")

	// Each is put behind the one before, once that is answered.
	for _, character := range []string{"a", "b", "c"} {
		h.Type(4, character)
		h.Step()
		h.Step()
	}
	expect("typed", "abc")
}

// The IDs are the demo's own: the settings' from 1 up, the last disabled, 100 the list they are
// in and 101 the credits under it. The keys play as a gamepad.
func TestTheSettingsScreenIsPlayedByKeys(t *testing.T) {
	h, window := newScreenHarness(t, "settings")
	h.Step()
	tap := func(keys ...input.Key) {
		for _, key := range keys {
			tapKey(h, window, key)
		}
		stepGlide(h)
	}
	expect := func(doing string, focused plugin.ElementID, shown string) {
		t.Helper()
		if id, _ := h.Focused(window); id != focused {
			t.Errorf("%s: %d has focus, want %d", doing, id, focused)
		}
		if texts := findShownTexts(h); !slices.Contains(texts, shown) {
			t.Errorf("%s: the texts are %q, want %q among them", doing, texts, shown)
		}
	}
	// The first press only shows focus.
	tap(input.KeyRight, input.KeyRight, input.KeyRight, input.KeyRight)
	expect("adjusted to its end", 1, "music: 10")
	tap(input.KeyLeft)
	expect("adjusted back", 1, "music: 9")
	for range 40 {
		h.Step()
	}
	expect("resting on it", 1, "How loud the music is.")
	tap(input.KeyDown, input.KeyDown)
	expect("moved down", 3, "How loud those who speak are.")
	tap(input.KeyPageDown)
	expect("paged down", 3, "dead zone: 2")
	if list := findScrollPositions(h)[100]; list.Y < 100 {
		t.Errorf("paged down, the list is at %v", list)
	}
	tap(input.KeyDown, input.KeyDown, input.KeyDown, input.KeyDown)
	expect("moved to the last enabled", 7, "dead zone: 2")
	tap(input.KeyDown, input.KeyDown)
	expect("moved to the credits and down there", 101, "dead zone: 2")
	if credits := findScrollPositions(h)[101]; credits.Y != 60 {
		t.Errorf("the credits are at %v, want a step down", credits)
	}
	h.KeyboardMouse().PressKey(window, input.KeyI)
	stepGlide(h)
	if credits := findScrollPositions(h)[101]; credits.Y != 0 {
		t.Errorf("with the stick pushed up the credits are at %v", credits)
	}
}

// The IDs are the demo's own: 3 is the red item's, and 6 and up the slots'.
func TestAnItemOfTheDragsScreenIsDroppedOnASlot(t *testing.T) {
	h, window := newScreenHarness(t, "drags")
	h.Step()
	home, _ := h.Rect(3)
	h.DragOnto(3, 10)
	h.Step()
	if shape := h.CursorShape(window); shape != platform.CursorShapeMove {
		t.Errorf("while it is dragged the cursor's shape is %d", shape)
	}
	h.Drop()
	h.Step()

	slot, _ := h.Rect(10)
	if item, _ := h.Rect(3); item == home || !slot.Contains(item.Center()) {
		t.Errorf("the item lies at %+v, want it in the slot at %+v", item, slot)
	}

	h.Click(3)
	h.Click(3)
	h.Step()
	if item, _ := h.Rect(3); item != home {
		t.Errorf("clicked twice the item lies at %+v, want it back at %+v", item, home)
	}

	// The last slot takes none, and a hold lost puts it back.
	h.DragOnto(3, 11)
	h.Step()
	h.Drop()
	h.Step()
	if item, _ := h.Rect(3); item != home {
		t.Errorf("dropped on the disabled slot the item lies at %+v, want it back at %+v", item, home)
	}
	h.DragOnto(3, 10)
	h.Step()
	h.SetFocused(window, false)
	h.Step()
	if item, _ := h.Rect(3); item != home {
		t.Errorf("the focus lost, the item lies at %+v, want it back at %+v", item, home)
	}
}

func TestTheDragsScreensFuseIsDisabledWhileItIsHeld(t *testing.T) {
	h, _ := newScreenHarness(t, "drags")
	h.Step()
	h.Drag(2, platform.Point{})

	for range 70 {
		h.Step()
	}

	if told := findToldOf(h, 2); !slices.Equal(told[len(told)-2:], []ui.InteractionKind{ui.InteractionCancel, ui.InteractionOut}) {
		t.Errorf("the fuse held tells of %v, want a cancel, and the pointer leaving it, last", told)
	}
}

// 12 is the switch's ID, and 3 the red item's.
func TestTheDragsScreenPlayedByTouchHasLongPressesAndAWiderDragThreshold(t *testing.T) {
	h, _ := newScreenHarness(t, "drags")
	h.Step()
	h.Click(12)
	h.Step()
	h.Drag(3, platform.Point{X: 8})
	for range 30 {
		h.Step()
	}
	h.Drop()
	h.Step()
	told := findToldOf(h, 3)
	if !slices.Contains(told, ui.InteractionLongPress) || slices.Contains(told, ui.InteractionDragStart) || slices.Contains(told, ui.InteractionClick) {
		t.Errorf("held still by touch the item tells of %v, want a long press and no drag or click", told)
	}

	h.Click(12)
	h.Step()
	h.Drag(3, platform.Point{X: 8})
	h.Step()
	h.Drop()
	h.Step()
	if told := findToldOf(h, 3); !slices.Contains(told, ui.InteractionDragStart) {
		t.Errorf("moved as far by the mouse the item tells of %v, want a drag", told)
	}
}

// findToldOf answers the kinds of everything told of the element with id so far, in their
// order.
func findToldOf(h *uitest.Harness[plugin.ElementID], id plugin.ElementID) []ui.InteractionKind {
	var kinds []ui.InteractionKind
	for _, told := range slices.Concat(h.Interactions()...) {
		if told.ID == id {
			kinds = append(kinds, told.Kind)
		}
	}
	return kinds
}

// The IDs are the demo's own: 4 is the shy card's, and 5 the sliding one's.
func TestTheHoversScreensShyCardIsDisabledWhileThePointerIsOnIt(t *testing.T) {
	h, _ := newScreenHarness(t, "hovers")
	h.Step()
	h.Hover(4)

	for range 70 {
		h.Step()
	}

	if told := findToldOf(h, 4); told[0] != ui.InteractionIn || told[len(told)-1] != ui.InteractionOut {
		t.Errorf("the shy card hovered tells of %v, want the pointer coming and, though it stays, leaving", told)
	}
	for range 60 {
		h.Step()
	}
	if told := findToldOf(h, 4); told[len(told)-1] != ui.InteractionHover {
		t.Errorf("the shy card tells of %v, want it hovered again", told)
	}
}

func TestTheHoversScreensSlidingCardLeavesAPointerThatStays(t *testing.T) {
	h, _ := newScreenHarness(t, "hovers")
	h.Step()
	countBefore := countDrawnEntries(h)
	h.Hover(5)
	h.Step()
	// What was told is listed at once.
	if count := countDrawnEntries(h); count <= countBefore {
		t.Errorf("the frame of the hover drew %d entries, and the one before %d", count, countBefore)
	}

	for range 120 {
		h.Step()
	}

	if told := findToldOf(h, 5); told[len(told)-1] != ui.InteractionOut {
		t.Errorf("the sliding card tells of %v, want the pointer leaving it", told)
	}
}

// findShownTexts answers the texts the last frame drew.
func findShownTexts(h *uitest.Harness[plugin.ElementID]) []string {
	var shown []string
	frames := h.Frames()
	for _, camera := range frames[len(frames)-1].Cameras {
		for _, batch := range camera.Batches {
			for _, entry := range batch.Entries {
				if entry.Kind == canvas.EntryKindText {
					shown = append(shown, entry.Text.String)
				}
			}
		}
	}
	return shown
}

// The IDs are the demo's own: 1 is the pick's, 2 the shovel's, 5 the disabled anvil's and 6
// the scene's, whose red house lies 60 units in from its corner.
func TestTheTooltipsScreenShowsTheTooltipOfWhatThePointerRestsOn(t *testing.T) {
	h, window := newScreenHarness(t, "tooltips")
	h.Step()
	pick, _ := h.Rect(1)
	scene, _ := h.Rect(6)
	expectTooltip := func(situation string, stepCount int, want string) {
		t.Helper()
		for range stepCount {
			h.Step()
		}
		var tooltip string
		for _, shown := range findShownTexts(h) {
			if strings.HasPrefix(shown, "A") {
				tooltip += shown
			}
		}
		if !strings.HasPrefix(tooltip, want) || want == "" && tooltip != "" {
			t.Errorf("%s the tooltip says %q, want %q", situation, tooltip, want)
		}
	}
	// The dwell is 36 updates.
	h.Hover(1)
	expectTooltip("on the pick", 30, "")
	expectTooltip("resting on it", 10, "A pick")
	if rect, _ := h.Rect(1); rect != pick {
		t.Errorf("with its tooltip the pick lies at %+v, and without it at %+v", rect, pick)
	}
	h.Hover(2)
	expectTooltip("on the shovel beside it", 1, "A shovel.")
	house := scene.Min().Add(m.Vec2{X: 70, Y: 70})
	h.KeyboardMouse().MovePointer(window, platform.Point(house))
	expectTooltip("on the house", 30, "")
	expectTooltip("resting on it", 10, "A red house.")
	h.KeyboardMouse().MovePointer(window, platform.Point(scene.Center()))
	expectTooltip("on the bare scene", 1, "")
	h.Hover(5)
	expectTooltip("resting on the disabled anvil", 60, "")
}

// countDrawnEntries answers how many entries the last frame drew.
func countDrawnEntries(h *uitest.Harness[plugin.ElementID]) int {
	count := 0
	frames := h.Frames()
	for _, camera := range frames[len(frames)-1].Cameras {
		for _, batch := range camera.Batches {
			count += len(batch.Entries)
		}
	}
	return count
}

func TestTheInspectionScreenShowsWhatItsLastInspectionWrote(t *testing.T) {
	h := uitest.NewHarness[plugin.ElementID](t)
	h.Spawn(nil, nil, nil, configuredPlugin{Plugin: plugin.NewPlugin(), config: &plugin.Config{Screen: "inspection"}})
	h.OpenWindow(platform.Size{Width: 960, Height: 640})

	h.Step()
	h.Step()

	inspections := h.Inspections()
	// The harness's own tree is the first.
	want := inspections[0].Trees[1].String()
	shown := findShownTexts(h)
	if !strings.Contains(want, "vertical id 1 at ") || !strings.Contains(strings.Join(shown, "\n"), want) {
		t.Errorf("the screen shows %q, want %q in it", shown, want)
	}
}
