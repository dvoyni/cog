package input_test

import (
	"errors"
	"reflect"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/platform"
)

// expectRuns checks the events of each run a call published against want,
// those of each run the player's equivalent published.
func expectRuns(t *testing.T, what string, got, want [][]any) {
	t.Helper()
	if !reflect.DeepEqual(got, want) {
		t.Errorf("%s published, run by run,\n%v\nwant, as the player's did,\n%v", what, got, want)
	}
}

// expectAnswered fails the test unless result answered with no error.
func expectAnswered(t *testing.T, what string, result sendResult) {
	t.Helper()
	if result.err != nil {
		t.Fatalf("%s: input_send answered %v", what, result.err)
	}
}

// A move, key_down and key_up in one call are a click in one run, which
// publishes what a player's click there does: the pointer entering the window
// named and moving to the point, and the button's press and release there. The
// call answers the state that run left.
func TestAnAgentsClickArrivesAsAPlayersInOneRun(t *testing.T) {
	player := spawnSources(t)
	player.keyboardMouse.MovePointer(player.second, platform.Point{X: 10, Y: 20})
	player.keyboardMouse.PressKey(player.second, input.KeyMouseLeft)
	player.keyboardMouse.ReleaseKey(player.second, input.KeyMouseLeft)
	want := [][]any{player.pumpRun()}

	agent := spawnSources(t)
	result := agent.send(
		input.SendStep{Kind: "move", Window: "second", X: 10, Y: 20},
		input.SendStep{Kind: "key_down", Key: input.KeyMouseLeft},
		input.SendStep{Kind: "key_up", Key: input.KeyMouseLeft},
	)
	expectAnswered(t, "a click", result)
	expectRuns(t, "a click", result.runs, want)
	wantState := input.StateResponse{
		Keys:      []input.HeldKeyEntry{},
		Modifiers: []string{},
		Pointers:  []input.PointerEntry{{Window: "first"}, {Window: "second", X: 10, Y: 20, Inside: true}},
		Gamepads:  []input.GamepadEntry{},
	}
	if !reflect.DeepEqual(result.response, wantState) {
		t.Errorf("a click answered\n%+v\nwant\n%+v", result.response, wantState)
	}
}

// A delay splits a call into runs: a key pressed, held for the delay and
// released arrives as a player's held key does, its press in one run and its
// release in a later one, no sooner than the delay.
func TestAnAgentsHoldArrivesAsAPlayersAcrossRuns(t *testing.T) {
	player := spawnSources(t)
	player.keyboardMouse.PressKey(player.second, input.KeyW)
	press := player.pumpRun()
	player.keyboardMouse.ReleaseKey(player.second, input.KeyW)
	want := [][]any{press, player.pumpRun()}

	agent := spawnSources(t)
	started := time.Now()
	result := agent.send(
		input.SendStep{Kind: "key_down", Key: input.KeyW},
		input.SendStep{Kind: "delay", Milliseconds: 50},
		input.SendStep{Kind: "key_up", Key: input.KeyW},
	)
	expectAnswered(t, "a hold", result)
	expectRuns(t, "a hold", result.runs, want)
	if held := time.Since(started); held < 50*time.Millisecond {
		t.Errorf("a hold of 50 ms answered after %v", held)
	}
}

// A drag in the main window, named by no title, presses the button at one
// point, moves while it is held and releases it at another, the press and the
// release in the window the pointer is in, though another has the focus.
func TestAnAgentsDragArrivesAsAPlayersInTheMainWindow(t *testing.T) {
	player := spawnSources(t)
	player.keyboardMouse.MovePointer(player.first, platform.Point{X: 10, Y: 10})
	player.keyboardMouse.PressKey(player.first, input.KeyMouseLeft)
	press := player.pumpRun()
	player.keyboardMouse.MovePointer(player.first, platform.Point{X: 30, Y: 40})
	player.keyboardMouse.ReleaseKey(player.first, input.KeyMouseLeft)
	want := [][]any{press, player.pumpRun()}

	agent := spawnSources(t)
	result := agent.send(
		input.SendStep{Kind: "move", X: 10, Y: 10},
		input.SendStep{Kind: "key_down", Key: input.KeyMouseLeft},
		input.SendStep{Kind: "delay", Milliseconds: 20},
		input.SendStep{Kind: "move_by", DeltaX: 20, DeltaY: 30},
		input.SendStep{Kind: "key_up", Key: input.KeyMouseLeft},
	)
	expectAnswered(t, "a drag", result)
	expectRuns(t, "a drag", result.runs, want)
}

// Keys pressed with a modifier carry the modifiers of the keys held, the
// modifier's own as it goes down and not as it comes up, text is typed in the
// focused window, and a scroll is at the pointer with the modifiers held, as a
// player's are.
func TestAnAgentsKeysTextAndScrollArriveAsAPlayers(t *testing.T) {
	player := spawnSources(t)
	player.keyboardMouse.MovePointer(player.second, platform.Point{X: 5, Y: 6})
	player.keyboardMouse.PressKey(player.second, input.KeyLeftShift)
	player.keyboardMouse.PressKey(player.second, input.KeyA)
	player.keyboardMouse.Scroll(player.second, platform.Point{Y: 3}, true)
	player.keyboardMouse.ReleaseKey(player.second, input.KeyA)
	player.keyboardMouse.ReleaseKey(player.second, input.KeyLeftShift)
	player.keyboardMouse.Type(player.second, "Aé")
	want := [][]any{player.pumpRun()}

	agent := spawnSources(t)
	result := agent.send(
		input.SendStep{Kind: "move", Window: "second", X: 5, Y: 6},
		input.SendStep{Kind: "key_down", Key: input.KeyLeftShift},
		input.SendStep{Kind: "key_down", Key: input.KeyA},
		input.SendStep{Kind: "scroll", Window: "second", DeltaY: 3, Lines: true},
		input.SendStep{Kind: "key_up", Key: input.KeyA},
		input.SendStep{Kind: "key_up", Key: input.KeyLeftShift},
		input.SendStep{Kind: "text", Text: "Aé"},
	)
	expectAnswered(t, "keys, a scroll and text", result)
	expectRuns(t, "keys, a scroll and text", result.runs, want)
}

// A key the agent pressed outlasts the focus: losing it releases the player's
// keys, made up, and not the agent's, which input_state marks as the agent's
// until the agent's own release ends it.
func TestAFocusLossReleasesThePlayersKeysAndNotTheAgents(t *testing.T) {
	h := spawnSources(t)
	result := h.send(input.SendStep{Kind: "key_down", Key: input.KeyW})
	expectAnswered(t, "a key pressed", result)
	if want := []input.HeldKeyEntry{{Key: input.KeyW, Agent: true}}; !reflect.DeepEqual(result.response.Keys, want) {
		t.Errorf("a key pressed answered the keys %+v, want %+v", result.response.Keys, want)
	}
	h.keyboardMouse.PressKey(h.second, input.KeyA)
	h.pump()
	h.takePublished()

	h.windows.SetFocused(h.second, false)
	h.keyboardMouse.SetFocused(h.second, false)
	want := []any{input.KeyEvent{Window: h.second, Key: input.KeyA, MadeUp: true}}
	if got := h.pumpRun(); !reflect.DeepEqual(got, want) {
		t.Errorf("the focus lost published\n%v\nwant\n%v", got, want)
	}
	h.expectState("the focus lost", input.StateResponse{
		Keys:      []input.HeldKeyEntry{{Key: input.KeyW, Agent: true}},
		Modifiers: []string{},
		Pointers:  []input.PointerEntry{{Window: "first"}, {Window: "second"}},
		Gamepads:  []input.GamepadEntry{},
	})

	result = h.send(input.SendStep{Kind: "key_up", Key: input.KeyW})
	expectAnswered(t, "the agent's key released", result)
	expectRuns(t, "the agent's key released with no window focused", result.runs, [][]any{{input.KeyEvent{Window: h.first, Key: input.KeyW}}})
	if len(result.response.Keys) != 0 {
		t.Errorf("the agent's key released answered the keys %+v, want none", result.response.Keys)
	}
}

// The first gamepad step connects the agent's gamepad, "Agent", of
// GamepadTypeUnknown, and its button presses and axis moves arrive as those of
// a gamepad a source connected so do: the connection, then the button's press
// and OK's in the focused window, and the axis where the step put it, which the
// call answers. Its release arrives as the player's does.
func TestAnAgentsGamepadPlaysAsAConnectedOne(t *testing.T) {
	player := spawnSources(t)
	slot := player.gamepads.Connect(input.GamepadTypeUnknown, "Agent")
	player.gamepads.PressButton(slot, input.KeyGamepadSouth)
	player.gamepads.MoveAxis(slot, input.GamepadAxisLeftX, -0.5)
	press := player.pumpRun()
	player.gamepads.ReleaseButton(slot, input.KeyGamepadSouth)
	release := player.pumpRun()

	agent := spawnSources(t)
	result := agent.send(
		input.SendStep{Kind: "gamepad_down", Button: input.KeyGamepadSouth},
		input.SendStep{Kind: "gamepad_axis", Axis: input.GamepadAxisLeftX, Value: -0.5},
	)
	expectAnswered(t, "a gamepad pressed", result)
	expectRuns(t, "a gamepad pressed", result.runs, [][]any{press})
	wantGamepads := []input.GamepadEntry{{
		Name:    "Agent",
		Type:    "GamepadTypeUnknown",
		Buttons: []input.Key{input.KeyGamepadSouth, input.KeyGamepadOK},
		Axes:    makeAxes(-0.5),
	}}
	if !reflect.DeepEqual(result.response.Gamepads, wantGamepads) {
		t.Errorf("a gamepad pressed answered the gamepads\n%+v\nwant\n%+v", result.response.Gamepads, wantGamepads)
	}

	result = agent.send(input.SendStep{Kind: "gamepad_up", Button: input.KeyGamepadSouth})
	expectAnswered(t, "a gamepad released", result)
	expectRuns(t, "a gamepad released", result.runs, [][]any{release})
}

// With no window focused, a source's gamepad is put at rest, its button's
// release made up, while the agent's stays as the agent left it: its button
// held and its axis where the agent put it. The agent still presses and
// releases its buttons, in no window, until it moves the axis back.
func TestNoWindowFocusedLeavesTheAgentsGamepadAsTheAgentLeftIt(t *testing.T) {
	h := spawnSources(t)
	result := h.send(
		input.SendStep{Kind: "gamepad_down", Button: input.KeyGamepadNorth},
		input.SendStep{Kind: "gamepad_axis", Axis: input.GamepadAxisRightTrigger, Value: 1},
	)
	expectAnswered(t, "the agent's gamepad pressed", result)
	agentGamepad := result.runs[0][0].(input.GamepadConnectedEvent).Gamepad
	slot := h.gamepads.Connect(input.GamepadTypeXbox, "Pad")
	h.gamepads.PressButton(slot, input.KeyGamepadNorth)
	h.gamepads.MoveAxis(slot, input.GamepadAxisRightTrigger, 0.5)
	playerGamepad := h.pumpRun()[0].(input.GamepadConnectedEvent).Gamepad

	h.windows.SetFocused(h.second, false)
	want := []any{input.KeyEvent{Window: h.second, Gamepad: playerGamepad, Key: input.KeyGamepadNorth, MadeUp: true}}
	if got := h.pumpRun(); !reflect.DeepEqual(got, want) {
		t.Errorf("the focus lost published\n%v\nwant\n%v", got, want)
	}
	h.expectState("the focus lost", input.StateResponse{
		Keys:      []input.HeldKeyEntry{},
		Modifiers: []string{},
		Pointers:  []input.PointerEntry{{Window: "first"}, {Window: "second"}},
		Gamepads: []input.GamepadEntry{
			{Name: "Agent", Type: "GamepadTypeUnknown", Buttons: []input.Key{input.KeyGamepadNorth}, Axes: makeTriggerAxes(1)},
			{Slot: slot, Name: "Pad", Type: "GamepadTypeXbox", Buttons: []input.Key{}, Axes: makeTriggerAxes(0)},
		},
	})

	result = h.send(
		input.SendStep{Kind: "gamepad_down", Button: input.KeyGamepadWest},
		input.SendStep{Kind: "gamepad_up", Button: input.KeyGamepadNorth},
		input.SendStep{Kind: "gamepad_axis", Axis: input.GamepadAxisRightTrigger},
	)
	expectAnswered(t, "the agent's gamepad played with no window focused", result)
	expectRuns(t, "the agent's gamepad played with no window focused", result.runs, [][]any{{
		input.KeyEvent{Gamepad: agentGamepad, Key: input.KeyGamepadWest, Pressed: true},
		input.KeyEvent{Gamepad: agentGamepad, Key: input.KeyGamepadNorth},
	}})
	if want := makeTriggerAxes(0); !reflect.DeepEqual(result.response.Gamepads[0].Axes, want) {
		t.Errorf("the agent's axis moved back answered the axes %+v, want %+v", result.response.Gamepads[0].Axes, want)
	}
}

// A request beyond the caps, with a step input does not know, a key of no
// keyboard or mouse, a button of no gamepad or OK, an axis there is none of or
// a value beyond an axis's range, a delay running backwards or a window no open
// one is titled, is refused with Unavailable, saying why, and nothing of it is
// applied: its key is not pressed and no run publishes anything.
func TestARefusedRequestAppliesNothing(t *testing.T) {
	press := input.SendStep{Kind: "key_down", Key: input.KeyW}
	tooMany := make([]input.SendStep, 257)
	for index := range tooMany {
		tooMany[index] = press
	}
	for _, test := range []struct {
		name  string
		steps []input.SendStep
		want  string
	}{
		{"too many steps", tooMany, "the request has 257 steps; send up to 256"},
		{"too long delays", []input.SendStep{press, {Kind: "delay", Milliseconds: 6000}, {Kind: "delay", Milliseconds: 4001}}, "the request delays for 10.001s in all"},
		{"an unknown step", []input.SendStep{press, {Kind: "jump"}}, `step 1 asks for "jump", which is no step`},
		{"a gamepad button", []input.SendStep{press, {Kind: "key_down", Key: input.KeyGamepadSouth}}, "step 1 names KeyGamepadSouth, which is no key of the keyboard or mouse"},
		{"no key", []input.SendStep{press, {Kind: "key_up"}}, "step 1 names KeyUnknown"},
		{"a delay backwards", []input.SendStep{press, {Kind: "delay", Milliseconds: -1}}, "step 1 delays for -1 ms"},
		{"a keyboard key on the gamepad", []input.SendStep{press, {Kind: "gamepad_down", Button: input.KeyA}}, "step 1 names KeyA, which is no gamepad button"},
		{"no gamepad button", []input.SendStep{press, {Kind: "gamepad_up"}}, "step 1 names KeyUnknown, which is no gamepad button"},
		{"OK", []input.SendStep{press, {Kind: "gamepad_down", Button: input.KeyGamepadOK}}, "step 1 names KeyGamepadOK, which is held along with the button that means it"},
		{"no gamepad axis", []input.SendStep{press, {Kind: "gamepad_axis", Axis: input.GamepadAxis(6)}}, "step 1 names GamepadAxis(6), which is no gamepad axis"},
		{"a stick beyond its range", []input.SendStep{press, {Kind: "gamepad_axis", Axis: input.GamepadAxisLeftY, Value: -1.5}}, "step 1 moves GamepadAxisLeftY to -1.5, beyond its range of -1 to 1"},
		{"a trigger beyond its range", []input.SendStep{press, {Kind: "gamepad_axis", Axis: input.GamepadAxisLeftTrigger, Value: -0.5}}, "step 1 moves GamepadAxisLeftTrigger to -0.5, beyond its range of 0 to 1"},
		{"an unknown window", []input.SendStep{press, {Kind: "move", Window: "third"}}, `no open window is titled "third"; the open windows are "first" (640x480 points), "second" (800x600 points)`},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := spawnSources(t)
			result := h.send(test.steps...)
			var unavailable capability.Unavailable
			if !errors.As(result.err, &unavailable) || !strings.Contains(unavailable.Reason, test.want) {
				t.Fatalf("input_send answered %v, want Unavailable saying %q", result.err, test.want)
			}
			result.runs = append(result.runs, h.pumpRun())
			expectRuns(t, "the refused request", result.runs, [][]any{nil})
			h.expectState("the refused request", input.StateResponse{
				Keys:      []input.HeldKeyEntry{},
				Modifiers: []string{},
				Pointers:  []input.PointerEntry{{Window: "first"}, {Window: "second"}},
				Gamepads:  []input.GamepadEntry{},
			})
		})
	}
}

// Calls sent together from many goroutines while input runs each answer once
// all their steps are folded, and leave nothing held. Run it with -race.
func TestCallsSentTogetherAreEachFoldedWhole(t *testing.T) {
	h := spawnSources(t)
	const callCount = 5
	keys := []input.Key{input.KeyA, input.KeyB, input.KeyC, input.KeyD, input.KeyE, input.KeyF, input.KeyG, input.KeyH}
	var group sync.WaitGroup
	errorList := make(chan error, len(keys)*callCount)
	for _, key := range keys {
		group.Go(func() {
			for range callCount {
				_, err := h.caller.caller.Call[input.StateResponse](h.kernel, input.PluginName, "send", input.SendRequest{Steps: []input.SendStep{
					{Kind: "key_down", Key: key},
					{Kind: "move", X: 1, Y: 2},
					{Kind: "delay", Milliseconds: 1},
					{Kind: "text", Text: "x"},
					{Kind: "key_up", Key: key},
				}})
				errorList <- err
			}
		})
	}
	done := make(chan struct{})
	go func() {
		group.Wait()
		close(done)
	}()
	runs := h.pumpUntil(done)
	close(errorList)
	for err := range errorList {
		if err != nil {
			t.Errorf("input_send answered %v", err)
		}
	}
	pressCount := 0
	for _, run := range runs {
		for _, event := range run {
			if keyEvent, ok := event.(input.KeyEvent); ok && keyEvent.Pressed {
				pressCount++
			}
		}
	}
	if pressCount != len(keys)*callCount {
		t.Errorf("the calls pressed %d keys, want %d", pressCount, len(keys)*callCount)
	}
	h.expectState("every call answered", input.StateResponse{
		Keys:      []input.HeldKeyEntry{},
		Modifiers: []string{},
		Pointers:  []input.PointerEntry{{Window: "first", X: 1, Y: 2, Inside: true}, {Window: "second"}},
		Gamepads:  []input.GamepadEntry{},
	})
}
