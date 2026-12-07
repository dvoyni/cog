// Package headless holds a platform.WindowsSocket and a
// platform.OnScreenKeyboardSocket without an operating system, for tests.
// NewWindows answers windows that open and close as
// platform asks, with zero native handles, so platform publishes
// WindowOpenedEvent and WindowClosedEvent and a backend that sees a zero
// handle draws without a window. A window has the focus from its opening until
// another opens or a test moves it with SetFocused, which platform publishes as
// FocusEvent. A test resizes a window with Resize, which platform publishes as
// ResizeEvent, sets its safe area with SetSafeArea, which platform publishes
// as SafeAreaEvent, moves it to another monitor with SetMonitorMetrics, which
// platform publishes as MonitorMetricsEvent, and reads whether the request
// hid it with IsHidden. Every window opens on the monitor WindowsOptions
// names, a Full HD one at scale 1 unless it names one.
//
// NewOnScreenKeyboard answers a platform.OnScreenKeyboardSocket that opens in
// any window it is shown in: a test reads the field it was last shown beside
// with ShownField, and sets the area it covers while shown with
// SetCoveredArea.
//
// Each is an adapter, not a plugin: the test's own plugin makes it and binds
// it in its Init.
//
//	func (p *test) Init(c *kernel.Configurator, _ any) error {
//		c.BindSocket(kernel.Fill[platform.WindowsSocket](headless.NewWindows(headless.WindowsOptions{})))
//		c.BindSocket(kernel.Fill[platform.OnScreenKeyboardSocket](headless.NewOnScreenKeyboard()))
//		return nil
//	}
//
// See ../docs/design.md.
package headless
