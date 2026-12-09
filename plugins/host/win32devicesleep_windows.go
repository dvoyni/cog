//go:build amd64 || arm64

package host

import (
	"slices"

	"github.com/dvoyni/cog/plugins/host/internal/win32"
)

// awakePlugins is every plugin that keeps the device awake, on the main
// thread, which requires the display while any does.
var awakePlugins []*Plugin

// win32DeviceSleep is the plugin's platform.DeviceSleepSocket on Windows:
// while any plugin keeps the device awake, the main thread requires the
// display, ES_DISPLAY_REQUIRED kept with ES_CONTINUOUS through
// SetThreadExecutionState, which keeps the display on and the screensaver
// off for the process, a window shown or not, as SDL does. The state is the
// main thread's, which every kernel's plugin shares, so it follows
// awakePlugins.
type win32DeviceSleep struct {
	plugin *Plugin
}

// SetDeviceSleepAllowed adds the plugin to awakePlugins, where allowed is
// false, or takes it out, and has the main thread require the display while
// awakePlugins holds any, unless the plugin's part is as asked already. It
// does nothing where the Win32 calls cannot be resolved, which the window
// opened then says.
func (d win32DeviceSleep) SetDeviceSleepAllowed(allowed bool) {
	if slices.Contains(awakePlugins, d.plugin) != allowed || win32.Load() != nil {
		return
	}
	if allowed {
		awakePlugins = slices.DeleteFunc(awakePlugins, func(awake *Plugin) bool { return awake == d.plugin })
	} else {
		awakePlugins = append(awakePlugins, d.plugin)
	}
	win32.SetDisplayRequired(len(awakePlugins) > 0)
}
