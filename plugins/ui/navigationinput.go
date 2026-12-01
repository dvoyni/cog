package ui

import (
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// navigationInput makes libs/ui's presses and releases of navigation actions from keys and
// sticks, as FocusKeys binds them.
type navigationInput struct {
	// stickThreshold is how far a stick is pushed to count as a direction, and to scroll, and
	// wasPushed whether it was that far at the last update, indexed by the direction.
	stickThreshold float32
	wasPushed      [NavigationRight + 1]bool
	// presses are the keys and stick directions pressing an action now.
	presses []navigationPress
	// scrollSpeed is how far a stick at its end scrolls in a second, in the window's points,
	// and scrolledWindow the window a stick pushed from here on scrolls in: the one that had
	// the keyboard focus as it was last at rest, zero for none.
	scrollSpeed    float32
	scrolledWindow platform.Window
}

// appendKey appends to events what key's press or release is of the actions keys binds it
// to, and answers it. keyboardKey is the key of the keyboard that presses it, itself or through the
// keyboard gamepad, KeyUnknown where none does.
func (n *navigationInput) appendKey(events []inputEvent, key input.KeyEvent, keyboardKey input.Key, keys *focusKeys) []inputEvent {
	if !key.Pressed {
		return n.appendReleases(events, key.MadeUp, func(press navigationPress) bool {
			return press.key == key.Key && press.gamepad == key.Gamepad
		})
	}
	isOfOther := key.Gamepad != input.Gamepad{} && keys.gamepad != input.Gamepad{} && key.Gamepad != keys.gamepad
	if isOfOther {
		return events
	}
	for index, bound := range keys.keys {
		if !slices.Contains(bound, key.Key) {
			continue
		}
		action := NavigationAction(index)
		if !key.Repeat {
			n.presses = append(n.presses, navigationPress{action: action, window: key.Window, key: key.Key, gamepad: key.Gamepad})
		}
		events = append(events, inputEvent{
			Kind:          engine.InputEventNavigationPress,
			Window:        key.Window,
			Key:           int32(keyboardKey),
			Action:        action,
			RepeatsItself: !key.Key.IsGamepadButton(),
			IsRepeat:      key.Repeat,
		})
	}
	return events
}

// appendLevels appends to events, behind the update's keys, what no event tells of: the
// releases, made up, of what was pressed in a window that focused, the one with the keyboard
// focus, zero for none, is not any more, as of a gamepad's button, which input goes on holding
// as the focus moves from one window to another, and which presses nothing in that until it is
// pressed anew; and the presses and releases of the directions of the stick that moves focus, and
// what the one that scrolls does in timePassed, as keys binds them and state has them. It
// answers it.
func (n *navigationInput) appendLevels(events []inputEvent, state *input.State, keys *focusKeys, focused platform.Window, timePassed time.Duration) []inputEvent {
	events = n.appendReleases(events, true, func(press navigationPress) bool { return press.window != focused })
	x, y := keys.moveStick.read(state, keys.gamepad)
	pushes := [...]float32{NavigationUp: -y, NavigationDown: y, NavigationLeft: -x, NavigationRight: x}
	for action := NavigationUp; action <= NavigationRight; action++ {
		isPushed := pushes[action] > n.stickThreshold
		switch {
		case isPushed && !n.wasPushed[action]:
			n.presses = append(n.presses, navigationPress{action: action, window: focused})
			events = append(events, inputEvent{Kind: engine.InputEventNavigationPress, Window: focused, Action: action})
		case !isPushed && n.wasPushed[action]:
			events = n.appendReleases(events, false, func(press navigationPress) bool { return press.isStick() && press.action == action })
		}
		n.wasPushed[action] = isPushed
	}
	return n.appendScroll(events, state, keys, focused, timePassed)
}

// appendScroll appends to events what the stick that scrolls does in focused in timePassed, and
// answers it. One that was pushed as another window had the keyboard focus, or none, scrolls
// nothing until it is pushed anew.
func (n *navigationInput) appendScroll(events []inputEvent, state *input.State, keys *focusKeys, focused platform.Window, timePassed time.Duration) []inputEvent {
	x, y := keys.scrollStick.read(state, keys.gamepad)
	push := m.Vec2{X: n.findScrollPush(x), Y: n.findScrollPush(y)}
	if push == (m.Vec2{}) {
		n.scrolledWindow = focused
		return events
	}
	if focused == (platform.Window{}) || n.scrolledWindow != focused {
		n.scrolledWindow = platform.Window{}
		return events
	}
	return append(events, inputEvent{
		Kind:        engine.InputEventNavigationScroll,
		Window:      focused,
		ScrollDelta: push.MulS(n.scrollSpeed * float32(timePassed.Seconds())),
	})
}

// findScrollPush answers how far a stick at value along an axis, 1 being its end, is pushed past
// the threshold, as a share of the way from that to the end: zero at the threshold and below it.
func (n *navigationInput) findScrollPush(value float32) float32 {
	switch {
	case value > n.stickThreshold:
		return (value - n.stickThreshold) / (1 - n.stickThreshold)
	case value < -n.stickThreshold:
		return (value + n.stickThreshold) / (1 - n.stickThreshold)
	}
	return 0
}

// appendReleases appends to events the releases, made up or not, of the presses that isReleased
// is true of, each unless another presses the action too, and answers it.
func (n *navigationInput) appendReleases(events []inputEvent, isMadeUp bool, isReleased func(press navigationPress) bool) []inputEvent {
	for index := 0; index < len(n.presses); {
		press := n.presses[index]
		if !isReleased(press) {
			index++
			continue
		}
		n.presses = slices.Delete(n.presses, index, index+1)
		if !slices.ContainsFunc(n.presses, func(other navigationPress) bool {
			return other.action == press.action && other.window == press.window
		}) {
			events = append(events, inputEvent{
				Kind:     engine.InputEventNavigationRelease,
				Window:   press.window,
				Action:   press.action,
				IsMadeUp: isMadeUp,
			})
		}
	}
	return events
}

// navigationPress is a key or a stick's direction pressing an action.
type navigationPress struct {
	action NavigationAction
	window platform.Window
	// key and gamepad are the key's, zero where it is a stick.
	key     input.Key
	gamepad input.Gamepad
}

// isStick is whether it is a stick's direction.
func (press navigationPress) isStick() bool { return press.key == input.KeyUnknown }
