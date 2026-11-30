package input

// GamepadType says what is printed on a gamepad's buttons, so a game draws the
// hints its player sees there. The zero GamepadType is GamepadTypeUnknown.
type GamepadType uint8

const (
	// GamepadTypeUnknown is a gamepad its source could not place.
	GamepadTypeUnknown GamepadType = iota
	// GamepadTypeXbox is an Xbox gamepad: A is KeyGamepadSouth.
	GamepadTypeXbox
	// GamepadTypePlayStation is a PlayStation gamepad: Cross is
	// KeyGamepadSouth.
	GamepadTypePlayStation
	// GamepadTypeSwitch is a Nintendo Switch gamepad: B is KeyGamepadSouth.
	GamepadTypeSwitch
	// GamepadTypeSteamDeck is a Steam Deck's own: A is KeyGamepadSouth.
	GamepadTypeSteamDeck

	// gamepadTypeCount is how many GamepadType values there are: one past the
	// last.
	gamepadTypeCount
)
