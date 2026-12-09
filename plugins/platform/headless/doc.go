// Package headless is the plugin platform/headless, which fills
// platform.WindowsSocket, platform.OnScreenKeyboardSocket and
// platform.OperatingSystemSocket without an operating system, for tests and
// a game with no window.
//
// Its Windows open and close as platform asks, with zero native handles, so
// platform publishes WindowOpenedEvent and WindowClosedEvent and a backend
// that sees a zero handle draws without a window. A window has the focus from
// its opening until another opens or a test moves it with SetFocused, which
// platform publishes as FocusEvent. A test resizes a window with Resize, which
// platform publishes as ResizeEvent, sets its safe area with SetSafeArea,
// which platform publishes as SafeAreaEvent, moves it to another monitor with
// SetMonitorMetrics, which platform publishes as MonitorMetricsEvent, and
// reads whether the request hid it with IsHidden. Every window opens on the
// monitor Config.Windows names, a Full HD one at scale 1 unless it names one.
//
// Its OnScreenKeyboard opens in any window it is shown in: a test reads the
// field it was last shown beside with ShownField, and sets the area it covers
// while shown with SetCoveredArea.
//
// The operating system it tells is the one Config.OperatingSystem names, with
// Config.OperatingSystemVersion, Config.DeviceModel and
// Config.DeviceManufacturer, so a test pretends to be Android or iOS on the
// desktop; left empty, platform's OperatingSystem answers
// platform.OperatingSystemUnknown.
//
// A test lists the plugin, which binds itself, and takes the windows and the
// keyboard through its Config:
//
//	var windows *headless.Windows
//	configs := map[kernel.PluginName]any{
//		headless.PluginName: &headless.Config{TakeWindows: func(taken *headless.Windows) { windows = taken }},
//	}
//	supervisor.Spawn(configs, 2, platform.NewPlugin(), headless.NewPlugin(), test)
//
// It fills each socket with kernel.Fill, so listed beside another window
// system, such as host, the spawn fails, naming both.
//
// See ../docs/design.md.
package headless
