package ui_test

import (
	"testing"
	"time"
	"unicode"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// gateWarmStepCount is how many updates and frames the gate steps before it
// measures, for both sets of elements, canvas's tables and the kernel's to grow.
const gateWarmStepCount = 8

// gateMeasuredStepCount is how many the gate measures, besides AllocsPerRun's own
// warm-up step: its count a step is rounded down, so fewer allocations than this
// over them all, made by the runtime or the test framework meanwhile, count none.
const gateMeasuredStepCount = 10

// gateButtonID is the gate's button's ID, and gateDraggedID that of what is dragged.
const (
	gateButtonID  gameID = 2
	gateDraggedID gameID = 3
)

// gateUndeclaredListID is the ID of a scroll area the gate moves and never declares.
const gateUndeclaredListID gameID = 300

// gateGlidedListID is the ID of a scroll area the gate glides, at the right of what is dragged.
const gateGlidedListID gameID = 301

// gateDraggedListID is the ID of a scroll area the gate drags the content of, above it.
const gateDraggedListID gameID = 303

// gateBarredListID is the ID of a scroll area the gate scrolls by its scrollbar, left of it.
const gateBarredListID gameID = 304

// gateFocusedID is the ID of what focus moves to from the gate's button, gateFocusListID of the
// scroll area that is in, and gateDialogID of what keeps focus inside, around both.
const (
	gateFocusedID   gameID = 4
	gateDialogID    gameID = 5
	gateFocusListID gameID = 6
)

// gateMultilineFieldID is the ID of a multi-line text field the gate declares.
const gateMultilineFieldID gameID = 306

// gateFieldID is the ID of a text field the gate declares.
const gateFieldID gameID = 302

// gateMaskedFieldID is the ID of one that hides its text.
const gateMaskedFieldID gameID = 305

// gateSpans are a label's, kept so that declaring it allocates nothing.
var gateSpans = []canvas.Span{{Text: "in "}, {Text: "colour", Tint: red}}

// declareGateLabels declares labels of every kind: wrapped, marked up, of spans, of
// several lines, aligned, outlined and in a state, measured before they are added.
func declareGateLabels(tree tree) element {
	labels := tree.Vertical(
		tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}).MaxWidth(80),
		tree.Label(ui.TextParams{Text: `\c:#f00{red} and white`, Markup: true, WordWrapping: true}),
		tree.Label(ui.TextParams{Spans: gateSpans, Profile: canvas.Outline(2, blue)}),
		tree.Label(ui.TextParams{Text: "in a state"}).State(ui.VisualStateFlagHovered, 0).
			StateParams(ui.VisualStateFlagHovered, ui.TextParams{Spans: gateSpans, Size: 20}),
		tree.Label(ui.TextParams{Text: "one line\n" + rightToLeftMark + "and another", Alignment: canvas.TextAlignEnd}),
	).ChildrenAlignmentX(ui.AlignStretch)
	labels.MinWidth(tree.Measure(labels, m.Vec2{X: 100, Y: 100}).X)
	return tree.Horizontal(labels, tree.Label(ui.TextParams{Text: "beside"})).ChildrenAlignmentY(ui.AlignBaseline)
}

// declareGateScreen declares a screen of everything ui declares: panels in every
// layout, on layers, floating and cut, in a root that covers the screen, pictures of every
// kind under a material, labels, a game's own visual, panels and labels in states, a button
// that is asked to be focused and what is dragged, each with a cursor, an adjustable panel
// focus moves to in a scroll area, scroll areas moved, glided and dragged, and an element
// measured before it is added.
func declareGateScreen(tree tree) {
	list := tree.Vertical().ID(1).MaxHeight(100).GapY(2)
	for row := range gameID(40) {
		list.Children(tree.Horizontal(
			declarePanel(tree, red, 8, 8),
			tree.Spacer(),
			tree.Visual(barsVisual{}, barParams{left: green, right: blue}).
				StateParams(ui.VisualStateFlagHovered, barParams{left: blue, right: green}),
			declareStatePanel(tree).State(ui.VisualStateFlagHovered, 0),
		).ID(100 + row).Padding(1).Visual(ui.Color(ui.ColorParams{})))
	}
	header := tree.Overlay(tree.NewElement().Width(20).Height(20))
	header.Width(tree.Measure(header, m.Vec2{X: 100, Y: 100}).X)
	tree.Add(1, declareGateLabels(tree))
	tree.Add(0, tree.Vertical(
		ui.WithFloating(header, declarePanel(tree, blue, 30, 10).Layer(3)),
		list,
		tree.Horizontal(
			tree.Image(ui.SpriteParams{Image: wideSheet, Frame: 1, Fit: ui.SpriteContain, Rotation: 1}),
			tree.Image(ui.SpriteParams{Image: wideImage, Fit: ui.SpriteCover, FlipX: true}).Width(10).Height(10),
			tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage}),
			tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{Images: frameImages}),
			tree.Image(ui.SpriteParams{Image: wideImage}).State(ui.VisualStateFlagHovered, 0).
				StateParams(ui.VisualStateFlagHovered, ui.SpriteParams{Image: wideSheet, Fit: ui.SpriteContain}),
			tree.Label(ui.TextParams{Text: "painted"}),
		).Material(canvas.SDFMaterial).TextMaterial(canvas.TextMaterial),
		tree.Grid(declarePanel(tree, red, 5, 5), declarePanel(tree, green, 5, 5), element{}).Columns(2),
	).Width(200).CoverScreen())
	tree.Add(5, declareScrollList(tree), tree.Vertical(
		tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}).ScrollY().Width(80).MaxHeight(20),
		tree.Image(ui.SpriteParams{Image: wideImage}).ScrollX().Width(10),
	))
	tree.ScrollTo(scrollListID, m.Vec2{Y: 10})
	tree.ScrollTo(gateUndeclaredListID, m.Vec2{Y: 10})
	tree.Add(100, tree.Vertical(declarePanel(tree, red, 20, 400), declarePanel(tree, red, 20, 20).ID(gateGlidedListID+1)).
		ID(gateGlidedListID).ScrollY().Height(20).Right(0).Bottom(40))
	tree.ScrollIntoView(gateGlidedListID + 1)
	tree.Add(5, declareGateField(tree).Left(150), declareGateMaskedField(tree).Left(150).Top(60))
	tree.Add(5, declareGateMultilineField(tree).Left(250))
	tree.Add(100, tree.Vertical(declarePanel(tree, green, 20, 1e6)).
		ID(gateDraggedListID).ScrollY().DragScroll().Height(20).Right(0).Bottom(60))
	tree.Add(100, tree.Overlay(declarePanel(tree, green, 20, 400)).ID(gateBarredListID).ScrollX().ScrollY().
		ScrollbarX(declarePanel(tree, blue, 0, 4), declareStatePanel(tree)).
		ScrollbarY(declarePanel(tree, blue, 4, 0), declareStatePanel(tree)).Width(20).Height(20).Right(60).Bottom(60))
	tree.Add(100, tree.Overlay(
		tree.Button(gateButtonID, declareStatePanel(tree).IgnoreHitTest()).Height(20).Right(0).Bottom(0).Cursor(ui.CursorShapePointer).
			FocusUp(gateFocusedID),
		declarePanel(tree, red, 40, 20).ID(gateDraggedID).Right(0).Bottom(20).Draggable().Cursor(ui.CursorShapeMove),
		tree.Vertical(
			tree.NewElement().Height(100),
			declareStatePanel(tree).ID(gateFocusedID).Focusable().AdjustableX().Width(10).Height(10),
		).ID(gateFocusListID).ScrollY().Height(20).Right(0).Top(0),
		// With no ID it keeps nothing.
		tree.NewElement().KeepFocusInside(),
	).ID(gateDialogID).Fill().IgnoreHitTest().KeepFocusInside())
	tree.Focus(gateButtonID)
}

// declareGateTooltip declares a tooltip that says text.
func declareGateTooltip(tree tree, text string) element {
	return tree.Vertical(tree.Label(ui.TextParams{Text: text, WordWrapping: true})).MaxWidth(60).
		IgnoreHitTest().StayOnScreen().Layer(2)
}

// declareGateField declares a text field, longer than it shows, with all that may be set on one.
func declareGateField(tree tree) element {
	return tree.TextField(gateFieldID, ui.TextParams{Text: sentence, Markup: true}).Width(60).
		TextStateParams(ui.VisualStateFlagEditing, ui.TextParams{Size: 20}).
		Caret(ui.Color(ui.ColorParams{Color: red})).CaretWidth(2).
		Selection(ui.Color(ui.ColorParams{Color: green})).
		Visual(ui.Color(ui.ColorParams{Color: blue}))
}

// declareGateMultilineField declares a multi-line text field of more lines than it shows, with a
// scrollbar.
func declareGateMultilineField(tree tree) element {
	return tree.TextField(gateMultilineFieldID, ui.TextParams{Text: sentence}).Multiline().Top(100).Width(120).Height(50).
		TextStateParams(ui.VisualStateFlagEditing, ui.TextParams{Size: 20}).
		ScrollbarY(declarePanel(tree, red, 5, 5), declarePanel(tree, green, 5, 5))
}

// declareGateMaskedField declares a text field that hides its text and takes little more.
func declareGateMaskedField(tree tree) element {
	return tree.TextField(gateMaskedFieldID, ui.TextParams{Text: "pass wörd"}).Width(60).
		Mask('•').MaxLength(10).AllowRunes(unicode.IsLetter)
}

// The game drives the field and so does the player, who moves the caret and selects, by the keyboard
// and by the mouse, and a key that moves the caret is mapped to the keyboard gamepad's cancel and bound
// straight to it, and presses neither. The on-screen keyboard covers the field's last 5 units, so its
// root is moved up.
func TestAFieldBeingEditedAllocatesNothingOnceWarm(t *testing.T) {
	for name, id := range map[string]gameID{"with looks of its own": gateFieldID, "plain": gateFieldID + 1, "masked": gateMaskedFieldID, "multi-line": gateMultilineFieldID} {
		t.Run(name, func(t *testing.T) { expectEditingAllocatesNothing(t, id) })
	}
}

// expectEditingAllocatesNothing fails t where an update and frame in which the gate's field with id
// is edited allocate.
func expectEditingAllocatesNothing(t *testing.T, id gameID) {
	h := uitest.NewHarness[gameID](t)
	h.RecordNothing()
	editedCount := 0
	pressedCount := 0
	movedCount := 0
	// movedY is where the field lies once moved clear of the on-screen keyboard.
	var movedY float32
	keyboardPlugin, keyboard := makeKeyboardPlugin()
	bind := func(keys ui.WriteFocusKeys) {
		keys.SetKeys(ui.NavigationDismiss, input.KeyHome, input.KeyGamepadCancel)
	}
	h.Spawn(nil, nil, nil,
		keyboardPlugin,
		makeFocusKeysPlugin(&bind),
		testPlugin{name: "mapping", init: func(configurator *kernel.Configurator) {
			joinReacting(configurator, configurator.RegisterTask2(func(_ *kernel.Kernel, _ kernel.NoArg, keyboardGamepad kernel.Write[input.KeyboardGamepad], state kernel.Read[*input.State]) kernel.NoResult {
				input.ElevateKeyboardGamepad(keyboardGamepad).MapButton(input.KeyHome, input.KeyGamepadEast)
				if state.Get().GamepadJustPressed(input.Gamepad{}, input.KeyGamepadEast) {
					pressedCount++
				}
				return kernel.NoResult{}
			}), kernel.NoArg{})
		}},
		makeDeclaringPlugin(func(tree tree) {
			tree.Add(0,
				declareGateField(tree),
				tree.TextField(gateFieldID+1, ui.TextParams{Text: "plain and simple"}).Top(50).Width(60),
				declareGateMultilineField(tree).Top(150),
				declareGateMaskedField(tree).Top(100),
			)
			tree.StartEditing(id)
			tree.SetSelection(id, 3, 1)
			tree.InsertText(id, "")
			// Nothing is before the caret of one that is not edited.
			other := gateMaskedFieldID
			if id == other {
				other = gateFieldID
			}
			tree.SetSelection(other, 0, 0)
			tree.DeleteBackward(other)
		}),
		makeReadingPlugin(func(interactions interactions) {
			edited, _ := interactions.Editing(platform.Window{})
			if from, to, _ := interactions.Selection(id); edited == id && from != to {
				editedCount++
			}
			if rect, _ := interactions.Rect(id); rect.Y == movedY {
				movedCount++
			}
		}),
	)
	window := h.OpenWindow(windowSize)
	h.Step()
	h.Click(id)
	lineKey := input.KeyUp
	rect, _ := h.Rect(id)
	movedY = rect.Y - 5
	keyboard.SetCoveredArea(window, platform.Rect{Y: rect.Max().Y - 5, Width: 320, Height: 240})
	inside := platform.Point{X: rect.X + 20, Y: rect.Y + 5}
	past := platform.Point{X: rect.Max().X + 40, Y: inside.Y}
	tap := func(keys ...input.Key) {
		for _, key := range keys {
			h.KeyboardMouse().PressKey(window, key)
		}
		for _, key := range keys {
			h.KeyboardMouse().ReleaseKey(window, key)
		}
	}
	update := func() {
		tap(shortcutKey, input.KeyA)
		lineKey = input.KeyUp + input.KeyDown - lineKey
		for range 5 {
			tap(lineKey)
		}
		tap(input.KeyPageUp, input.KeyPageDown)
		tap(input.KeyEnd)
		tap(wordKey, input.KeyLeft)
		tap(input.KeyLeftShift, wordKey, input.KeyLeft)
		tap(input.KeyLeftShift, input.KeyRight)
		tap(input.KeyHome)
		// The right button makes the click after it a first one. The caret is placed, a word
		// selected and, by Shift and a third click, dragged on past the side.
		h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
		h.KeyboardMouse().MovePointer(window, inside)
		tap(input.KeyMouseRight)
		tap(input.KeyMouseLeft)
		tap(input.KeyMouseLeft)
		h.KeyboardMouse().PressKey(window, input.KeyLeftShift)
		h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
		h.KeyboardMouse().ReleaseKey(window, input.KeyLeftShift)
		h.KeyboardMouse().MovePointer(window, past)
		h.Step()
	}
	for range gateWarmStepCount {
		update()
	}
	editedCount = 0
	movedCount = 0

	allocations := testing.AllocsPerRun(gateMeasuredStepCount, update)

	if editedCount != gateMeasuredStepCount+1 {
		t.Errorf("%d updates found the field edited, with text selected, want each of %d", editedCount, gateMeasuredStepCount+1)
	}
	if movedCount != gateMeasuredStepCount+1 {
		t.Errorf("%d updates found the field moved clear of the on-screen keyboard, want each of %d", movedCount, gateMeasuredStepCount+1)
	}
	// The field is clicked in the first.
	if pressedCount > 1 {
		t.Errorf("a key pressed its button on the keyboard gamepad in %d updates of the field being edited", pressedCount)
	}
	if allocations != 0 && !raceEnabled {
		t.Errorf("a warm update and frame of a field being edited allocated %v times, want none", allocations)
	}
}

// Nothing is done in the field, so the caret shows in every second frame.
func TestABlinkingCaretAllocatesNothingOnceWarm(t *testing.T) {
	h := uitest.NewHarness[gameID](t)
	h.RecordNothing()
	shownCount := 0
	h.Spawn(nil, nil, &ui.Config{CaretBlinkTime: time.Second / 60}, makeDeclaringPlugin(func(tree tree) {
		tree.Add(0, tree.TextField(gateFieldID, ui.TextParams{Text: "text"}).Width(60).
			Caret(countingVisual{}, &shownCount))
	}))
	h.OpenWindow(windowSize)
	h.Step()
	h.Click(gateFieldID)
	for range gateWarmStepCount {
		h.Step()
	}
	shownCount = 0

	allocations := testing.AllocsPerRun(gateMeasuredStepCount, h.Step)

	if want := (gateMeasuredStepCount + 1) / 2; shownCount != want && shownCount != want+1 {
		t.Errorf("the caret showed in %d frames of %d, want every second", shownCount, gateMeasuredStepCount+1)
	}
	if allocations != 0 && !raceEnabled {
		t.Errorf("a warm update and frame with a blinking caret allocated %v times, want none", allocations)
	}
}

// TestASteadyScreenAllocatesNothingOnceWarm measures the steady screen again with mcp
// listed, an inspectionAgent declaring its socket, so ui binds ui_inspection, and nothing
// called.
func TestASteadyScreenAllocatesNothingOnceWarm(t *testing.T) {
	t.Run("mcp=false", func(t *testing.T) { expectASteadyScreenAllocatesNothing(t) })
	t.Run("mcp=true", func(t *testing.T) { expectASteadyScreenAllocatesNothing(t, newInspectionAgent()) })
}

// expectASteadyScreenAllocatesNothing has the gate's screen used in every way the gate
// counts, with listed spawned after its own plugins, and expects a warm update and frame to
// allocate nothing.
func expectASteadyScreenAllocatesNothing(t *testing.T, listed ...kernel.Plugin) {
	h := uitest.NewHarness[gameID](t)
	h.RecordNothing()
	h.ExpectReport(ui.ReportKindCameraUneven)
	h.ExpectReport(ui.ReportKindLayerNotTaken)
	h.ExpectReport(ui.ReportKindScrollAreaWithoutID)
	h.ExpectReport(ui.ReportKindFocusKeeperWithoutID)
	var rect m.Rect
	var tracker ui.HoverTracker[gameID]
	var tooltipCount, fallbackCount, focusTooltipCount int
	var clickCount, dragCount, arrivalCount, interactionCount, focusCount, dismissCount, adjustCount int
	var longPressCount int
	var isTaken bool
	var scrollPosition, glidedPosition, draggedPosition, focusListPosition, barredPosition m.Vec2
	var coastCount int
	bind := func(keys ui.WriteFocusKeys) { keys.SetKeys(ui.NavigationPageDown, input.KeyGamepadRightShoulder) }
	h.Spawn(nil, nil, &ui.Config{AlwaysShowFocus: true, ScrollGlide: time.Minute, ScrollCoast: time.Minute, LongPressTime: time.Millisecond}, append([]kernel.Plugin{
		makePicturePlugin(t),
		makeFocusKeysPlugin(&bind),
		makeDeclaringPlugin(
			declareGateScreen,
			func(tree tree) {
				tree.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(7), Zoom: 1.5})
				tree.Add(7, declarePanel(tree, red, 10, 10))
			},
			func(tree tree) {
				// A mistake carried past is no less steady.
				tree.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(8), Rotation: 1})
				tree.Add(9, declarePanel(tree, green, 10, 10))
				tree.Focus(gateButtonID)
			},
			func(tree tree) {
				anchor := declarePanel(tree, red, 10, 10)
				if tracker.Hovered(gateButtonID) {
					tooltipCount++
					ui.WithFloating(anchor, declareGateTooltip(tree, sentence).TopRel(1).AlignX(ui.AlignCenter))
				}
				if tracker.Hovered(gateFocusedID) {
					focusTooltipCount++
					ui.WithFloating(anchor, declareGateTooltip(tree, sentence))
				}
				tree.Add(0, anchor)
				if text, position := tracker.FallbackTooltip(); text != "" {
					fallbackCount++
					tree.Add(0, declareGateTooltip(tree, text).Left(position.X).Top(position.Y))
				}
			},
		),
		makeReadingPlugin(func(interactions interactions) {
			rect, _ = interactions.Rect(139)
			for _, interaction := range interactions.All() {
				interactionCount += int(interaction.Kind)
				if interaction.Kind == ui.InteractionLongPress && interaction.Button == ui.ButtonMiddle {
					longPressCount++
				}
			}
			if interactions.Clicked(gateButtonID) {
				clickCount++
			}
			if _, isDragged := interactions.Has(gateDraggedID, ui.InteractionDrag, ui.ButtonRight); isDragged {
				dragCount++
			}
			if _, hasCome := interactions.Has(gateButtonID, ui.InteractionIn, ui.ButtonNone); hasCome {
				arrivalCount++
			}
			isTaken = interactions.IsPointerTaken(platform.Window{})
			// Every other update the pointer is off the button, on what the game draws itself.
			fallback := "a sprite"
			if _, isOnButton := interactions.Has(gateButtonID, ui.InteractionHover, ui.ButtonNone); isOnButton {
				fallback = ""
			}
			tracker.SetFallbackTooltip(fallback, m.Vec2{X: 50, Y: 50})
			tracker.Update(interactions, time.Millisecond)
			scrollPosition, _, _ = interactions.ScrollPosition(scrollListID)
			_, isDismissed := interactions.Has(gateDialogID, ui.InteractionDismiss, ui.ButtonNone)
			if interactions.Clicked(gateFocusedID) && isDismissed {
				dismissCount++
			}
			if adjust, isAdjusted := interactions.Has(gateFocusedID, ui.InteractionAdjust, ui.ButtonNone); isAdjusted && adjust.Direction == ui.NavigationRight {
				adjustCount++
			}
			focusListPosition, _, _ = interactions.ScrollPosition(gateFocusListID)
			glidedPosition, _, _ = interactions.ScrollPosition(gateGlidedListID)
			barredPosition, _, _ = interactions.ScrollPosition(gateBarredListID)
			earlierDraggedPosition := draggedPosition
			draggedPosition, _, _ = interactions.ScrollPosition(gateDraggedListID)
			// It went further than it was dragged.
			if draggedPosition.Y > earlierDraggedPosition.Y+10 {
				coastCount++
			}
			if focused, _ := interactions.Focused(platform.Window{}); focused == gateFocusedID {
				focusCount++
			}
		}),
	}, listed...)...)
	window := h.OpenWindow(windowSize)
	slot := h.Gamepads().Connect(input.GamepadTypeXbox, "gamepad")
	updateCount := 0
	h.Step()
	button, _ := h.Rect(gateButtonID)
	dragged, _ := h.Rect(gateDraggedID)
	glided, _ := h.Rect(gateGlidedListID)
	draggedList, _ := h.Rect(gateDraggedListID)
	barredList, _ := h.Rect(gateBarredListID)
	end := platform.Point(glided.Center())
	nextEnd := platform.Point(button.Center())
	update := func() {
		// Focus moves up, to the panel, which is brought into view, adjusted, pressed, scrolled
		// around by a page and dismissed from, with both sticks pushed, every other two updates,
		// or let go of, so that focus is in use or the pointer. Both holds are
		// lost with the focus. Then the button is clicked, pressed again and held, and what is
		// dragged is dragged, every other time onto the button. The other times it is over the
		// list that glides, which is scrolled by a notch and by points. Before the click, the
		// press of a drag of content stops its coast, and its release sets off another, and a
		// track is pressed and its thumb dragged. The middle button is pressed a point from where
		// the pointer is left, and released there in the next update, before anything else, a long
		// press.
		h.KeyboardMouse().ReleaseKey(window, input.KeyMouseMiddle)
		h.Gamepads().PressButton(slot, input.KeyGamepadDpadUp)
		h.Gamepads().ReleaseButton(slot, input.KeyGamepadDpadUp)
		for _, key := range [...]input.Key{input.KeyGamepadDpadRight, input.KeyGamepadSouth, input.KeyGamepadRightShoulder, input.KeyGamepadEast} {
			h.Gamepads().PressButton(slot, key)
			h.Gamepads().ReleaseButton(slot, key)
		}
		push := float32(updateCount / 2 % 2)
		updateCount++
		h.Gamepads().MoveAxis(slot, input.GamepadAxisLeftX, push)
		h.Gamepads().MoveAxis(slot, input.GamepadAxisRightY, -push)
		h.SetFocused(window, false)
		h.SetFocused(window, true)
		pressAt(h, window, draggedList.Center().X, draggedList.Center().Y)
		h.KeyboardMouse().MovePointer(window, platform.Point{X: draggedList.Center().X, Y: draggedList.Center().Y - 10})
		h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
		pressAt(h, window, barredList.Max().X-1, barredList.Y+2)
		h.KeyboardMouse().MovePointer(window, platform.Point{X: barredList.X, Y: barredList.Y + 10})
		h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
		clickAt(h, window, button.Center().X, button.Center().Y)
		h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
		h.KeyboardMouse().MovePointer(window, platform.Point(dragged.Center()))
		h.KeyboardMouse().PressKey(window, input.KeyMouseRight)
		h.KeyboardMouse().MovePointer(window, platform.Point{X: end.X + 1, Y: end.Y})
		h.KeyboardMouse().PressKey(window, input.KeyMouseMiddle)
		h.KeyboardMouse().MovePointer(window, end)
		h.KeyboardMouse().Scroll(window, platform.Point{Y: 0.1}, true)
		h.KeyboardMouse().Scroll(window, platform.Point{Y: 0.1}, false)
		end, nextEnd = nextEnd, end
		h.Step()
	}
	for range gateWarmStepCount {
		update()
	}
	clickCount = 0
	dragCount = 0
	arrivalCount = 0
	focusCount = 0
	dismissCount = 0
	adjustCount = 0
	tooltipCount = 0
	fallbackCount = 0
	focusTooltipCount = 0
	coastCount = 0
	longPressCount = 0

	allocations := testing.AllocsPerRun(gateMeasuredStepCount, update)

	if focusCount != gateMeasuredStepCount+1 {
		t.Errorf("%d updates found focus on the panel, want each of %d", focusCount, gateMeasuredStepCount+1)
	}
	if dismissCount != gateMeasuredStepCount+1 {
		t.Errorf("%d updates told of the panel clicked and what is around it dismissed, want each of %d", dismissCount, gateMeasuredStepCount+1)
	}
	if adjustCount != gateMeasuredStepCount+1 || focusListPosition.Y == 0 {
		t.Errorf("%d updates told of the panel adjusted, want each of %d, and the list it is in is at %v", adjustCount, gateMeasuredStepCount+1, focusListPosition)
	}
	const least = gateMeasuredStepCount / 5
	if tooltipCount < least || fallbackCount < least || focusTooltipCount < least {
		t.Errorf("%d updates declared %d tooltips, %d of a fallback and %d of what has focus", gateMeasuredStepCount+1, tooltipCount, fallbackCount, focusTooltipCount)
	}
	if clickCount != gateMeasuredStepCount+1 || dragCount != clickCount || arrivalCount < gateMeasuredStepCount/2 || interactionCount == 0 || !isTaken {
		t.Errorf("%d updates told of %d clicks, %d drags and %d arrivals, the pointer taken: %v", gateMeasuredStepCount+1, clickCount, dragCount, arrivalCount, isTaken)
	}
	if allocations != 0 && !raceEnabled {
		t.Errorf("a warm update and frame of a steady screen allocated %v times, want none", allocations)
	}
	if rect == (m.Rect{}) {
		t.Error("the list's last row was not laid out")
	}
	if scrollPosition != (m.Vec2{Y: 10}) {
		t.Errorf("the scrolled list is at %v, want where it was asked to be", scrollPosition)
	}
	if longPressCount != gateMeasuredStepCount+1 {
		t.Errorf("%d updates told of a long press, want each of %d", longPressCount, gateMeasuredStepCount+1)
	}
	if coastCount != gateMeasuredStepCount+1 {
		t.Errorf("%d updates dragged the list's content and had it coast, want each of %d", coastCount, gateMeasuredStepCount+1)
	}
	if barredPosition.Y == 0 {
		t.Error("the list with a scrollbar was not scrolled by it")
	}
	if glidedPosition.Y <= 1 || glidedPosition.Y >= 300 {
		t.Errorf("the glided list is at %v, want it on its way", glidedPosition)
	}
}
