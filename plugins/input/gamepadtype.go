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
	// GamepadTypeKeyboard is the keyboard gamepad alone, which input presents
	// from the KeyboardGamepad: its hints are the keys the game mapped. No
	// GamepadSocket reports it.
	GamepadTypeKeyboard

	// gamepadTypeCount is how many GamepadType values there are: one past the
	// last.
	gamepadTypeCount
)

// keyMeantBy answers the key that is held along with button on a gamepad of the
// type, KeyGamepadOK or KeyGamepadCancel, and KeyUnknown for a button that means
// neither.
func (t GamepadType) keyMeantBy(button Key) Key {
	ok, cancel := KeyGamepadSouth, KeyGamepadEast
	if t == GamepadTypeSwitch {
		ok, cancel = cancel, ok
	}
	switch button {
	case ok:
		return KeyGamepadOK
	case cancel:
		return KeyGamepadCancel
	}
	return KeyUnknown
}
