//go:build amd64 || arm64

package platformnative

import (
	"math"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// windowSizes is a window's size in window space, its framebuffer's in
// pixels, and its scale.
type windowSizes struct {
	size, framebuffer platform.Size
	scale             float32
}

// reportedState is what the plugin last reported of a window open, its sizes
// and whether it has the keyboard's focus, and what MonitorMetrics answers
// of it: the monitor it is on, its handle and its metrics, if Windows told
// them.
type reportedState struct {
	sizes        windowSizes
	focused      bool
	monitor      win32.Monitor
	metrics      platform.MonitorMetrics
	metricsKnown bool
}

// readSizes answers handle's sizes now: its client area in pixels as its
// framebuffer, and divided by its scale, its DPI's, in window space.
func readSizes(handle win32.Window) windowSizes {
	perPixel := float64(win32.DPI(handle)) / win32.DefaultDPI
	width, height := win32.ClientSize(handle)
	return windowSizes{
		size:        platform.Size{Width: int(math.Round(float64(width) / perPixel)), Height: int(math.Round(float64(height) / perPixel))},
		framebuffer: platform.Size{Width: int(width), Height: int(height)},
		scale:       float32(perPixel),
	}
}

// readMonitor reads the monitor holding the centre of opened's window, and
// its metrics unless it is the one last read and again is false: its size in
// pixels and its scale, its effective DPI's.
func (opened *win32Window) readMonitor(again bool) {
	reported := &opened.reported
	monitor := win32.MonitorOf(opened.handle)
	if monitor == reported.monitor && !again {
		return
	}
	reported.monitor = monitor
	width, height, dpi, known := win32.ReadMonitor(monitor)
	reported.metrics = platform.MonitorMetrics{Size: platform.Size{Width: int(width), Height: int(height)}, Scale: float32(float64(dpi) / win32.DefaultDPI)}
	reported.metricsKnown = known
}

// reportWindowState appends to changes what message, received for opened's
// window, changed of what was last reported of it, and answers it: a gain or
// a loss of the keyboard's focus, and its sizes, read anew as it is moved,
// resized, minimized, restored, shown or hidden, as its DPI changes and as a
// display's resolution does, which have its monitor read again too. A
// minimized window is 0x0 at the scale last reported, so that nothing is
// drawn into it, until it is restored. A move has the monitor's metrics read
// only when it lands on another monitor, and a minimize neither, since the
// window is off every monitor then.
func (opened *win32Window) reportWindowState(changes []platform.WindowChange, message uint32) []platform.WindowChange {
	reported := &opened.reported
	switch message {
	case win32.MessageSetFocus, win32.MessageKillFocus:
		focused := message == win32.MessageSetFocus
		if focused == reported.focused {
			return changes
		}
		reported.focused = focused
		return append(changes, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: opened.window, Focused: focused})
	case win32.MessageWindowPositionChanged, win32.MessageDPIChanged, win32.MessageDisplayChange:
		sizes := windowSizes{scale: reported.sizes.scale}
		if !win32.IsMinimized(opened.handle) {
			opened.readMonitor(message != win32.MessageWindowPositionChanged)
			sizes = readSizes(opened.handle)
		}
		if sizes == reported.sizes {
			return changes
		}
		reported.sizes = sizes
		return append(changes, platform.WindowChange{Kind: platform.WindowChangeResize, Window: opened.window, Size: sizes.size, FramebufferSize: sizes.framebuffer, Scale: sizes.scale})
	}
	return changes
}

// MonitorMetrics answers what the monitor window is on measures, as last
// read: as the window opened, as it moved onto another monitor, and as its
// DPI or a display's resolution changed, not at each call. The monitor is
// the one holding the window's centre, its size its rect's in pixels and its
// scale its effective DPI's. It answers false where Windows could not tell,
// and for a window not open.
func (w win32Windows) MonitorMetrics(window platform.Window) (platform.MonitorMetrics, bool) {
	index := w.plugin.native.find(window)
	if index < 0 {
		return platform.MonitorMetrics{}, false
	}
	reported := &w.plugin.native.windows[index].reported
	return reported.metrics, reported.metricsKnown
}
