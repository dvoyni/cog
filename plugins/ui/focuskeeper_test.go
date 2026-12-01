package ui_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the dialog a navigator may be shown over its row: itself and what is inside it.
const (
	dialogID             gameID = 100
	dialogFirstButtonID  gameID = 101
	dialogSecondButtonID gameID = 102
)

// makeDialogPlugin answers a plugin that declares, in a tree of its own, a dialog below the
// row while isOpen.
func makeDialogPlugin(isOpen *bool) kernel.Plugin {
	return makeDeclaringPlugin(func(tree tree) {
		if *isOpen {
			tree.Add(1, tree.Horizontal(
				tree.Button(dialogFirstButtonID).Width(10).Height(10), tree.Button(dialogSecondButtonID).Width(10).Height(10),
			).ID(dialogID).Top(50).KeepFocusInside())
		}
	})
}

// stepAndExpectKinds steps, and fails the test unless it told of id by the kinds want alone.
func (n *navigator) stepAndExpectKinds(id gameID, want ...ui.InteractionKind) {
	n.t.Helper()
	expectKinds(n.t, n.Harness, "the update", want...)
	for _, told := range lastInteractions(n.Harness) {
		if told.ID != id {
			n.t.Errorf("told of %+v", told)
		}
	}
}

// OK is where each gamepad puts it, and so is cancel.
func TestAGamepadsOKClicksWhatHasFocusAndTheUpdateIsTold(t *testing.T) {
	for _, test := range []struct {
		gamepadType input.GamepadType
		ok, cancel  input.Key
	}{
		{input.GamepadTypeXbox, input.KeyGamepadSouth, input.KeyGamepadEast},
		{input.GamepadTypeSwitch, input.KeyGamepadEast, input.KeyGamepadSouth},
	} {
		isClicked := false
		n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, makeReadingPlugin(func(interactions interactions) {
			isClicked = interactions.Clicked(1)
		}))
		slot := n.Gamepads().Connect(test.gamepadType, "other")
		n.Step()

		n.tap(slot, test.cancel)
		n.stepAndExpectKinds(1)
		n.Gamepads().PressButton(slot, test.ok)
		n.stepAndExpectKinds(1, ui.InteractionDown)
		if isClicked {
			t.Error("a press alone clicked it")
		}
		n.Gamepads().ReleaseButton(slot, test.ok)
		n.stepAndExpectKinds(1, ui.InteractionUp, ui.InteractionClick)
		if !isClicked {
			t.Error("it was not clicked")
		}
	}
}

func TestWhileTheFocusedLookIsHiddenOKOnlyShowsItAndCancelActsAtOnce(t *testing.T) {
	isOpen := false
	n := newNavigator(t, nil, makeDialogPlugin(&isOpen))
	isOpen = true
	n.stepAndExpect(dialogFirstButtonID)
	n.Step()

	n.tap(n.slot, input.KeyGamepadEast)
	n.stepAndExpectKinds(dialogID, ui.InteractionDismiss)
	n.KeyboardMouse().MovePointer(n.window, platform.Point{X: 200, Y: 200})
	n.Step()
	n.tap(n.slot, input.KeyGamepadSouth)
	n.stepAndExpectKinds(dialogFirstButtonID)
	n.tap(n.slot, input.KeyGamepadSouth)
	n.stepAndExpectKinds(dialogFirstButtonID, ui.InteractionDown, ui.InteractionUp, ui.InteractionClick)
}

// The dialog is a later task's tree, and the row under it keeps the focus it had.
func TestADialogOfAnotherTreeKeepsFocusInsideUntilItGoes(t *testing.T) {
	isOpen := false
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, makeDialogPlugin(&isOpen))
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.stepAndExpect(2)

	isOpen = true
	n.stepAndExpect(dialogFirstButtonID)
	n.tap(n.slot, input.KeyGamepadDpadUp)
	n.stepAndExpect(dialogFirstButtonID)
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.stepAndExpect(dialogSecondButtonID)
	clickAt(n.Harness, n.window, 15, 5)
	n.stepAndExpect(dialogSecondButtonID)
	clickAt(n.Harness, n.window, 5, 55)
	n.stepAndExpect(dialogFirstButtonID)

	isOpen = false
	n.stepAndExpect(2)
}

// The game closes it in the update that is told of the dismissal, and focus is back in it.
func TestADismissedDialogIsGoneInTheSameUpdate(t *testing.T) {
	isOpen := false
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true},
		makeReadingPlugin(func(interactions interactions) {
			if _, isDismissed := interactions.Has(dialogID, ui.InteractionDismiss, ui.ButtonNone); isDismissed {
				isOpen = false
			}
		}),
		makeDialogPlugin(&isOpen),
	)
	isOpen = true
	n.stepAndExpect(dialogFirstButtonID)

	n.tap(n.slot, input.KeyGamepadEast)
	n.stepAndExpect(1)

	if isOpen {
		t.Error("the dialog was not dismissed")
	}
}

// A key of the keyboard held repeats by the system's presses, and neither presses nor
// dismisses again by them.
func TestAKeyHeldPressesAndDismissesOnce(t *testing.T) {
	var change func(keys ui.WriteFocusKeys)
	isOpen := false
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, makeFocusKeysPlugin(&change), makeDialogPlugin(&isOpen))
	isOpen = true
	change = func(keys ui.WriteFocusKeys) {
		for action, want := range map[ui.NavigationAction]input.Key{
			ui.NavigationPress: input.KeyGamepadOK, ui.NavigationDismiss: input.KeyGamepadCancel,
		} {
			if got := slices.Collect(keys.Keys(action)); !slices.Equal(got, []input.Key{want}) {
				t.Errorf("action %d is bound to %v unless the game binds it", action, got)
			}
		}
		keys.SetKeys(ui.NavigationPress, input.KeyEnter)
		keys.SetKeys(ui.NavigationDismiss, input.KeyEscape)
	}
	n.stepAndExpect(dialogFirstButtonID)
	n.Step()

	for range 3 {
		n.KeyboardMouse().PressKey(n.window, input.KeyEnter)
	}
	n.stepAndExpectKinds(dialogFirstButtonID, ui.InteractionDown)
	n.KeyboardMouse().PressKey(n.window, input.KeyEnter)
	n.KeyboardMouse().ReleaseKey(n.window, input.KeyEnter)
	n.stepAndExpectKinds(dialogFirstButtonID, ui.InteractionUp, ui.InteractionClick)
	for range 3 {
		n.KeyboardMouse().PressKey(n.window, input.KeyEscape)
	}
	n.stepAndExpectKinds(dialogID, ui.InteractionDismiss)
	n.KeyboardMouse().PressKey(n.window, input.KeyEscape)
	n.stepAndExpectKinds(dialogID)
	// Nothing is bound to the gamepad's now.
	n.tap(n.slot, input.KeyGamepadSouth)
	n.stepAndExpectKinds(dialogID)
}

// Two gamepads' OK are one press, until neither is held.
func TestAPressIsHeldUntilNoGamepadHoldsIt(t *testing.T) {
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true})
	second := n.Gamepads().Connect(input.GamepadTypeXbox, "second")
	n.Gamepads().PressButton(n.slot, input.KeyGamepadSouth)
	n.Step()
	n.Gamepads().PressButton(second, input.KeyGamepadSouth)
	n.stepAndExpectKinds(1, ui.InteractionCancel, ui.InteractionDown)
	n.Gamepads().ReleaseButton(second, input.KeyGamepadSouth)
	n.stepAndExpectKinds(1)
	n.Gamepads().ReleaseButton(n.slot, input.KeyGamepadSouth)
	n.stepAndExpectKinds(1, ui.InteractionUp, ui.InteractionClick)
}

// Whether another window takes the keyboard focus or none has it, and the button is still
// held or let go of meanwhile, the press comes to one cancel.
func TestAPressIsLostWithTheKeyboardFocusOfItsWindow(t *testing.T) {
	for name, lose := range map[string]func(n *navigator){
		"to another window": func(n *navigator) { n.OpenWindow(windowSize) },
		"to none":           func(n *navigator) { n.SetFocused(n.window, false) },
	} {
		t.Run(name, func(t *testing.T) {
			n := newNavigator(t, &ui.Config{AlwaysShowFocus: true})
			n.Gamepads().PressButton(n.slot, input.KeyGamepadSouth)
			n.Step()

			lose(n)
			n.Step()
			n.Gamepads().ReleaseButton(n.slot, input.KeyGamepadSouth)
			n.Step()

			var kinds []ui.InteractionKind
			for _, told := range slices.Concat(n.Interactions()...) {
				if told.Kind != ui.InteractionFocusIn {
					kinds = append(kinds, told.Kind)
				}
			}
			if want := []ui.InteractionKind{ui.InteractionDown, ui.InteractionCancel}; !slices.Equal(kinds, want) {
				t.Errorf("told of %v, want %v", kinds, want)
			}
		})
	}
}

// Input holds a gamepad's button on where the focus is back by its run.
func TestAPressOutlivesTheFocusLostAndBackInOneUpdate(t *testing.T) {
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true})
	n.Step()
	n.Gamepads().PressButton(n.slot, input.KeyGamepadSouth)
	n.stepAndExpectKinds(1, ui.InteractionDown)
	n.SetFocused(n.window, false)
	n.SetFocused(n.window, true)
	n.stepAndExpectKinds(1)
	n.Gamepads().ReleaseButton(n.slot, input.KeyGamepadSouth)
	n.stepAndExpectKinds(1, ui.InteractionUp, ui.InteractionClick)
}

func TestAGamepadThatDisconnectsWhileOKIsHeldClicksNothing(t *testing.T) {
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true})
	n.Step()
	n.Gamepads().PressButton(n.slot, input.KeyGamepadSouth)
	n.stepAndExpectKinds(1, ui.InteractionDown)
	n.Gamepads().Disconnect(n.slot)
	n.stepAndExpectKinds(1, ui.InteractionCancel)

	// Pressed in the update it disconnects in, and then released in it too.
	slot := n.Gamepads().Connect(input.GamepadTypeXbox, "again")
	n.Gamepads().PressButton(slot, input.KeyGamepadSouth)
	n.Gamepads().Disconnect(slot)
	n.stepAndExpectKinds(1, ui.InteractionDown, ui.InteractionCancel)
	slot = n.Gamepads().Connect(input.GamepadTypeXbox, "again")
	n.tap(slot, input.KeyGamepadSouth)
	n.Gamepads().Disconnect(slot)
	n.stepAndExpectKinds(1, ui.InteractionDown, ui.InteractionUp, ui.InteractionClick)
}

func TestOKOfTheKeyboardGamepadClicksAsThePlayerReleasesItsKeyAlone(t *testing.T) {
	isMapped := true
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, testPlugin{name: "mapping", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Write[input.KeyboardGamepad]) kernel.NoResult {
			keys := input.ElevateKeyboardGamepad(handle)
			keys.Clear()
			if isMapped {
				keys.MapButton(input.KeySpace, input.KeyGamepadSouth)
			}
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}})
	n.Step()
	n.KeyboardMouse().PressKey(n.window, input.KeySpace)
	n.stepAndExpectKinds(1, ui.InteractionDown)
	n.KeyboardMouse().ReleaseKey(n.window, input.KeySpace)
	n.stepAndExpectKinds(1, ui.InteractionUp, ui.InteractionClick)

	n.KeyboardMouse().PressKey(n.window, input.KeySpace)
	n.stepAndExpectKinds(1, ui.InteractionDown)
	isMapped = false
	// Input takes the map in its next run.
	n.Step()
	n.stepAndExpectKinds(1, ui.InteractionCancel)
	n.KeyboardMouse().ReleaseKey(n.window, input.KeySpace)
	isMapped = true
	n.Step()

	n.KeyboardMouse().PressKey(n.window, input.KeySpace)
	n.SetFocused(n.window, false)
	n.stepAndExpectKinds(1, ui.InteractionDown, ui.InteractionCancel)
}

// The game focuses a row and has it shown in one update, and OK is held while it glides there,
// the wheel over what lies behind meanwhile moving no focus.
func TestARowFocusedAndScrolledIntoViewIsClickedWhereItHasGlided(t *testing.T) {
	const rowID gameID = 300
	isAsked := false
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, makeDeclaringPlugin(func(tree tree) {
		list := tree.Vertical().ID(dialogID).Top(50).ScrollY().MaxHeight(40)
		for row := range gameID(10) {
			list.Children(tree.Button(rowID + row).Width(10).Height(20))
		}
		tree.Add(1, list)
		if isAsked {
			tree.Focus(rowID + 9)
			tree.ScrollIntoView(rowID + 9)
		}
	}))
	isAsked = true
	n.stepAndExpect(rowID + 9)
	isAsked = false
	n.Gamepads().PressButton(n.slot, input.KeyGamepadSouth)
	n.KeyboardMouse().MovePointer(n.window, platform.Point{X: 5, Y: 5})
	n.KeyboardMouse().Scroll(n.window, platform.Point{Y: 1}, true)
	n.Step()
	n.Step()
	pressed, _ := n.Rect(rowID + 9)
	n.Gamepads().ReleaseButton(n.slot, input.KeyGamepadSouth)

	n.stepAndExpectKinds(rowID+9, ui.InteractionUp, ui.InteractionClick)

	click := lastInteractions(n.Harness)[1]
	if click.Rect != pressed || pressed.Y <= 70 || pressed.Y >= 230 {
		t.Errorf("the row was clicked at %+v, and lay at %+v, want it on its way from 230 to 70", click.Rect, pressed)
	}
	n.expectFocused(rowID + 9)
}

func TestADialogWithNoIDIsReportedOnceAndKeepsNothing(t *testing.T) {
	h, window := newWindowHarness(t)
	h.ExpectReport(ui.ReportKindFocusKeeperWithoutID)
	h.Declare(func(tree tree) { tree.Add(0, tree.Vertical(tree.Button(1)).KeepFocusInside()) })

	h.Step()
	h.Step()

	if id, found := h.Focused(window); found {
		t.Errorf("%d has focus", id)
	}
}
