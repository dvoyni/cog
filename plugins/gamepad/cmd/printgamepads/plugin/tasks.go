package plugin

import (
	"fmt"
	"slices"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
)

// axisStep is how far an axis moves before it is printed again: a stick at rest
// is never still.
const axisStep = 0.1

// typeNames is what each gamepad type is printed as.
var typeNames = [...]string{
	input.GamepadTypeUnknown:     "unknown",
	input.GamepadTypeXbox:        "Xbox",
	input.GamepadTypePlayStation: "PlayStation",
	input.GamepadTypeSwitch:      "Switch",
	input.GamepadTypeSteamDeck:   "Steam Deck",
	input.GamepadTypeKeyboard:    "keyboard",
}

// axisNames is what each gamepad axis is printed as.
var axisNames = [...]string{
	input.GamepadAxisLeftX:        "LeftX",
	input.GamepadAxisLeftY:        "LeftY",
	input.GamepadAxisRightX:       "RightX",
	input.GamepadAxisRightY:       "RightY",
	input.GamepadAxisLeftTrigger:  "LeftTrigger",
	input.GamepadAxisRightTrigger: "RightTrigger",
}

// printGamepads prints each gamepad that connected or disconnected in the last
// run, each button it pressed or released, and each axis that moved by axisStep
// or came to rest at 0 since it was printed.
func printGamepads(_ *kernel.Kernel, _ kernel.NoArg, printedHandle kernel.Write[*printedGamepads], stateHandle kernel.Read[*input.State]) kernel.NoResult {
	printed := printedHandle.Get()
	state := stateHandle.Get()
	printed.gamepads = slices.DeleteFunc(printed.gamepads, func(known printedGamepad) bool {
		if state.IsGamepadConnected(known.gamepad) {
			return false
		}
		printButtons(state, known)
		fmt.Printf("gamepad %d disconnected\n", known.number)
		return true
	})
	for gamepad := range state.Gamepads() {
		index := slices.IndexFunc(printed.gamepads, func(known printedGamepad) bool { return known.gamepad == gamepad })
		if index < 0 {
			index = len(printed.gamepads)
			printed.lastNumber++
			printed.gamepads = append(printed.gamepads, printedGamepad{gamepad: gamepad, number: printed.lastNumber})
			fmt.Printf("gamepad %d connected: %q, type %s\n", printed.lastNumber, state.GamepadName(gamepad), typeNames[state.GamepadType(gamepad)])
		}
		known := &printed.gamepads[index]
		printButtons(state, *known)
		for axis := range input.GamepadAxis(len(known.axes)) {
			value := state.GamepadAxis(gamepad, axis)
			last := known.axes[axis]
			if value == last || value != 0 && max(value-last, last-value) < axisStep {
				continue
			}
			known.axes[axis] = value
			fmt.Printf("gamepad %d %s %.2f\n", known.number, axisNames[axis], value)
		}
	}
	return kernel.NoResult{}
}

// printButtons prints each button the gamepad pressed or released in the last
// run.
func printButtons(state *input.State, known printedGamepad) {
	for button := input.KeyGamepadSouth; button.IsGamepadButton(); button++ {
		if state.GamepadJustPressed(known.gamepad, button) {
			fmt.Printf("gamepad %d %v pressed\n", known.number, button)
		}
		if state.GamepadJustReleased(known.gamepad, button) {
			fmt.Printf("gamepad %d %v released\n", known.number, button)
		}
	}
}
