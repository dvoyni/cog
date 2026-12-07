// Package headless is the plugin that binds input.KeyboardMouseSocket and
// input.GamepadSocket without a device, for tests: a KeyboardMouse the test
// plays, moving the pointer, pressing keys, setting modifiers, typing,
// scrolling and changing the focus, and Gamepads it connects, presses the
// buttons of and moves the axes of, each call queued for the next
// ProcessInput run. The keyboard and mouse keeps what input tells it of the
// text fields edited, which IsEdited and EditedArea answer. A test lists the
// plugin and takes both through its Config, which hands them over from Init:
//
//	config := map[kernel.PluginName]any{
//		headless.PluginName: &headless.Config{
//			TakeKeyboardMouse: func(taken *headless.KeyboardMouse) { keyboardMouse = taken },
//			TakeGamepads:      func(taken *headless.Gamepads) { gamepads = taken },
//		},
//	}
//	supervisor.Spawn(config, workerCount, platform.NewPlugin(), input.NewPlugin(), headless.NewPlugin(), test)
//
// Listed with another plugin binding either socket, such as host or gamepad,
// it fails the spawn naming both. See README.md and ../docs/design.md.
package headless
