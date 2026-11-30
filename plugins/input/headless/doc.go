// Package headless holds an input.KeyboardMouseSocket without a device, for
// tests: NewKeyboardMouse answers a keyboard and mouse the test plays, moving
// the pointer, pressing keys, typing, scrolling and changing the focus, each
// call queued for the next ProcessInput run. It is an adapter, not a plugin:
// the test's own plugin makes it and binds it in its Init.
//
//	func (p *test) Init(c *kernel.Configurator, _ any) error {
//		p.keyboardMouse = headless.NewKeyboardMouse()
//		c.BindSocket[input.KeyboardMouseSocket](p.keyboardMouse)
//		return nil
//	}
//
// See ../docs/design.md.
package headless
