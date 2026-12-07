//go:build amd64 || arm64

package platformnative

import (
	"os"
	"strconv"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// x11TextReadLength is the most of the root's RESOURCE_MANAGER, or of the
// XSETTINGS owner's _XSETTINGS_SETTINGS, read, in 32-bit units: 32 KiB, as
// SDL reads the resources.
const x11TextReadLength = 8192

// x11Scale is what the screen's scale, which every window takes, is read
// from, in SDL's order: Xft.dpi of the root's RESOURCE_MANAGER over 96;
// else XSETTINGS' Gdk/WindowScalingFactor, or its Xft/DPI, in 1024ths, over
// 96; else GDK_SCALE; else 1. The resources and the settings are read as
// the connection starts and again as they change, the settings of the
// selection's owner as the connection started: a settings daemon started
// later is not followed.
type x11Scale struct {
	// resourceDPI is the Xft.dpi of the root's RESOURCE_MANAGER, 0 where it
	// holds none.
	resourceDPI int
	// settingsWindow is the window of the XSETTINGS selection's owner as
	// the connection started, 0 where none owned it, and settingsScale the
	// scale its _XSETTINGS_SETTINGS gives, 0 where they give none.
	settingsWindow uint32
	settingsScale  float64
	// environmentScale is GDK_SCALE's, 0 where it is not a whole number
	// above 0.
	environmentScale float64
}

// value answers the screen's scale, the first of those s holds.
func (s *x11Scale) value() float32 {
	switch {
	case s.resourceDPI > 0:
		return float32(float64(s.resourceDPI) / 96)
	case s.settingsScale > 0:
		return float32(s.settingsScale)
	case s.environmentScale > 0:
		return float32(s.environmentScale)
	}
	return 1
}

// startScreen reads the screen's scale and its monitors as the connection
// starts, waiting for the server's answers, and selects their changes: the
// root's properties', whose RESOURCE_MANAGER holds Xft.dpi, and its
// structure's, whose ConfigureNotify RandR sends as it changes the screen;
// the XSETTINGS owner's properties'; and RandR's changes of the screen, its
// CRTCs and outputs. Without RandR 1.5 the screen is the one monitor.
func (c *x11Connection) startScreen() error {
	screen := c.conn.Setup().Screen
	if scale, err := strconv.Atoi(os.Getenv("GDK_SCALE")); err == nil && scale > 0 {
		c.scale.environmentScale = float64(scale)
	}
	c.monitors = append(c.monitors[:0], x11.Monitor{Width: screen.Width, Height: screen.Height})
	if err := c.conn.SelectEvents(screen.Root, x11.EventMaskStructureNotify|x11.EventMaskPropertyChange); err != nil {
		return err
	}
	if err := c.conn.GetSelectionOwner(c.atoms[x11AtomXSettingsSelection], func(_ uint64, reply []byte) {
		if reply[0] == x11.KindReply {
			c.scale.settingsWindow = x11.SelectionOwnerOf(reply)
		}
	}, 0); err != nil {
		return err
	}
	c.readResources()
	if c.conn.HasMonitors() {
		if err := c.conn.SelectMonitorChanges(screen.Root); err != nil {
			return err
		}
		c.readMonitors()
	}
	if err := c.conn.Sync(); err != nil {
		return err
	}
	if c.scale.settingsWindow != 0 {
		// The owner's window is another client's: its properties' changes
		// are selected, not its structure's, whose DestroyNotify would give
		// its XID among the connection's. Where it is destroyed meanwhile,
		// the error goes to no handler yet, and the read finds no settings.
		if err := c.conn.SelectEvents(c.scale.settingsWindow, x11.EventMaskPropertyChange); err != nil {
			return err
		}
		c.readSettings()
		if err := c.conn.Sync(); err != nil {
			return err
		}
	}
	c.decodeReplies()
	return nil
}

// readResources reads the root's RESOURCE_MANAGER, its reply buffered by
// readHandler. A read fails only where the connection has, which the next
// Poll reports.
func (c *x11Connection) readResources() {
	_ = c.conn.GetProperty(c.conn.Setup().Screen.Root, x11.AtomResourceManager, x11TextReadLength, c.readHandler, x11ReadResources<<x11ReadShift)
}

// readSettings reads the XSETTINGS owner's _XSETTINGS_SETTINGS, its reply
// buffered by readHandler. A read fails only where the connection has, which
// the next Poll reports.
func (c *x11Connection) readSettings() {
	_ = c.conn.GetProperty(c.scale.settingsWindow, c.atoms[x11AtomXSettingsSettings], x11TextReadLength, c.readHandler, x11ReadSettings<<x11ReadShift)
}

// readMonitors reads RandR's monitors, its reply buffered by readHandler. A
// read fails only where the connection has, which the next Poll reports.
func (c *x11Connection) readMonitors() {
	_ = c.conn.GetMonitors(c.conn.Setup().Screen.Root, c.readHandler, x11ReadMonitors<<x11ReadShift)
}

// askMonitorsAgain reads the monitors again where the decode just done read
// a change to them, and RandR tells them. Its reply is decoded at the next.
func (c *x11Connection) askMonitorsAgain() {
	if !c.monitorsChanged {
		return
	}
	c.monitorsChanged = false
	if c.conn.HasMonitors() {
		c.readMonitors()
	}
}

// receiveResources handles reply, to a read of the root's RESOURCE_MANAGER:
// it keeps the Xft.dpi it holds, none where the read failed or the
// property holds none, and reports each window at the scale that makes, and
// keeps the cursor theme they name, which a shape is read from as it is
// first shown. It allocates, as the theme is made.
func (c *x11Connection) receiveResources(reply []byte) {
	var resources []byte
	if reply[0] == x11.KindReply {
		_, _, resources = x11.PropertyValue(reply)
	}
	c.scale.resourceDPI, _ = x11.ResourceInteger(resources, "Xft.dpi")
	screen := c.conn.Setup().Screen
	c.cursor.theme = makeX11CursorTheme(resources, screen.Width, screen.Height)
	c.rescale()
}

// receiveSettings handles reply, to a read of the XSETTINGS owner's
// _XSETTINGS_SETTINGS: it keeps the scale they give, their
// Gdk/WindowScalingFactor, or their Xft/DPI over 96, none where the read
// failed or they hold neither, and reports each window at the scale that
// makes.
func (c *x11Connection) receiveSettings(reply []byte) {
	c.scale.settingsScale = 0
	if reply[0] == x11.KindReply {
		_, _, value := x11.PropertyValue(reply)
		if factor, ok := x11.SettingsInteger(value, "Gdk/WindowScalingFactor"); ok && factor > 0 {
			c.scale.settingsScale = float64(factor)
		} else if dpi, ok := x11.SettingsInteger(value, "Xft/DPI"); ok && dpi > 0 {
			c.scale.settingsScale = float64(dpi) / 1024 / 96
		}
	}
	c.rescale()
}

// receiveMonitors handles reply, to a read of RandR's monitors: it keeps
// them, or the screen where RandR tells none, and the ones kept before
// where the read failed.
func (c *x11Connection) receiveMonitors(reply []byte) {
	if reply[0] != x11.KindReply {
		return
	}
	c.monitors = x11.AppendMonitors(c.monitors[:0], reply)
	if len(c.monitors) == 0 {
		screen := c.conn.Setup().Screen
		c.monitors = append(c.monitors, x11.Monitor{Width: screen.Width, Height: screen.Height})
	}
}

// rescale reports each window at the scale in force where it was last at
// another.
func (c *x11Connection) rescale() {
	for index := range c.windows {
		c.resize(index, c.windows[index].pixels)
	}
}

// monitorMetrics answers what the monitor window is on measures: the first
// of the monitors holding the window's centre, or where none does, the
// first RandR tells; its size is the monitor's, and its scale
// the window's own as reported, the screen's, which every monitor has. It
// answers false for a window not open.
func (c *x11Connection) monitorMetrics(window platform.Window) (platform.MonitorMetrics, bool) {
	index := c.findWindow(window)
	if index < 0 || len(c.monitors) == 0 {
		return platform.MonitorMetrics{}, false
	}
	w := &c.windows[index]
	x := w.x + w.pixels.Width/2
	y := w.y + w.pixels.Height/2
	monitor := c.monitors[0]
	for _, candidate := range c.monitors {
		if x >= int(candidate.X) && x < int(candidate.X)+int(candidate.Width) && y >= int(candidate.Y) && y < int(candidate.Y)+int(candidate.Height) {
			monitor = candidate
			break
		}
	}
	return platform.MonitorMetrics{Size: platform.Size{Width: int(monitor.Width), Height: int(monitor.Height)}, Scale: w.scale}, true
}
