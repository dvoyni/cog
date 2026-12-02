package input

import "github.com/dvoyni/cog/plugins/platform"

// stateDescription is the prose an agent reads of input_state.
const stateDescription = "What input holds as of its last run: every key and mouse button held, " +
	"those you pressed marked; the modifiers in force; each window's pointer, by the window's title, " +
	"where it is in the window's points and whether it is inside; and every gamepad connected, with its " +
	"slot, name, type, the buttons it holds and where its axes are. Changes nothing. Use it to check " +
	"whether the game really sees a key you hold, or to find a key left held by an earlier call."

// StateRequest is input_state's request, which asks nothing.
type StateRequest struct{}

// StateResponse is input_state's answer: what State held as of the last
// ProcessInput run.
type StateResponse struct {
	// Keys is every key of the keyboard and mouse held, in Key order.
	Keys []HeldKeyEntry `json:"keys" jsonschema:"every key and mouse button held"`
	// Modifiers is the modifiers in force, by their names, in bit order: those
	// of the modifier keys held, and the lock states as the keyboard last
	// reported them.
	Modifiers []string `json:"modifiers" jsonschema:"the modifiers in force, such as ModifierShift or ModifierCapsLock"`
	// Pointers is the pointer of each window, in the order they were opened.
	Pointers []PointerEntry `json:"pointers" jsonschema:"the pointer of each window, in the order they were opened"`
	// Gamepads is every gamepad connected, in the order they connected.
	Gamepads []GamepadEntry `json:"gamepads" jsonschema:"every gamepad connected, in the order they connected"`
}

// HeldKeyEntry is one key held, in StateResponse.
type HeldKeyEntry struct {
	Key Key `json:"key" jsonschema:"the key's name, such as KeyW or KeyMouseLeft"`
	// Agent is whether the agent pressed the key, which then stays held until
	// the agent releases it.
	Agent bool `json:"agent" jsonschema:"whether you pressed it, so only your release ends it"`
}

// PointerEntry is one window's pointer, in StateResponse.
type PointerEntry struct {
	Window string `json:"window" jsonschema:"the window's title"`
	// X and Y are where the pointer last was in the window, in its points.
	X float32 `json:"x" jsonschema:"where the pointer last was across the window, in its points"`
	Y float32 `json:"y" jsonschema:"where the pointer last was down the window, in its points"`
	// Inside is whether the pointer is over the window, which a hidden one
	// never is.
	Inside bool `json:"inside" jsonschema:"whether the pointer is over the window"`
}

// GamepadEntry is one gamepad connected, in StateResponse.
type GamepadEntry struct {
	// Slot is the one its source reports it in, which means nothing for the
	// keyboard gamepad.
	Slot int    `json:"slot" jsonschema:"the slot its source reports it in"`
	Name string `json:"name" jsonschema:"what the gamepad calls itself"`
	// Type is its GamepadType's name.
	Type string `json:"type" jsonschema:"what is printed on its buttons, such as GamepadTypeXbox"`
	// Buttons is every button it holds, in Key order.
	Buttons []Key `json:"buttons" jsonschema:"every button it holds, such as KeyGamepadSouth"`
	// Axes is where each of its axes is, in GamepadAxis order.
	Axes []GamepadAxisEntry `json:"axes" jsonschema:"where each of its axes is"`
}

// GamepadAxisEntry is where one axis of a gamepad is, in GamepadEntry.
type GamepadAxisEntry struct {
	// Axis is the GamepadAxis's name.
	Axis  string  `json:"axis" jsonschema:"the axis, such as GamepadAxisLeftX"`
	Value float32 `json:"value" jsonschema:"where the axis is: -1 to 1 for a stick, left and up negative, 0 to 1 for a trigger"`
}

// makeStateResponse answers what state holds, the lock states as processor
// last saw them reported, and each window's pointer named by its title in
// manager, a window manager no longer has left out. It shares no memory with
// any of them.
func makeStateResponse(state *State, processor *changeProcessor, manager *platform.WindowManager) StateResponse {
	response := StateResponse{Keys: []HeldKeyEntry{}, Modifiers: []string{}, Pointers: []PointerEntry{}, Gamepads: []GamepadEntry{}}
	modifiers := processor.modifiers & (ModifierCapsLock | ModifierNumLock)
	for key := range keyCount {
		if state.keyboardMouse.held.has(key) {
			response.Keys = append(response.Keys, HeldKeyEntry{Key: key, Agent: state.agentKeys.has(key)})
			modifiers |= key.modifier()
		}
	}
	for bit, name := range modifierNames {
		if modifiers&(1<<bit) != 0 {
			response.Modifiers = append(response.Modifiers, name)
		}
	}
	for _, pointer := range state.pointers {
		entry, open := manager.Entry(pointer.window)
		if !open {
			continue
		}
		response.Pointers = append(response.Pointers, PointerEntry{
			Window: entry.Title,
			X:      pointer.position.X,
			Y:      pointer.position.Y,
			Inside: pointer.inside && !pointer.hidden,
		})
	}
	for index := range state.gamepads {
		gamepad := &state.gamepads[index]
		if !gamepad.connected {
			continue
		}
		gamepadEntry := GamepadEntry{
			Slot:    gamepad.slot,
			Name:    gamepad.name,
			Type:    gamepadTypeNames[gamepad.gamepadType],
			Buttons: []Key{},
			Axes:    make([]GamepadAxisEntry, gamepadAxisCount),
		}
		for key := KeyGamepadSouth; key.IsGamepadButton(); key++ {
			if gamepad.buttons.held.has(key) {
				gamepadEntry.Buttons = append(gamepadEntry.Buttons, key)
			}
		}
		for axis, name := range gamepadAxisNames {
			gamepadEntry.Axes[axis] = GamepadAxisEntry{Axis: name, Value: state.GamepadAxis(gamepad.gamepad, GamepadAxis(axis))}
		}
		response.Gamepads = append(response.Gamepads, gamepadEntry)
	}
	return response
}

// modifierNames is each Modifiers bit's name, by its place.
var modifierNames = [...]string{
	"ModifierShift",
	"ModifierControl",
	"ModifierAlt",
	"ModifierSuper",
	"ModifierCapsLock",
	"ModifierNumLock",
}

// gamepadTypeNames is each GamepadType's name, by its value.
var gamepadTypeNames = [gamepadTypeCount]string{
	GamepadTypeUnknown:     "GamepadTypeUnknown",
	GamepadTypeXbox:        "GamepadTypeXbox",
	GamepadTypePlayStation: "GamepadTypePlayStation",
	GamepadTypeSwitch:      "GamepadTypeSwitch",
	GamepadTypeSteamDeck:   "GamepadTypeSteamDeck",
	GamepadTypeKeyboard:    "GamepadTypeKeyboard",
}

// gamepadAxisNames is each GamepadAxis's name, by its value.
var gamepadAxisNames = [gamepadAxisCount]string{
	GamepadAxisLeftX:        "GamepadAxisLeftX",
	GamepadAxisLeftY:        "GamepadAxisLeftY",
	GamepadAxisRightX:       "GamepadAxisRightX",
	GamepadAxisRightY:       "GamepadAxisRightY",
	GamepadAxisLeftTrigger:  "GamepadAxisLeftTrigger",
	GamepadAxisRightTrigger: "GamepadAxisRightTrigger",
}
