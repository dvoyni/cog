// Added for cog: this file is not the vendored code's.

package gamepad

import (
	"testing"
	"unsafe"

	"golang.org/x/sys/windows"
)

// PlayedGamepads are one gamepad of each API of Windows' but Sony's HID, which
// sonyhid's own test plays.
var PlayedGamepads = []PlayedGamepad{
	{Name: "XInput", Play: playXInput},
	{Name: "DirectInput", Play: playDirectInput},
}

func playXInput(t *testing.T) func(pressed bool) {
	takeHiddenWindowMessages(t)
	addressBefore := addressOfXInputGetState
	t.Cleanup(func() { addressOfXInputGetState = addressBefore })
	var buttons uint16
	addressOfXInputGetState = windows.NewCallback(func(index uintptr, state *_XINPUT_STATE) uintptr {
		state.Gamepad.wButtons = buttons
		return uintptr(windows.ERROR_SUCCESS)
	})
	connectAlone(t, &nativeGamepadsDesktop{}, "78696e70757401000000000000000000", &nativeGamepadDesktop{
		rumble: &xinputRumbler{},
	})
	return func(pressed bool) {
		buttons = 0
		if pressed {
			buttons = _XINPUT_GAMEPAD_A
		}
	}
}

func playDirectInput(t *testing.T) func(pressed bool) {
	takeHiddenWindowMessages(t)
	// The state is left as it is, since it is on a stack that moves when the Go
	// code called back here needs more of it. So no button of it is ever pressed.
	stateSize := unsafe.Sizeof(_DIJOYSTATE{})
	connectAlone(t, &nativeGamepadsDesktop{}, "030000004c050000e60c000000000000", &nativeGamepadDesktop{
		dinputDevice: &_IDirectInputDevice8W{vtbl: &_IDirectInputDevice8W_Vtbl{
			GetDeviceState: windows.NewCallback(func(device, size, state uintptr) uintptr {
				if size != stateSize {
					t.Errorf("the state asked for is of %d bytes, want %d", size, stateSize)
				}
				return _DI_OK
			}),
			Poll: windows.NewCallback(func(device uintptr) uintptr { return _DI_OK }),
		}},
		dinputObjects: []dinputObject{{objectType: dinputObjectTypeAxis}, {objectType: dinputObjectTypeButton}, {objectType: dinputObjectTypePOV}},
		dinputAxes:    make([]float64, 1),
		dinputButtons: make([]bool, 1),
		dinputHats:    make([]int, 1),
		rumble:        noRumbler{},
	})
	return nil
}
