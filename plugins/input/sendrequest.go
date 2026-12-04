package input

import (
	"context"
	"fmt"
	"slices"
	"strings"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/platform"
)

// sendDescription is the prose an agent reads of input_send.
const sendDescription = "Send input to the game as a player would, as a list of steps applied in order: " +
	"key_down, key_up, move, move_by, scroll, text, delay, gamepad_down, gamepad_up and gamepad_axis. " +
	"Steps with no delay between them land in " +
	"one run of the game's input: move, key_down KeyMouseLeft, key_up KeyMouseLeft in one call is a " +
	"complete click. A delay between key_down and key_up is a held press, and a move between them a " +
	"drag. In a window whose mouse the game makes act as touch, its pointer is inside only while " +
	"KeyMouseLeft is held, so a move alone hovers nothing and the same click is a tap. " +
	"Keys are input's names, such as KeyW, KeySpace, KeyEnter or KeyMouseLeft, for a position " +
	"on a US keyboard whatever the layout. A mouse button goes to the window the pointer is in, and " +
	"other keys and text to the focused window, or the main window while none has the focus. move, " +
	"move_by and scroll name a window by its title, the main window, the first opened of those open, " +
	"when left out, and are in that window's points, not a capture's pixels. text types characters and " +
	"presses no key: a game that reads keys needs key_down and key_up. The modifiers of a change are " +
	"those of the modifier keys held, yours and the player's. gamepad_down and gamepad_up press and " +
	"release a button of your own gamepad, named Agent, by its key name, such as KeyGamepadSouth, A on " +
	"an Xbox gamepad, and gamepad_axis moves one of its axes, such as GamepadAxisLeftX, to a value, " +
	"where it stays until you move it again: -1 to 1 for a stick, left and up negative, 0 to 1 for a " +
	"trigger. Your gamepad connects on your first gamepad step and never disconnects. A key or gamepad " +
	"button you press stays held until you release it, and your gamepad's axes where you put them, " +
	"whatever the focus does, and nothing is undone when you disconnect: the answer, as " +
	"input_state's, says what is held. At most 256 steps and 10 s of delays in all; a request beyond " +
	"them, or with a step it does not know, is refused with nothing applied. The call answers once the " +
	"game's input has run over its last steps: while the game does not run its input, as it may not " +
	"while paused, the call waits, and its delays separate nothing."

// sendStepCountLimit and sendDelayLimit are v1's caps of an input_send
// request: its steps, and its delays in all, which keep a held key's orphaned
// window far under the broker's timeout.
const (
	sendStepCountLimit = 256
	sendDelayLimit     = 10 * time.Second
)

// SendRequest is input_send's request: the steps an agent sends, applied in
// order, whole or not at all.
type SendRequest struct {
	Steps []SendStep `json:"steps" jsonschema:"the steps to apply, in order"`
}

// SendStep is one step of a SendRequest, of the kind its Kind names. Its other
// fields are those of every kind flattened, each kind reading its own.
type SendStep struct {
	// Kind is the step's kind: key_down, key_up, move, move_by, scroll, text,
	// delay, gamepad_down, gamepad_up or gamepad_axis. Another refuses the
	// whole request.
	Kind string `json:"do" jsonschema:"the step: key_down, key_up, move, move_by, scroll, text, delay, gamepad_down, gamepad_up or gamepad_axis"`
	// Key is the key key_down presses and key_up releases, of the keyboard or
	// mouse.
	Key Key `json:"key,omitempty" jsonschema:"key_down or key_up: the key or mouse button, such as KeyW or KeyMouseLeft"`
	// Window is the title of the window move, move_by and scroll act in, the
	// main window when empty.
	Window string `json:"window,omitempty" jsonschema:"move, move_by or scroll: the window's title; the main window, the first opened of those open, when left out"`
	// X and Y are where move puts the pointer, in the window's points.
	X float32 `json:"x,omitempty" jsonschema:"move: where to put the pointer across the window, in its points"`
	Y float32 `json:"y,omitempty" jsonschema:"move: where to put the pointer down the window, in its points"`
	// DeltaX and DeltaY are how far move_by moves the pointer, in the window's points,
	// or how far scroll scrolls, in points or, with Lines, in lines.
	DeltaX float32 `json:"dx,omitempty" jsonschema:"move_by or scroll: how far across, in the window's points, or lines for a scroll in lines; right is positive"`
	DeltaY float32 `json:"dy,omitempty" jsonschema:"move_by or scroll: how far down, in the window's points, or lines for a scroll in lines; down is positive"`
	// Lines is whether scroll counts lines, as a wheel does, rather than
	// points, as a touchpad does.
	Lines bool `json:"lines,omitempty" jsonschema:"scroll: whether dx and dy count lines, as a wheel does, rather than points"`
	// Text is what text types, one character after another.
	Text string `json:"text,omitempty" jsonschema:"text: the characters to type"`
	// Milliseconds is how long delay waits, in milliseconds of wall clock.
	Milliseconds int `json:"ms,omitempty" jsonschema:"delay: the milliseconds to wait before the next steps"`
	// Button is the button of the agent's gamepad gamepad_down presses and
	// gamepad_up releases, a gamepad button but KeyGamepadOK and
	// KeyGamepadCancel, which follow the button that means them.
	Button Key `json:"button,omitempty" jsonschema:"gamepad_down or gamepad_up: your gamepad's button, named by its position, such as KeyGamepadSouth, A on an Xbox gamepad"`
	// Axis is the axis of the agent's gamepad gamepad_axis moves, and Value
	// where it puts it: -1 to 1 for a stick, 0 to 1 for a trigger. A step
	// naming no axis moves GamepadAxisLeftX, the zero one, as JSON cannot tell
	// the two apart.
	Axis  GamepadAxis `json:"axis,omitempty" jsonschema:"gamepad_axis: your gamepad's axis, such as GamepadAxisLeftX"`
	Value float32     `json:"value,omitempty" jsonschema:"gamepad_axis: where to put the axis: -1 to 1 for a stick, left and up negative, 0 to 1 for a trigger"`
}

// sendSlot is the slot an input_send call crosses the kernel through.
type sendSlot = capability.Slot[SendRequest, StateResponse]

// sendEvent is the private event an input_send call publishes, whose task
// queues the call held in slot.
type sendEvent struct {
	slot sendSlot
}

// send is input_send's body: it refuses a request beyond the caps or with a
// step it does not know, and queues any other for ProcessInput to fold,
// answering once its last steps are folded.
func send(ctx context.Context, k *kernel.Kernel, request SendRequest) (StateResponse, error) {
	if err := checkSteps(request.Steps); err != nil {
		return StateResponse{}, err
	}
	slot := capability.MakeSlot[SendRequest, StateResponse](request)
	k.Publish(sendEvent{slot: slot})
	return slot.Wait(ctx)
}

// checkSteps answers the Unavailable refusing steps when they are more than
// sendStepCountLimit, delay more than sendDelayLimit in all, or hold a step of
// a kind there is none of, a key of no keyboard or mouse, a button of no
// gamepad or OK or cancel, an axis there is none of or a value beyond its
// range, or a delay running backwards, and nil for any others.
func checkSteps(steps []SendStep) error {
	if len(steps) > sendStepCountLimit {
		return capability.Unavailable{Reason: fmt.Sprintf("the request has %d steps; send up to %d and call again for the rest", len(steps), sendStepCountLimit)}
	}
	var delay time.Duration
	for index, step := range steps {
		switch step.Kind {
		case "key_down", "key_up":
			if !step.Key.isValid() || step.Key == KeyUnknown || step.Key.IsGamepadButton() {
				return capability.Unavailable{Reason: fmt.Sprintf("step %d names %v, which is no key of the keyboard or mouse", index, step.Key)}
			}
		case "delay":
			if step.Milliseconds < 0 {
				return capability.Unavailable{Reason: fmt.Sprintf("step %d delays for %d ms; a delay cannot run backwards", index, step.Milliseconds)}
			}
			delay += time.Duration(step.Milliseconds) * time.Millisecond
		case "gamepad_down", "gamepad_up":
			if step.Button == KeyGamepadOK || step.Button == KeyGamepadCancel {
				return capability.Unavailable{Reason: fmt.Sprintf("step %d names %v, which is held along with the button that means it: press KeyGamepadSouth for OK or KeyGamepadEast for cancel", index, step.Button)}
			}
			if !step.Button.IsGamepadButton() {
				return capability.Unavailable{Reason: fmt.Sprintf("step %d names %v, which is no gamepad button", index, step.Button)}
			}
		case "gamepad_axis":
			if !step.Axis.isValid() {
				return capability.Unavailable{Reason: fmt.Sprintf("step %d names %v, which is no gamepad axis", index, step.Axis)}
			}
			lowest := float32(-1)
			if step.Axis == GamepadAxisLeftTrigger || step.Axis == GamepadAxisRightTrigger {
				lowest = 0
			}
			if !(step.Value >= lowest && step.Value <= 1) {
				return capability.Unavailable{Reason: fmt.Sprintf("step %d moves %v to %v, beyond its range of %v to 1", index, step.Axis, step.Value, lowest)}
			}
		case "move", "move_by", "scroll", "text":
		default:
			return capability.Unavailable{Reason: fmt.Sprintf("step %d asks for %q, which is no step: use key_down, key_up, move, move_by, scroll, text, delay, gamepad_down, gamepad_up or gamepad_axis", index, step.Kind)}
		}
	}
	if delay > sendDelayLimit {
		return capability.Unavailable{Reason: fmt.Sprintf("the request delays for %v in all; one request may delay for up to %v, so split it, a key you pressed staying held between calls", delay, sendDelayLimit)}
	}
	return nil
}

// resolveWindows answers the window each of steps acts in, in manager's
// window state: for a move, a move_by and a scroll the open window titled as
// it names, or the main window, the first opened of those open, as manager's
// FirstOpenWindow answers it, the window canvas draws into for a camera
// naming no target, when it names none, and the main window for a key and text, which ProcessInput gives the
// focused or pointed window when there is one; none for a delay. It answers an
// Unavailable listing the open windows when no window is open, or a title
// names none of them or more than one.
func resolveWindows(manager *platform.WindowManager, steps []SendStep) ([]platform.Window, error) {
	var openWindows []platform.Window
	var titles []string
	for _, window := range manager.AppendWindows(nil) {
		if entry, found := manager.Entry(window); found && manager.IsOpen(window) {
			openWindows = append(openWindows, window)
			titles = append(titles, entry.Title)
		}
	}
	mainWindow := manager.FirstOpenWindow()
	windows := make([]platform.Window, len(steps))
	for index, step := range steps {
		if step.Kind == "delay" {
			continue
		}
		if mainWindow == (platform.Window{}) {
			return nil, capability.Unavailable{Reason: "no window is open: open one, or wait for the game to open its own"}
		}
		windows[index] = mainWindow
		if step.Window == "" || step.Kind != "move" && step.Kind != "move_by" && step.Kind != "scroll" {
			continue
		}
		first := slices.Index(titles, step.Window)
		if first < 0 || slices.Index(titles[first+1:], step.Window) >= 0 {
			return nil, capability.Unavailable{Reason: describeTitleMismatch(manager, step.Window, first >= 0, openWindows, titles)}
		}
		windows[index] = openWindows[first]
	}
	return windows, nil
}

// describeTitleMismatch answers why title names no one window of openWindows,
// titled titles: none has it, or, when found, more than one, and lists each
// with its title and size in manager's window state.
func describeTitleMismatch(manager *platform.WindowManager, title string, found bool, openWindows []platform.Window, titles []string) string {
	subject := "no open window is"
	if found {
		subject = "more than one open window is"
	}
	var reason strings.Builder
	fmt.Fprintf(&reason, "%s titled %q; the open windows are", subject, title)
	for index, window := range openWindows {
		if index > 0 {
			reason.WriteString(",")
		}
		size := manager.Size(window)
		fmt.Fprintf(&reason, " %q (%dx%d points)", titles[index], size.Width, size.Height)
	}
	return reason.String()
}
