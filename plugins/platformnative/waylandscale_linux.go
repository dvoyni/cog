//go:build amd64 || arm64

package platformnative

import (
	"encoding/binary"
	"math"
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// The highest version of each global of the outputs and the scale the plugin
// binds, at the lower of it and the compositor's, as the others are.
const (
	// waylandOutputVersion is wl_output's 3, which has release.
	waylandOutputVersion           = 3
	waylandXDGOutputManagerVersion = 3
	waylandViewporterVersion       = 1
	waylandFractionalScaleVersion  = 1
)

// The xdg_toplevel states a configure's size is the compositor's demand
// with, not a hint: maximized, fullscreen, and from xdg_wm_base's version 2
// the four tiled edges.
const (
	waylandStateMaximized  = 1
	waylandStateFullscreen = 2
	waylandStateTiledLeft  = 5
	waylandStateTiledBelow = 8
)

// waylandOutput is one wl_output the compositor announced, a monitor, and
// what it told of itself.
type waylandOutput struct {
	// name is its global's, which tags its objects.
	name      uint32
	proxy     wayland.Proxy
	xdgOutput wayland.Proxy
	// mode is its current mode's size in pixels, and turned whether its
	// transform turns it a quarter, so that the monitor is mode's height
	// wide.
	mode   platform.Size
	turned bool
	// scale is its integer scale, 1 until it tells one; logical is its size
	// in the compositor's logical space, as xdg-output tells it, zero until
	// then.
	scale   int32
	logical platform.Size
}

// size answers the output's size in pixels as it is shown, turned as its
// transform turns it.
func (o *waylandOutput) size() platform.Size {
	if o.turned {
		return platform.Size{Width: o.mode.Height, Height: o.mode.Width}
	}
	return o.mode
}

// waylandSizes are a window's size in window space, its framebuffer's in
// pixels, and its scale, as reported.
type waylandSizes struct {
	size, framebuffer platform.Size
	scale             float32
}

// waylandConfigure is what an xdg_toplevel.configure asks of its window,
// kept until its xdg_surface's configure applies it: the size, either
// dimension 0 where the client chooses it, and whether the window is
// fullscreen, and whether the size is a demand, as maximized, fullscreen
// and tiled windows have; and the decoration mode its decoration's
// configure gave last, 0 where it has none.
type waylandConfigure struct {
	size                  platform.Size
	fullscreen, demanding bool
	decoration            uint32
}

// keepConfigure keeps the window's toplevel configure of width by height in
// states, an array of xdg_toplevel.state, with the decoration mode
// configured last, until its xdg_surface's configure applies it.
func (w *waylandWindow) keepConfigure(width, height int32, states []byte) {
	configure := waylandConfigure{size: platform.Size{Width: int(width), Height: int(height)}, decoration: w.configuring.decoration}
	for ; len(states) >= 4; states = states[4:] {
		switch state := binary.NativeEndian.Uint32(states); {
		case state == waylandStateFullscreen:
			configure.fullscreen, configure.demanding = true, true
		case state == waylandStateMaximized || state >= waylandStateTiledLeft && state <= waylandStateTiledBelow:
			configure.demanding = true
		}
	}
	w.configuring = configure
}

// keepLibdecorConfigure keeps the window's libdecor frame's configure, of a
// content size of width by height in state, a libdecor_window_state, until
// it is applied, as keepConfigure keeps a toplevel's.
func (w *waylandWindow) keepLibdecorConfigure(width, height int32, state uint32) {
	const demandingStates = wayland.LibdecorWindowStateMaximized | wayland.LibdecorWindowStateFullscreen |
		wayland.LibdecorWindowStateTiledLeft | wayland.LibdecorWindowStateTiledRight | wayland.LibdecorWindowStateTiledTop | wayland.LibdecorWindowStateTiledBottom
	w.configuring = waylandConfigure{
		size:       platform.Size{Width: int(width), Height: int(height)},
		fullscreen: state&wayland.LibdecorWindowStateFullscreen != 0,
		demanding:  state&demandingStates != 0,
	}
}

// applyConfigure applies the toplevel configure the window at index was
// given last, once its xdg_surface's configure was acknowledged: the
// window takes the size it asks, each dimension it leaves 0 at the
// window's floating size, the size asked of it last or the user's last
// resize of it. A configure taking the window out of fullscreen into no
// demanding state restores the floating size whatever size it suggests,
// since a size asked while the window was fullscreen is one the compositor
// never learned.
func (c *waylandConnection) applyConfigure(index int) {
	w := &c.windows[index]
	configure := w.configuring
	leaving := w.applied.fullscreen && !configure.fullscreen
	w.applied = configure
	size := w.floating
	if !leaving || configure.demanding {
		if configure.size.Width > 0 {
			size.Width = configure.size.Width
		}
		if configure.size.Height > 0 {
			size.Height = configure.size.Height
		}
	}
	if !configure.demanding {
		w.floating = size
	}
	c.resizeTo(index, size)
}

// resizeTo makes size the size of the window at index, reported as resize
// reports it, and its window geometry from its next commit, where it has
// its role: through its libdecor frame, which commits its content size
// and its decorations', where it has one.
func (c *waylandConnection) resizeTo(index int, size platform.Size) {
	w := &c.windows[index]
	w.size = size
	c.resize(index)
	switch {
	case w.libdecorFrame != 0:
		w.libdecorFrame.Commit(int32(size.Width), int32(size.Height))
	case w.xdgSurface != 0:
		wayland.SetWindowGeometry(w.xdgSurface, int32(size.Width), int32(size.Height))
	}
}

// resize reports the window at index resized, where its size, its
// framebuffer's or its scale differs from what it reported last, and
// scales its surface to match from its next commit, which gfx's next
// present makes with a framebuffer of the size reported. A window whose
// open is yet to be reported reports its sizes with its open.
func (c *waylandConnection) resize(index int) {
	w := &c.windows[index]
	if w.reported.scale == 0 {
		return
	}
	sizes := c.measure(w)
	if sizes == w.reported {
		return
	}
	w.reported = sizes
	c.scaleSurface(w)
	c.changes = append(c.changes, platform.WindowChange{Kind: platform.WindowChangeResize, Window: w.window, Size: sizes.size, FramebufferSize: sizes.framebuffer, Scale: sizes.scale})
}

// resizeAll reports each window resized whose sizes changed, as an output's
// scale or its leaving changes theirs.
func (c *waylandConnection) resizeAll() {
	for index := range c.windows {
		c.resize(index)
	}
}

// measure answers the window's sizes: its size, its scale, and its
// framebuffer, its size times its scale, rounded as SDL rounds a point to
// pixels.
func (c *waylandConnection) measure(w *waylandWindow) waylandSizes {
	scale := c.scaleOf(w)
	framebuffer := platform.Size{
		Width:  int(float32(w.size.Width)*scale + 0.5),
		Height: int(float32(w.size.Height)*scale + 0.5),
	}
	return waylandSizes{size: w.size, framebuffer: framebuffer, scale: scale}
}

// scaleSurface scales the window's surface to its size as reported, from
// its next commit: through its viewport, where the compositor offers
// wp_viewporter, the framebuffer shown at the window's size whatever the
// scale, and otherwise through the buffer scale, which is whole there.
func (c *waylandConnection) scaleSurface(w *waylandWindow) {
	if w.viewport != 0 {
		wayland.SetViewportDestination(w.viewport, int32(w.reported.size.Width), int32(w.reported.size.Height))
		return
	}
	wayland.SetBufferScale(w.surface, int32(w.reported.scale))
}

// scaleOf answers the window's scale: the fractional scale the compositor
// prefers for it, or the buffer scale it prefers, or the largest of the
// scales of the outputs it entered, or before it entered any, the largest
// of every output's, or 1 where the compositor tells none.
func (c *waylandConnection) scaleOf(w *waylandWindow) float32 {
	switch {
	case w.fractionalScale != 0:
		return float32(w.fractionalScale) / 120
	case w.bufferScale > 0:
		return float32(w.bufferScale)
	}
	scale := float32(0)
	for _, name := range w.outputs {
		if index := c.findOutput(name); index >= 0 {
			scale = max(scale, c.outputScale(&c.outputs[index]))
		}
	}
	if scale == 0 {
		for index := range c.outputs {
			scale = max(scale, c.outputScale(&c.outputs[index]))
		}
	}
	return max(scale, 1)
}

// outputScale answers the scale a window takes on output: where the
// compositor scales windows fractionally, its mode's ratio to its logical
// size, in 120ths as fractional-scale's are, and otherwise its integer
// scale.
func (c *waylandConnection) outputScale(output *waylandOutput) float32 {
	if c.scalesFractionally() && output.logical.Width > 0 {
		return float32(math.Round(float64(output.size().Width)*120/float64(output.logical.Width))) / 120
	}
	return float32(max(output.scale, 1))
}

// scalesFractionally answers whether the compositor offers
// fractional-scale, and the viewporter that shows a window's framebuffer at
// a fractional scale.
func (c *waylandConnection) scalesFractionally() bool {
	return c.fractionalScaleManager != 0 && c.viewporter != 0
}

// monitorMetrics answers what the monitor window is on measures: the output
// its surface entered last, or before it entered any, the first of the
// largest scale, which it took its scale from; its size is its current
// mode's, and its scale the window's own as reported, the scale the window
// takes there. It answers false for a window not open, and where no output
// told its mode.
func (c *waylandConnection) monitorMetrics(window platform.Window) (platform.MonitorMetrics, bool) {
	index := c.findWindow(window)
	if index < 0 {
		return platform.MonitorMetrics{}, false
	}
	w := &c.windows[index]
	output := -1
	if len(w.outputs) > 0 {
		output = c.findOutput(w.outputs[len(w.outputs)-1])
	}
	if output < 0 {
		for candidate := range c.outputs {
			if output < 0 || c.outputScale(&c.outputs[candidate]) > c.outputScale(&c.outputs[output]) {
				output = candidate
			}
		}
	}
	if output < 0 || c.outputs[output].mode.Width <= 0 {
		return platform.MonitorMetrics{}, false
	}
	return platform.MonitorMetrics{Size: c.outputs[output].size(), Scale: w.reported.scale}, true
}

// decodeSurface handles an event of the surface of the window at index: its
// entering an output, which becomes its monitor, its leaving one, and the
// buffer scale the compositor prefers for it, each of which may change its
// scale.
func (c *waylandConnection) decodeSurface(index int, event *wayland.Event) {
	w := &c.windows[index]
	switch event.Opcode {
	case wayland.SurfaceEnter, wayland.SurfaceLeave:
		output := c.findOutputByProxy(event.Object(0))
		if output < 0 {
			return
		}
		name := c.outputs[output].name
		w.outputs = slices.DeleteFunc(w.outputs, func(entered uint32) bool { return entered == name })
		if event.Opcode == wayland.SurfaceEnter {
			w.outputs = append(w.outputs, name)
		}
	case wayland.SurfacePreferredBufferScale:
		w.bufferScale = event.Int(0)
	default:
		return
	}
	c.resize(index)
}

// bindOutput binds the wl_output announced as name at version, and asks for
// its xdg_output where the compositor offers xdg-output.
func (c *waylandConnection) bindOutput(name, version uint32) {
	output := waylandOutput{name: name, scale: 1}
	output.proxy = wayland.Bind(c.registry, name, wayland.OutputInterface, min(version, waylandOutputVersion, wayland.OutputInterface.Version()))
	wayland.Listen(output.proxy, makeWaylandTag(waylandOutputTag, name))
	c.outputs = append(c.outputs, output)
	c.describeOutputs()
}

// describeOutputs asks for the xdg_output of every output that lacks one,
// where the compositor offers xdg-output, whichever of an output and the
// manager it announced first.
func (c *waylandConnection) describeOutputs() {
	if c.xdgOutputManager == 0 {
		return
	}
	for index := range c.outputs {
		if output := &c.outputs[index]; output.xdgOutput == 0 {
			output.xdgOutput = wayland.GetXDGOutput(c.xdgOutputManager, output.proxy)
			wayland.Listen(output.xdgOutput, makeWaylandTag(waylandXDGOutputTag, output.name))
		}
	}
}

// decodeOutput handles an event of an output's, or of its xdg_output where
// xdgOutput is true: its transform, its current mode, its scale and its
// logical size. Each may change the scale of the windows on it, so the
// windows are resized as they changed.
func (c *waylandConnection) decodeOutput(event *wayland.Event, xdgOutput bool) {
	index := c.findOutput(uint32(event.Tag >> 8))
	if index < 0 {
		return
	}
	output := &c.outputs[index]
	switch {
	case xdgOutput && event.Opcode == wayland.XDGOutputLogicalSize:
		output.logical = platform.Size{Width: int(event.Int(0)), Height: int(event.Int(1))}
	case xdgOutput:
		return
	case event.Opcode == wayland.OutputGeometry:
		output.turned = event.Int(7)%2 == 1
	case event.Opcode == wayland.OutputMode && event.Uint(0)&wayland.OutputModeCurrent != 0:
		output.mode = platform.Size{Width: int(event.Int(1)), Height: int(event.Int(2))}
	case event.Opcode == wayland.OutputScale:
		output.scale = event.Int(0)
	default:
		return
	}
	c.resizeAll()
}

// removeOutput forgets the output whose global name is name, which the
// compositor withdrew, where it is one: every window on it leaves it.
func (c *waylandConnection) removeOutput(name uint32) {
	index := c.findOutput(name)
	if index < 0 {
		return
	}
	c.outputs[index].destroy()
	c.outputs = slices.Delete(c.outputs, index, index+1)
	for window := range c.windows {
		c.windows[window].outputs = slices.DeleteFunc(c.windows[window].outputs, func(entered uint32) bool { return entered == name })
	}
	c.resizeAll()
}

// destroy destroys the output's objects.
func (o *waylandOutput) destroy() {
	if o.xdgOutput != 0 {
		wayland.DestroyXDGOutput(o.xdgOutput)
	}
	wayland.ReleaseOutput(o.proxy)
}

// findOutput answers the index in outputs of the output whose global name
// is name, or -1.
func (c *waylandConnection) findOutput(name uint32) int {
	return slices.IndexFunc(c.outputs, func(output waylandOutput) bool { return output.name == name })
}

// findOutputByProxy answers the index in outputs of the output whose
// wl_output is proxy, or -1.
func (c *waylandConnection) findOutputByProxy(proxy wayland.Proxy) int {
	return slices.IndexFunc(c.outputs, func(output waylandOutput) bool { return output.proxy == proxy })
}
