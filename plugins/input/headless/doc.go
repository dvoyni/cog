// Package headless holds an input.KeyboardMouseSocket and an
// input.GamepadSocket without a device, for tests: NewKeyboardMouse answers a
// keyboard and mouse the test plays, moving the pointer, pressing keys, setting
// modifiers, typing, scrolling and changing the focus, and NewGamepads gamepads it
// connects, presses the buttons of and moves the axes of, each call queued for the next
// ProcessInput run. The keyboard and mouse keeps what input tells it of the text
// fields edited, which IsEdited and EditedArea answer. They are adapters, not plugins: the test's own plugin makes
// them and binds them in its Init.
//
//	func (p *test) Init(c *kernel.Configurator, _ any) error {
//		p.keyboardMouse = headless.NewKeyboardMouse()
//		p.gamepads = headless.NewGamepads()
//		c.BindSocket(kernel.Fill[input.KeyboardMouseSocket](p.keyboardMouse))
//		c.BindSocket(kernel.Fill[input.GamepadSocket](p.gamepads))
//		return nil
//	}
//
// See ../docs/design.md.
package headless
