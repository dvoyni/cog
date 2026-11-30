package gamepad

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
)

func TestGamepadTypeIsTheVendorsAndThenTheNames(t *testing.T) {
	for _, test := range []struct {
		what, sdlID, name string
		want              input.GamepadType
	}{
		{"XInput", "78696e70757401000000000000000000", "Xbox Controller", input.GamepadTypeXbox},
		{"Sony by vendor", "030000004c050000e60c000000000000", "Wireless Controller", input.GamepadTypePlayStation},
		{"Nintendo by vendor", "030000007e0500000920000000000000", "Pro Controller", input.GamepadTypeSwitch},
		{"Microsoft by vendor", "030000005e040000130b000000000000", "Controller", input.GamepadTypeXbox},
		{"Steam Deck by product", "03000000de2800000512000000000000", "Controller", input.GamepadTypeSteamDeck},
		{"Valve's other by name", "03000000de280000ff11000000000000", "Steam Virtual Gamepad", input.GamepadTypeUnknown},
		{"another vendor's by name", "030000000d0f0000ee00000000000000", "Horipad 4 PS4", input.GamepadTypePlayStation},
		{"an ID made from the name", "050000004e696e74656e646f20537700", "Nintendo Switch Pro Controller", input.GamepadTypeSwitch},
		{"Chrome's name", "", "Wireless Controller (STANDARD GAMEPAD Vendor: 054c Product: 05c4)", input.GamepadTypePlayStation},
		{"Chrome's name with no product", "", "Controller (Vendor: 054c", input.GamepadTypePlayStation},
		{"Firefox's name", "", "057e-2009-Pro Controller", input.GamepadTypeSwitch},
		{"unknown", "03000000790000000600000000000000", "Generic USB Joystick", input.GamepadTypeUnknown},
		{"nothing to tell it", "", "", input.GamepadTypeUnknown},
	} {
		if got := detectGamepadType(test.sdlID, test.name, false); got != test.want {
			t.Errorf("%s: the type of %q, %q is %v, want %v", test.what, test.sdlID, test.name, got, test.want)
		}
	}
}

func TestOnASteamDeckAnXboxOrUnknownGamepadIsTheDecks(t *testing.T) {
	for name, want := range map[string]input.GamepadType{
		"Xbox Controller":      input.GamepadTypeSteamDeck,
		"Generic USB Joystick": input.GamepadTypeSteamDeck,
		"DualSense":            input.GamepadTypePlayStation,
		"Nintendo Switch":      input.GamepadTypeSwitch,
	} {
		if got := detectGamepadType("", name, true); got != want {
			t.Errorf("the type of %q is %v, want %v", name, got, want)
		}
	}
}
