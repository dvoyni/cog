//go:build amd64 || arm64

package platformnative

import (
	"errors"
	"fmt"
	"slices"
	"time"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// The highest version of each global the plugin binds, at the lower of it
// and the compositor's: what it handles of each.
const (
	waylandCompositorVersion = 4
	waylandWMBaseVersion     = 6
	// waylandSeatVersion is wl_seat's 10, at which its wl_keyboard marks the
	// repeats the compositor counts. It is bound at no more than libwayland's
	// own wl_seat either, which fails the connection on an event its tables
	// lack, as a newer wl_pointer's.
	waylandSeatVersion       = 10
	waylandActivationVersion = 1
)

// waylandFirstConfigureTimeout is how long an open or a show waits for the
// compositor's first configure of the window, which it answers the first
// commit with at once, before the open fails.
const waylandFirstConfigureTimeout = 5 * time.Second

// The kinds of object a tag names, in its low byte, the window of a
// window's objects in the bytes above.
const (
	waylandRegistryTag uintptr = iota + 1
	waylandSeatTag
	waylandKeyboardTag
	waylandPointerTag
	waylandWMBaseTag
	waylandXDGSurfaceTag
	waylandToplevelTag
	waylandActivationTokenTag
)

// errWaylandNotConnected is what opening a window answers while the plugin
// holds no connection to the compositor: its start failed, or the
// connection broke.
var errWaylandNotConnected = errors.New("platformnative: not connected to the Wayland compositor")

// waylandConnection is the plugin's connection to the Wayland compositor,
// which its window system and input source share: the globals it bound,
// its windows, the seat's keyboard and pointer, and the window changes it
// decoded that no Pump has reported yet. It is used on the main thread
// alone.
type waylandConnection struct {
	display    wayland.Display
	registry   wayland.Proxy
	compositor wayland.Proxy
	wmBase     wayland.Proxy
	// seat is the first wl_seat the compositor announced, 0 where it
	// announced none, and keyboard and pointer what the connection keeps of
	// its keyboard and its pointer. The keyboard keeps the input changes of
	// both, in the order decoded.
	seat     wayland.Proxy
	keyboard waylandKeyboard
	pointer  waylandPointer
	// activation is xdg_activation_v1, where the compositor offers it.
	activation wayland.Proxy
	// appID is the app ID every toplevel is given, read at connect.
	appID string
	// windows are the windows open, in the order they opened, found by
	// scanning, since a game has few; lastWindowID is the last id given
	// one, which tags its objects.
	windows      []waylandWindow
	lastWindowID uint32
	// changes are the window changes decoded since the last Pump took them.
	changes []platform.WindowChange
}

// connect connects to the compositor and binds its globals, wl_compositor
// and xdg_wm_base, failing where it offers neither, on the main thread. It
// answers why it could not connect, holding no connection then.
func (c *waylandConnection) connect() error {
	if err := wayland.Load(); err != nil {
		return fmt.Errorf("platformnative: %w", err)
	}
	display, err := wayland.Connect()
	if err != nil {
		return fmt.Errorf("platformnative: %w", err)
	}
	c.display = display
	c.appID = readAppID()
	c.registry = display.GetRegistry()
	wayland.Listen(c.registry, waylandRegistryTag)
	if err := display.Roundtrip(); err != nil {
		c.disconnect()
		return fmt.Errorf("platformnative: %w", err)
	}
	c.decode()
	if c.compositor == 0 || c.wmBase == 0 {
		c.disconnect()
		return errors.New("platformnative: the Wayland compositor offers no wl_compositor or no xdg_wm_base")
	}
	// The seat's capabilities come a round trip after its bind, and its
	// keyboard's keymap one after the keyboard is asked for, so that the
	// keys are labelled from the first pump.
	for round := 0; round < 2 && c.seat != 0 && c.keyboard.keymap == nil; round++ {
		if err := display.Roundtrip(); err != nil {
			c.disconnect()
			return fmt.Errorf("platformnative: %w", err)
		}
		c.decode()
	}
	return nil
}

// disconnect destroys every window left open and the globals, and closes
// the connection, on the main thread.
func (c *waylandConnection) disconnect() {
	for index := range c.windows {
		c.windows[index].destroy()
	}
	if c.keyboard.proxy != 0 {
		wayland.ReleaseKeyboard(c.keyboard.proxy)
	}
	if c.pointer.proxy != 0 {
		wayland.ReleasePointer(c.pointer.proxy)
	}
	if c.seat != 0 {
		wayland.ReleaseSeat(c.seat)
	}
	if c.activation != 0 {
		wayland.DestroyActivation(c.activation)
	}
	if c.wmBase != 0 {
		wayland.DestroyWMBase(c.wmBase)
	}
	if c.compositor != 0 {
		wayland.Destroy(c.compositor)
	}
	if c.registry != 0 {
		wayland.Destroy(c.registry)
	}
	if c.display != 0 {
		c.display.Disconnect()
	}
	wayland.ClearEvents()
	*c = waylandConnection{}
}

// read reads what the compositor sent without waiting and decodes it. Where
// the connection broke, it reports every window closed and disconnects.
func (c *waylandConnection) read() {
	err := c.display.Read()
	c.decode()
	if err == nil {
		return
	}
	changes := c.changes
	for _, closed := range c.windows {
		changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeClosed, Window: closed.window})
	}
	c.disconnect()
	c.changes = changes
}

// decode handles every event the dispatcher buffered, in order: it binds
// the globals announced, answers pings, acknowledges configures, follows
// the seat's keyboard and pointer, activates windows with the tokens given,
// and adds the window changes they make to changes and the input changes to
// the keyboard's. An event of a window closed since is dropped.
func (c *waylandConnection) decode() {
	for _, event := range wayland.Events() {
		kind := event.Tag & 0xFF
		switch {
		case kind == waylandRegistryTag && event.Opcode == wayland.RegistryGlobal:
			c.bindGlobal(event.Uint(0), event.Bytes(1), event.Uint(2))
		case kind == waylandSeatTag && event.Opcode == wayland.SeatCapabilities:
			c.followCapabilities(event.Uint(0))
		case kind == waylandKeyboardTag:
			c.decodeKeyboard(&event)
		case kind == waylandPointerTag:
			c.decodePointer(&event)
		case kind == waylandWMBaseTag && event.Opcode == wayland.WMBasePing:
			wayland.Pong(c.wmBase, event.Uint(0))
		case kind == waylandXDGSurfaceTag && event.Opcode == wayland.XDGSurfaceConfigure:
			if index := c.findWindowByTag(event.Tag); index >= 0 && c.windows[index].xdgSurface == event.Proxy {
				wayland.AckConfigure(event.Proxy, event.Uint(0))
				c.windows[index].configured = true
			}
		case kind == waylandToplevelTag && event.Opcode == wayland.ToplevelClose:
			if index := c.findWindowByTag(event.Tag); index >= 0 {
				c.changes = append(c.changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: c.windows[index].window})
			}
		case kind == waylandActivationTokenTag && event.Opcode == wayland.ActivationTokenDone:
			c.activateWithToken(event.Tag, event.Proxy, event.Bytes(0))
		}
	}
	wayland.ClearEvents()
}

// bindGlobal binds the global announced as name, of iface at version, where
// it is one the plugin uses, at the lower of version and the plugin's own:
// of the seats, the first.
func (c *waylandConnection) bindGlobal(name uint32, iface []byte, version uint32) {
	switch string(iface) {
	case "wl_seat":
		if c.seat == 0 {
			c.seat = wayland.Bind(c.registry, name, wayland.SeatInterface, min(version, waylandSeatVersion, wayland.SeatInterface.Version()))
			wayland.Listen(c.seat, waylandSeatTag)
		}
	case "wl_compositor":
		c.compositor = wayland.Bind(c.registry, name, wayland.CompositorInterface, min(version, waylandCompositorVersion))
	case "xdg_wm_base":
		c.wmBase = wayland.Bind(c.registry, name, wayland.WMBaseInterface, min(version, waylandWMBaseVersion))
		wayland.Listen(c.wmBase, waylandWMBaseTag)
	case "xdg_activation_v1":
		c.activation = wayland.Bind(c.registry, name, wayland.ActivationInterface, min(version, waylandActivationVersion))
	}
}

// openWindow makes window's surface as entry asks, and its role unless
// entry is hidden, titled and fullscreen as entry asks, waiting for its
// first configure, and adds the window open to changes, at entry's size
// and scale 1. It answers why it could not, having made nothing then.
func (c *waylandConnection) openWindow(window platform.Window, entry platform.WindowEntry) error {
	if c.display == 0 {
		return errWaylandNotConnected
	}
	c.lastWindowID++
	opened := waylandWindow{window: window, id: c.lastWindowID, surface: wayland.CreateSurface(c.compositor), title: entry.Title, fullscreen: entry.Fullscreen}
	c.windows = append(c.windows, opened)
	if !entry.Hidden {
		if err := c.showWindow(len(c.windows) - 1); err != nil {
			c.closeWindow(window)
			return err
		}
	}
	c.changes = append(c.changes, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            entry.Size,
		FramebufferSize: entry.Size,
		Scale:           1,
		Native:          platform.NativeHandle{System: platform.WindowSystemWayland, Display: uintptr(c.display), Window: uintptr(opened.surface)},
	})
	return nil
}

// showWindow gives the window at index its toplevel role, with the app ID,
// its title and fullscreen where it is, and commits it with no buffer, then
// waits, dispatching, until the compositor's first configure is
// acknowledged, so that a shown window is always drawable: about one round
// trip. Then it asks for the window raised. Decoding adds no window and
// closes none, so the window stays at index meanwhile. It answers why it
// could not.
func (c *waylandConnection) showWindow(index int) error {
	shown := &c.windows[index]
	shown.xdgSurface = wayland.GetXDGSurface(c.wmBase, shown.surface)
	wayland.Listen(shown.xdgSurface, makeWaylandTag(waylandXDGSurfaceTag, shown.id))
	shown.toplevel = wayland.GetToplevel(shown.xdgSurface)
	wayland.Listen(shown.toplevel, makeWaylandTag(waylandToplevelTag, shown.id))
	wayland.SetAppID(shown.toplevel, c.appID)
	wayland.SetTitle(shown.toplevel, shown.title)
	if shown.fullscreen {
		wayland.SetFullscreen(shown.toplevel)
	}
	wayland.Commit(shown.surface)
	for deadline := time.Now().Add(waylandFirstConfigureTimeout); !shown.configured; {
		if time.Now().After(deadline) {
			return fmt.Errorf("platformnative: the Wayland compositor sent no configure of a window in %v", waylandFirstConfigureTimeout)
		}
		if err := c.display.Roundtrip(); err != nil {
			return fmt.Errorf("platformnative: %w", err)
		}
		c.decode()
	}
	c.activateWindow(index)
	return nil
}

// closeWindow destroys window's objects, and drops the changes it had yet
// to report, the keyboard's focus and the pointer with them. It answers
// whether window was open.
func (c *waylandConnection) closeWindow(window platform.Window) bool {
	index := c.findWindow(window)
	if index < 0 {
		return false
	}
	c.pointer.forget(window)
	c.keyboard.forget(window)
	c.windows[index].destroy()
	c.windows = slices.Delete(c.windows, index, index+1)
	c.changes = slices.DeleteFunc(c.changes, func(change platform.WindowChange) bool { return change.Window == window })
	return true
}

// findWindow answers the index of window in windows, or -1.
func (c *waylandConnection) findWindow(window platform.Window) int {
	for index := range c.windows {
		if c.windows[index].window == window {
			return index
		}
	}
	return -1
}

// findWindowByTag answers the index in windows of the window whose object
// tag names, or -1.
func (c *waylandConnection) findWindowByTag(tag uintptr) int {
	id := uint32(tag >> 8)
	for index := range c.windows {
		if c.windows[index].id == id {
			return index
		}
	}
	return -1
}

// waylandWindow is one window open over the connection: its surface, and
// its role, its xdg_surface and xdg_toplevel, while it is shown.
type waylandWindow struct {
	window     platform.Window
	id         uint32
	surface    wayland.Proxy
	xdgSurface wayland.Proxy
	toplevel   wayland.Proxy
	// configured is whether its role's first configure was acknowledged.
	configured bool
	// title and fullscreen are what its toplevel was given, or is given at
	// the window's next show while it is hidden.
	title      string
	fullscreen bool
	// activationToken is the xdg_activation_token_v1 asked as it was last
	// shown, until the compositor gives its string.
	activationToken wayland.Proxy
}

// destroy destroys the window's objects, its role's first.
func (w *waylandWindow) destroy() {
	w.destroyRole()
	wayland.DestroySurface(w.surface)
}

// makeWaylandTag answers the tag of the object of kind belonging to the
// window of id, or to none where id is 0.
func makeWaylandTag(kind uintptr, id uint32) uintptr { return uintptr(id)<<8 | kind }

// probeWayland answers whether a compositor answers at WAYLAND_DISPLAY, and
// the interface of each global it offers, over a connection of its own,
// closed before it returns, as the start order needs them in Init.
func probeWayland() (answered bool, globals []string) {
	if err := wayland.Load(); err != nil {
		return false, nil
	}
	display, err := wayland.Connect()
	if err != nil {
		return false, nil
	}
	registry := display.GetRegistry()
	wayland.Listen(registry, waylandRegistryTag)
	if display.Roundtrip() == nil {
		for _, event := range wayland.Events() {
			if event.Opcode == wayland.RegistryGlobal {
				globals = append(globals, string(event.Bytes(1)))
			}
		}
	}
	wayland.ClearEvents()
	wayland.Destroy(registry)
	display.Disconnect()
	return true, globals
}
