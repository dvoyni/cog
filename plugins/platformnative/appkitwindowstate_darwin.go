//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// appKitWindowState is what the plugin last reported of a window's state:
// its sizes and scale, whether it has the focus, and its monitor.
type appKitWindowState struct {
	// size is the window's size as last reported, 0x0 while it is
	// minimized, and scale its backing scale, its framebuffer's size being
	// the one times the other.
	size  platform.Size
	scale float32
	// minimized is set while the window was minimized as its sizes were
	// last reported.
	minimized bool
	// focused is set while the window is the key window, the one with the
	// keyboard's focus, as its delegate last told.
	focused bool
	// monitor is what the screen the window is on measures, read as it
	// opened and again at each notice of its screen or scale, and
	// monitorKnown is set where it is on a screen.
	monitor      platform.MonitorMetrics
	monitorKnown bool
}

// takeStateNotice takes a notice of kind of open's state, appending the
// changes it reports to changes, and answers changes: a change of scale sets
// the layer's to it, a change of scale or screen reads the monitor again,
// and they and a resize report the window's sizes.
func (open *appKitWindow) takeStateNotice(kind appkit.NoticeKind, changes []platform.WindowChange) []platform.WindowChange {
	switch kind {
	case appkit.NoticeRescaled:
		open.native.MatchLayerScale()
		fallthrough
	case appkit.NoticeScreenChanged:
		open.readMonitor()
		fallthrough
	case appkit.NoticeResized:
		return open.reportSizes(changes)
	}
	return changes
}

// reportSizes appends to changes open's resize, at the sizes and scale
// AppKit tells now, or at 0x0 while it is minimized, unless they are those
// last reported, and answers changes.
func (open *appKitWindow) reportSizes(changes []platform.WindowChange) []platform.WindowChange {
	reported := &open.reported
	scale := float32(open.native.BackingScaleFactor())
	var size platform.Size
	reported.minimized = open.native.Minimized()
	if !reported.minimized {
		size = contentSize(open.native)
	}
	if size == reported.size && scale == reported.scale {
		return changes
	}
	reported.size, reported.scale = size, scale
	return append(changes, platform.WindowChange{Kind: platform.WindowChangeResize, Window: open.window, Size: size, FramebufferSize: framebufferSize(size, scale), Scale: scale})
}

// followMinimizes appends to changes the resize of each window whose
// minimize AppKit tells otherwise than its sizes were last reported at, as
// reportSizes reports it, and answers changes: a window minimized or
// restored is reported at the pump that sees it, whether its delegate was
// told before AppKit set the state it reads, or not at all.
func (state *nativeState) followMinimizes(changes []platform.WindowChange) []platform.WindowChange {
	for index := range state.windows {
		open := &state.windows[index]
		if open.native.Minimized() != open.reported.minimized {
			changes = open.reportSizes(changes)
		}
	}
	return changes
}

// reportFocus appends to changes open's gain of the focus, or its loss when
// focused is false, unless it had or lacked it already, and answers changes.
// It reports each one told from the input source's next AppendChanges too,
// where AppendChanges has run once, in order with the keys, so a loss
// releases the keys that went down before it, even in a window whose gain
// went untold.
func (state *nativeState) reportFocus(open *appKitWindow, changes []platform.WindowChange, focused bool) []platform.WindowChange {
	if state.inputCollected {
		state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeFocus, Window: open.window, Focused: focused})
	}
	if open.reported.focused == focused {
		return changes
	}
	open.reported.focused = focused
	return append(changes, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: open.window, Focused: focused})
}

// readMonitor reads what the screen open is on measures.
func (open *appKitWindow) readMonitor() {
	width, height, scale, onScreen := open.native.Screen()
	open.reported.monitorKnown = onScreen
	open.reported.monitor = platform.MonitorMetrics{
		Size:  platform.Size{Width: int(width*scale + 0.5), Height: int(height*scale + 0.5)},
		Scale: float32(scale),
	}
}
