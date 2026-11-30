package gamepad

import (
	"encoding/hex"
	"strconv"
	"strings"

	"github.com/dvoyni/cog/plugins/input"
)

// The USB vendors and the product that tell a gamepad's type.
const (
	vendorMicrosoft  = 0x045e
	vendorSony       = 0x054c
	vendorNintendo   = 0x057e
	vendorValve      = 0x28de
	productSteamDeck = 0x1205
)

// xinputIDPrefix is what the SDL ID of an XInput device starts with, "xinput"
// in hexadecimal. Such an ID carries no vendor.
const xinputIDPrefix = "78696e707574"

// typesByNamePart are the parts of a gamepad's name that tell its type, in lower
// case, in the order they are tried. They tell the type of a gamepad its vendor
// does not, and of one whose ID carries no vendor.
var typesByNamePart = []struct {
	part        string
	gamepadType input.GamepadType
}{
	{"steam deck", input.GamepadTypeSteamDeck},
	{"playstation", input.GamepadTypePlayStation},
	{"dualshock", input.GamepadTypePlayStation},
	{"dualsense", input.GamepadTypePlayStation},
	{"sony", input.GamepadTypePlayStation},
	{"ps3", input.GamepadTypePlayStation},
	{"ps4", input.GamepadTypePlayStation},
	{"ps5", input.GamepadTypePlayStation},
	{"nintendo", input.GamepadTypeSwitch},
	{"switch", input.GamepadTypeSwitch},
	{"joy-con", input.GamepadTypeSwitch},
	{"xbox", input.GamepadTypeXbox},
	{"x-box", input.GamepadTypeXbox},
	{"xinput", input.GamepadTypeXbox},
}

// detectGamepadType answers the type of the gamepad with sdlID that calls itself
// name: by the USB vendor in the ID, or in the name for a browser's gamepad, and
// then by the name. On a Steam Deck, one of type Xbox or unknown is taken for
// the Deck's own, which Steam hands to games as an Xbox gamepad.
func detectGamepadType(sdlID, name string, onSteamDeck bool) input.GamepadType {
	gamepadType := detectTypeOfDevice(sdlID, strings.ToLower(name))
	if onSteamDeck && (gamepadType == input.GamepadTypeUnknown || gamepadType == input.GamepadTypeXbox) {
		return input.GamepadTypeSteamDeck
	}
	return gamepadType
}

// detectTypeOfDevice is detectGamepadType of a machine that is no Steam Deck,
// name in lower case.
func detectTypeOfDevice(sdlID, name string) input.GamepadType {
	if strings.HasPrefix(sdlID, xinputIDPrefix) {
		return input.GamepadTypeXbox
	}
	vendor, product := parseSDLID(sdlID)
	if vendor == 0 {
		vendor, product = parseBrowserName(name)
	}
	switch {
	case vendor == vendorMicrosoft:
		return input.GamepadTypeXbox
	case vendor == vendorSony:
		return input.GamepadTypePlayStation
	case vendor == vendorNintendo:
		return input.GamepadTypeSwitch
	case vendor == vendorValve && product == productSteamDeck:
		return input.GamepadTypeSteamDeck
	}
	for _, known := range typesByNamePart {
		if strings.Contains(name, known.part) {
			return known.gamepadType
		}
	}
	return input.GamepadTypeUnknown
}

// parseSDLID answers the vendor and product in an SDL ID, 0 for both when it does
// not carry them: 16 bytes in hexadecimal, the vendor at bytes 4 and 5 and the
// product at 8 and 9, the low byte first, with two zero bytes after each. An ID
// made from the device's name has no zeros there.
func parseSDLID(sdlID string) (vendor, product uint16) {
	id, err := hex.DecodeString(sdlID)
	if err != nil || len(id) != 16 || id[6] != 0 || id[7] != 0 || id[10] != 0 || id[11] != 0 {
		return 0, 0
	}
	vendor = uint16(id[4]) | uint16(id[5])<<8
	product = uint16(id[8]) | uint16(id[9])<<8
	return vendor, product
}

// parseBrowserName answers the vendor and product in the name a browser gives a
// gamepad, in lower case, 0 for one it does not carry: Chrome ends the name with
// "(... vendor: 054c product: 09cc)", and Firefox starts it with "054c-09cc-".
func parseBrowserName(name string) (vendor, product uint16) {
	if _, afterVendor, found := strings.Cut(name, "vendor: "); found {
		_, afterProduct, _ := strings.Cut(afterVendor, "product: ")
		return parseHexadecimal(afterVendor), parseHexadecimal(afterProduct)
	}
	if len(name) >= 10 && name[4] == '-' && name[9] == '-' {
		return parseHexadecimal(name), parseHexadecimal(name[5:])
	}
	return 0, 0
}

// parseHexadecimal answers the four hexadecimal digits text starts with, or 0.
func parseHexadecimal(text string) uint16 {
	if len(text) < 4 {
		return 0
	}
	value, err := strconv.ParseUint(text[:4], 16, 16)
	if err != nil {
		return 0
	}
	return uint16(value)
}
