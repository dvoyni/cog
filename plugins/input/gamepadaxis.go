package input

import (
	"fmt"
	"slices"
	"strconv"
)

// GamepadAxis is one analog input of a gamepad: where a stick is along one
// direction, from -1 to 1, left and up negative, or how far a trigger is
// pulled, from 0 to 1. A trigger is also a Key, KeyGamepadLeftTrigger or
// KeyGamepadRightTrigger.
//
// A GamepadAxis prints as its constant's name and parses back, also as JSON or
// any text, as a Key does, and crosses to an agent as one of those names, as a
// capability.TextValued.
type GamepadAxis uint8

const (
	// GamepadAxisLeftX is the left stick's, left negative.
	GamepadAxisLeftX GamepadAxis = iota
	// GamepadAxisLeftY is the left stick's, up negative.
	GamepadAxisLeftY
	// GamepadAxisRightX is the right stick's, left negative.
	GamepadAxisRightX
	// GamepadAxisRightY is the right stick's, up negative.
	GamepadAxisRightY
	// GamepadAxisLeftTrigger is the left trigger's, 0 released.
	GamepadAxisLeftTrigger
	// GamepadAxisRightTrigger is the right trigger's, 0 released.
	GamepadAxisRightTrigger

	// gamepadAxisCount is how many GamepadAxis values there are: one past the
	// last.
	gamepadAxisCount
)

// gamepadAxisNames is each GamepadAxis's name, by its value.
var gamepadAxisNames = [gamepadAxisCount]string{
	GamepadAxisLeftX:        "GamepadAxisLeftX",
	GamepadAxisLeftY:        "GamepadAxisLeftY",
	GamepadAxisRightX:       "GamepadAxisRightX",
	GamepadAxisRightY:       "GamepadAxisRightY",
	GamepadAxisLeftTrigger:  "GamepadAxisLeftTrigger",
	GamepadAxisRightTrigger: "GamepadAxisRightTrigger",
}

// String answers a's name, its constant's: "GamepadAxisLeftX". A value past the
// last GamepadAxis prints as "GamepadAxis(n)", which parses as nothing.
func (a GamepadAxis) String() string {
	if !a.isValid() {
		return "GamepadAxis(" + strconv.Itoa(int(a)) + ")"
	}
	return gamepadAxisNames[a]
}

// MarshalText answers a's name, so a GamepadAxis is its name in JSON and any
// text.
func (a GamepadAxis) MarshalText() ([]byte, error) {
	if !a.isValid() {
		return nil, fmt.Errorf("input: %v is no gamepad axis", a)
	}
	return []byte(gamepadAxisNames[a]), nil
}

// UnmarshalText reads a GamepadAxis from its name, failing on a name no
// GamepadAxis has.
func (a *GamepadAxis) UnmarshalText(text []byte) error {
	index := slices.Index(gamepadAxisNames[:], string(text))
	if index < 0 {
		return fmt.Errorf("input: no gamepad axis is named %q", text)
	}
	*a = GamepadAxis(index)
	return nil
}

// TextValues answers every GamepadAxis's name, in GamepadAxis order, and no
// other pattern: the names an agent's tools accept and answer for a
// GamepadAxis, so mcp's broker refuses a name no GamepadAxis has before input
// is called.
func (GamepadAxis) TextValues() (values []string, otherPattern string) {
	return slices.Clone(gamepadAxisNames[:]), ""
}

// isValid answers whether a is one of the GamepadAxis values.
func (a GamepadAxis) isValid() bool { return a < gamepadAxisCount }
