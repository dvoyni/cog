package gogpu

import (
	"fmt"
	"testing"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
	host "github.com/dvoyni/gogpu"
	"github.com/dvoyni/wgpu"
	"github.com/gogpu/gpucontext"
)

// HideHardwareAdapters has every start of the HostLoop that does not force
// the fallback adapter fail as gogpu's does on a machine with no GPU, with
// wgpu's ErrNoHardwareAdapter, until t ends.
func HideHardwareAdapters(t testing.TB) {
	start := startHostLoop
	startHostLoop = func(app *host.App) (*host.HostLoop, error) {
		if !app.Config().ForceFallbackAdapter {
			return nil, fmt.Errorf("%w: request adapter: %w", host.ErrNoGPU, wgpu.ErrNoHardwareAdapter)
		}
		return start(app)
	}
	t.Cleanup(func() { startHostLoop = start })
}

// RequestClose runs the close callback of window's gogpu window, as the
// operating system does at the user's close, and answers what it answers:
// true closes the window.
func RequestClose(p *Plugin, window platform.Window) bool {
	return windowSystem{plugin: p}.requestClose(window)
}

// ReportPointer reports event in window, as the plugin's pointer callback on
// window's gogpu window does when the operating system calls it.
func ReportPointer(p *Plugin, window platform.Window, event gpucontext.PointerEvent) {
	inputSource{plugin: p}.reportPointer(window, event)
}

// ReportKey reports key pressed in window, or released when pressed is false,
// with modifiers, as the plugin's key callbacks on window's gogpu window do
// when the operating system calls them.
func ReportKey(p *Plugin, window platform.Window, key gpucontext.Key, modifiers gpucontext.Modifiers, pressed bool) {
	inputSource{plugin: p}.reportKey(window, key, modifiers, pressed)
}

// ReportLayoutChanged reports a change of the keyboard layout, as the
// plugin's layout callback on gogpu's App does when the operating system
// calls it.
func ReportLayoutChanged(p *Plugin) {
	inputSource{plugin: p}.reportLayoutChanged()
}

// ReportText reports text typed in window, as the plugin's text callback on
// window's gogpu window does when the operating system calls it.
func ReportText(p *Plugin, window platform.Window, text string) {
	inputSource{plugin: p}.reportText(window, text)
}

// ReportScroll reports event's scroll over window, as the plugin's scroll
// callback on window's gogpu window does when the operating system calls it.
func ReportScroll(p *Plugin, window platform.Window, event gpucontext.ScrollEvent) {
	inputSource{plugin: p}.reportScroll(window, event)
}

// ReportClosed reports window's gogpu window closed by itself, as the plugin's
// callback on gogpu's App does when gogpu closes it, leaving it to the test
// to destroy.
func ReportClosed(p *Plugin, window platform.Window) {
	windowSystem{plugin: p}.reportClosed(p.windows[window].ID())
}

// ReportFocus reports window's gain of the focus, or its loss when focused is
// false, as the plugin's focus callback on window's gogpu window does when
// the operating system calls it.
func ReportFocus(p *Plugin, window platform.Window, focused bool) {
	inputSource{plugin: p}.reportFocus(window, focused)
}

// MarkDeviceLoss answers err as the device's acquire, present and submit
// answer it.
func MarkDeviceLoss(err error) error { return markDeviceLoss(err) }

// MapAcquireError answers err as the device's acquire maps the HostLoop's
// BeginFrame's.
func MapAcquireError(err error) (gfx.AcquireStatus, error) { return mapAcquireError(err) }

// MapPresentError answers err as the device's present maps the HostLoop's
// EndFrame's.
func MapPresentError(err error) (gfx.PresentStatus, error) { return mapPresentError(err) }
