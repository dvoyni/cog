// Added for cog: this file is not the vendored code's.

package gamepad

import (
	"testing"
	"unsafe"

	"golang.org/x/sys/windows"
)

// One device DirectInput fails to open keeps no other out: the enumeration goes
// on.
func TestDeviceFailingToOpenIsSkipped(t *testing.T) {
	const deviceNotRegistered = 0x80040154
	created := 0
	native := &nativeGamepadsDesktop{
		dinput8API: &_IDirectInput8W{vtbl: &_IDirectInput8W_Vtbl{
			CreateDevice: windows.NewCallback(func(api, guid, device, outer uintptr) uintptr {
				created++
				return deviceNotRegistered
			}),
		}},
	}
	var list gamepads
	if got := native.dinput8EnumDevicesCallback(&_DIDEVICEINSTANCEW{}, unsafe.Pointer(&list)); got != _DIENUM_CONTINUE {
		t.Errorf("the enumeration was answered %d, want it to go on", got)
	}
	if created != 1 {
		t.Errorf("the device was opened %d times, want once", created)
	}
	if got := list.appendGamepadIDs(nil); len(got) != 0 {
		t.Errorf("the gamepads are %v, want none", got)
	}
}
