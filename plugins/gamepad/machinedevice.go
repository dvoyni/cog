package gamepad

import (
	"os"

	"github.com/dvoyni/cog/plugins/gamepad/internal/gamepad"
	"github.com/dvoyni/cog/plugins/gamepad/internal/gamepaddb"
	"github.com/dvoyni/cog/plugins/input"
)

// steamDeckVariable is the environment variable Steam sets to "1" for the games
// it runs on a Steam Deck.
const steamDeckVariable = "SteamDeck"

// buttonKeys is the key of each button of the standard layout.
var buttonKeys = [buttonCount]input.Key{
	gamepaddb.StandardButtonRightBottom:      input.KeyGamepadSouth,
	gamepaddb.StandardButtonRightRight:       input.KeyGamepadEast,
	gamepaddb.StandardButtonRightLeft:        input.KeyGamepadWest,
	gamepaddb.StandardButtonRightTop:         input.KeyGamepadNorth,
	gamepaddb.StandardButtonFrontTopLeft:     input.KeyGamepadLeftShoulder,
	gamepaddb.StandardButtonFrontTopRight:    input.KeyGamepadRightShoulder,
	gamepaddb.StandardButtonFrontBottomLeft:  input.KeyGamepadLeftTrigger,
	gamepaddb.StandardButtonFrontBottomRight: input.KeyGamepadRightTrigger,
	gamepaddb.StandardButtonCenterLeft:       input.KeyGamepadBack,
	gamepaddb.StandardButtonCenterRight:      input.KeyGamepadStart,
	gamepaddb.StandardButtonLeftStick:        input.KeyGamepadLeftStick,
	gamepaddb.StandardButtonRightStick:       input.KeyGamepadRightStick,
	gamepaddb.StandardButtonLeftTop:          input.KeyGamepadDpadUp,
	gamepaddb.StandardButtonLeftBottom:       input.KeyGamepadDpadDown,
	gamepaddb.StandardButtonLeftLeft:         input.KeyGamepadDpadLeft,
	gamepaddb.StandardButtonLeftRight:        input.KeyGamepadDpadRight,
	gamepaddb.StandardButtonCenterCenter:     input.KeyGamepadGuide,
}

// stickAxes is the axis of each axis of the standard layout, which are the
// sticks': its triggers are buttons with a value.
var stickAxes = [...]input.GamepadAxis{
	gamepaddb.StandardAxisLeftStickHorizontal:  input.GamepadAxisLeftX,
	gamepaddb.StandardAxisLeftStickVertical:    input.GamepadAxisLeftY,
	gamepaddb.StandardAxisRightStickHorizontal: input.GamepadAxisRightX,
	gamepaddb.StandardAxisRightStickVertical:   input.GamepadAxisRightY,
}

// machineDevice is one of the machine's devices of the standard layout. The
// device code makes a Gamepad for each one plugged in, so its address tells one
// device from another.
type machineDevice struct {
	*gamepad.Gamepad
}

func (d machineDevice) name() string { return d.Name() }

func (d machineDevice) gamepadType() input.GamepadType {
	return detectGamepadType(d.SDLID(), d.Name(), os.Getenv(steamDeckVariable) == "1")
}

func (d machineDevice) read() reading {
	var now reading
	for button, key := range buttonKeys {
		now.buttons[key-input.KeyGamepadSouth] = d.IsStandardButtonPressed(gamepaddb.StandardButton(button))
	}
	for standardAxis, axis := range stickAxes {
		now.axes[axis] = float32(d.StandardAxisValue(gamepaddb.StandardAxis(standardAxis)))
	}
	now.axes[input.GamepadAxisLeftTrigger] = float32(d.StandardButtonValue(gamepaddb.StandardButtonFrontBottomLeft))
	now.axes[input.GamepadAxisRightTrigger] = float32(d.StandardButtonValue(gamepaddb.StandardButtonFrontBottomRight))
	return now
}
