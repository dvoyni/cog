// Package gamepad is the plugin that fills input.GamepadSocket with the
// machine's gamepads. A game lists it beside input, with no Config, and reads
// gamepads through input alone.
//
// It reads the devices once in each input.Tasks.ProcessInput run, on the main
// thread, and reports those with the standard layout, each with its type. A
// gamepad that fails is reported disconnected, and the rest go on. When the
// device code fails as a whole, the plugin logs ErrDevicesFailed, reports every
// gamepad disconnected and reads none again.
//
// The device code under internal/ is vendored, pure Go and cgo-free: XInput,
// DirectInput and Sony HID on Windows, evdev on Linux, GameController and IOKit
// on macOS, and the Gamepad API in the browser. On Android it builds and finds no
// gamepads. It keeps one state for the whole process, so one kernel of a process
// lists the plugin at a time, and one after another may. On Windows it hears
// devices being plugged in through a hidden window of its own, so it needs none
// of the game's.
//
// See docs/design.md.
package gamepad
