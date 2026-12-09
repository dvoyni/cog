//go:build !android && (amd64 || arm64)

package host

import (
	"errors"
	"fmt"
	"slices"
	"time"

	"github.com/dvoyni/cog/plugins/host/internal/wayland"
	"github.com/dvoyni/cog/plugins/platform"
	"golang.org/x/sys/unix"
)

// The highest version of each global the plugin binds, at the lower of it
// and the compositor's: what it handles of each.
const (
	// waylandCompositorVersion is wl_compositor's 6, whose surfaces tell
	// the buffer scale the compositor prefers.
	waylandCompositorVersion = 6
	waylandWMBaseVersion     = 6
	// waylandSeatVersion is wl_seat's 10, at which its wl_keyboard marks the
	// repeats the compositor counts. It is bound at no more than libwayland's
	// own wl_seat either, which fails the connection on an event its tables
	// lack, as a newer wl_pointer's.
	waylandSeatVersion       = 10
	waylandActivationVersion = 1
	// waylandDecorationManagerVersion is xdg-decoration's 1, its only one.
	waylandDecorationManagerVersion = 1
	// waylandToplevelIconVersion is xdg-toplevel-icon's 1, its only one.
	waylandToplevelIconVersion = 1
	// waylandIdleInhibitVersion is idle-inhibit-unstable-v1's 1, its only
	// one.
	waylandIdleInhibitVersion = 1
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
	waylandTextInputTag
	waylandWMBaseTag
	waylandXDGSurfaceTag
	waylandToplevelTag
	waylandActivationTokenTag
	waylandSurfaceTag
	waylandFractionalScaleTag
	waylandDecorationTag
	// waylandLibdecorFrameTag is a window's libdecor frame's.
	waylandLibdecorFrameTag
	waylandConstraintTag
	waylandRelativePointerTag
	// The objects of an output carry its global's name above the kind.
	waylandOutputTag
	waylandXDGOutputTag
)

// errWaylandNotConnected is what opening a window answers while the plugin
// holds no connection to the compositor: its start failed, or the
// connection broke.
var errWaylandNotConnected = errors.New("host: not connected to the Wayland compositor")

// waylandConnection is the plugin's connection to the Wayland compositor,
// which its window system and input source share: the globals it bound,
// its windows, the seat's keyboard and pointer, the cursor, and the window
// changes it decoded that no Pump has reported yet. It is used on the main
// thread alone.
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
	// text is what the connection keeps of text input, the seat's text
	// input among it.
	text waylandText
	// cursor is what it keeps of the cursor: the globals it is shown, held
	// and moved through, and the theme's cursors.
	cursor waylandCursor
	// activation is xdg_activation_v1, and decorationManager
	// zxdg_decoration_manager_v1, where the compositor offers them.
	activation        wayland.Proxy
	decorationManager wayland.Proxy
	// libdecor is libdecor's context, where the compositor offers no
	// xdg-decoration and the system's libdecor loads, which then makes the
	// windows' toplevels; plainDecorations is Config.PlainLinuxDecorations,
	// which makes it on an OS thread other than the main one, so that
	// libdecor draws with its Cairo plugin, not GTK's.
	libdecor         wayland.LibdecorContext
	plainDecorations bool
	// viewporter, fractionalScaleManager and xdgOutputManager are the
	// globals of the windows' scale and the outputs', where the compositor
	// offers them, and outputs the outputs it announced, in order.
	viewporter             wayland.Proxy
	fractionalScaleManager wayland.Proxy
	xdgOutputManager       wayland.Proxy
	outputs                []waylandOutput
	// appID is the app ID every toplevel is given, read at connect.
	appID string
	// shm is wl_shm, which the theme's cursors and the icon are drawn into,
	// 0 where the compositor offers none.
	shm wayland.Proxy
	// icons is the icon every toplevel is given, set before connect, which
	// drops it once toplevelIcon is made; iconManager is
	// xdg_toplevel_icon_manager_v1, where the compositor offers it, and
	// toplevelIcon the xdg_toplevel_icon_v1 made of icons at connect, whose
	// pixels iconBuffers hold as long as it lives.
	icons        []windowIcon
	iconManager  wayland.Proxy
	toplevelIcon wayland.Proxy
	iconBuffers  []wayland.Proxy
	// idleInhibitManager is zwp_idle_inhibit_manager_v1, where the
	// compositor offers it, which gives every window an idle inhibitor
	// while the device is kept awake, and screenSaver what the connection
	// keeps of the device kept awake.
	idleInhibitManager wayland.Proxy
	screenSaver        linuxScreenSaver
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
		return fmt.Errorf("host: %w", err)
	}
	display, err := wayland.Connect()
	if err != nil {
		return fmt.Errorf("host: %w", err)
	}
	c.display = display
	c.appID = readAppID()
	c.registry = display.GetRegistry()
	wayland.Listen(c.registry, waylandRegistryTag)
	if err := display.Roundtrip(); err != nil {
		c.disconnect()
		return fmt.Errorf("host: %w", err)
	}
	c.decode()
	if c.compositor == 0 || c.wmBase == 0 {
		c.disconnect()
		return errors.New("host: the Wayland compositor offers no wl_compositor or no xdg_wm_base")
	}
	// The outputs tell their mode and scale a round trip after their bind,
	// so that the first window opens on them.
	if len(c.outputs) > 0 {
		if err := display.Roundtrip(); err != nil {
			c.disconnect()
			return fmt.Errorf("host: %w", err)
		}
		c.decode()
	}
	// The seat's capabilities come a round trip after its bind, and its
	// keyboard's keymap one after the keyboard is asked for, so that the
	// keys are labelled from the first pump.
	for round := 0; round < 2 && c.seat != 0 && c.keyboard.keymap == nil; round++ {
		if err := display.Roundtrip(); err != nil {
			c.disconnect()
			return fmt.Errorf("host: %w", err)
		}
		c.decode()
	}
	if c.decorationManager == 0 && wayland.LoadLibdecor() == nil {
		if err := c.startLibdecor(); err != nil {
			c.disconnect()
			return fmt.Errorf("host: %w", err)
		}
	}
	c.loadCursorTheme()
	c.makeToplevelIcon()
	c.icons = nil
	return nil
}

// startLibdecor makes libdecor's context, which makes the toplevels where
// the compositor draws no decorations, with GTK's plugin unless
// plainDecorations keeps it out, and waits the two round trips over which
// libdecor and its plugin bind their globals, so that the first window is
// decorated. Where libdecor makes no context, the windows are bare. It
// answers the connection's error where it broke.
func (c *waylandConnection) startLibdecor() error {
	if c.plainDecorations {
		c.libdecor = wayland.NewLibdecorContextOffMainThread(c.display)
	} else {
		c.libdecor = wayland.NewLibdecorContext(c.display)
	}
	if c.libdecor == 0 {
		return nil
	}
	for range 2 {
		if err := c.display.Roundtrip(); err != nil {
			return err
		}
	}
	c.decode()
	return nil
}

// disconnect destroys every window left open, libdecor's context and the
// globals, releases the session's screensaver and closes the connection, on
// the main thread. It keeps plainDecorations, which is the plugin's config.
func (c *waylandConnection) disconnect() {
	for index := range c.windows {
		c.windows[index].destroy()
	}
	c.screenSaver.keepAwake(false)
	if c.idleInhibitManager != 0 {
		wayland.DestroyIdleInhibitManager(c.idleInhibitManager)
	}
	if c.toplevelIcon != 0 {
		wayland.DestroyToplevelIcon(c.toplevelIcon)
	}
	for _, buffer := range c.iconBuffers {
		wayland.DestroyBuffer(buffer)
	}
	if c.iconManager != 0 {
		wayland.DestroyToplevelIconManager(c.iconManager)
	}
	c.stopText()
	if c.libdecor != 0 {
		c.libdecor.Unref()
	}
	if c.keyboard.proxy != 0 {
		wayland.ReleaseKeyboard(c.keyboard.proxy)
	}
	if c.pointer.proxy != 0 {
		c.releaseCursorDevices()
		wayland.ReleasePointer(c.pointer.proxy)
	}
	c.releaseCursor()
	if c.shm != 0 {
		wayland.Destroy(c.shm)
	}
	if c.seat != 0 {
		wayland.ReleaseSeat(c.seat)
	}
	if c.activation != 0 {
		wayland.DestroyActivation(c.activation)
	}
	if c.decorationManager != 0 {
		wayland.DestroyDecorationManager(c.decorationManager)
	}
	for index := range c.outputs {
		c.outputs[index].destroy()
	}
	if c.xdgOutputManager != 0 {
		wayland.DestroyXDGOutputManager(c.xdgOutputManager)
	}
	if c.fractionalScaleManager != 0 {
		wayland.DestroyFractionalScaleManager(c.fractionalScaleManager)
	}
	if c.viewporter != 0 {
		wayland.DestroyViewporter(c.viewporter)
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
	*c = waylandConnection{plainDecorations: c.plainDecorations}
}

// read reads what the compositor sent without waiting and decodes it,
// through libdecor where it makes the toplevels, so that its plugin reads
// its own events too. Where the connection broke, it reports every window
// closed and disconnects.
func (c *waylandConnection) read() {
	var err error
	if c.libdecor != 0 {
		err = c.libdecor.Dispatch(c.display)
	} else {
		err = c.display.Read()
	}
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
// the globals announced and forgets the outputs withdrawn, answers pings,
// acknowledges configures and applies them, follows the outputs and the
// windows' scale, follows the seat's keyboard and pointer, the constraints'
// effect and the pointer's relative motion, activates windows with the
// tokens given, and adds the window changes they make to changes and the
// input changes to the keyboard's. An event of a window closed since is
// dropped.
func (c *waylandConnection) decode() {
	for _, event := range wayland.Events() {
		kind := event.Tag & 0xFF
		switch {
		case kind == waylandRegistryTag && event.Opcode == wayland.RegistryGlobal:
			c.bindGlobal(event.Uint(0), event.Bytes(1), event.Uint(2))
		case kind == waylandRegistryTag && event.Opcode == wayland.RegistryGlobalRemove:
			c.removeOutput(event.Uint(0))
		case kind == waylandOutputTag || kind == waylandXDGOutputTag:
			c.decodeOutput(&event, kind == waylandXDGOutputTag)
		case kind == waylandSeatTag && event.Opcode == wayland.SeatCapabilities:
			c.followCapabilities(event.Uint(0))
		case kind == waylandKeyboardTag:
			c.decodeKeyboard(&event)
		case kind == waylandTextInputTag:
			c.decodeTextInput(&event)
		case kind == waylandPointerTag:
			c.decodePointer(&event)
		case kind == waylandRelativePointerTag && event.Opcode == wayland.RelativePointerMotion:
			c.moveLockedPointer(readFixedPoint(event.Int(4), event.Int(5)))
		case kind == waylandConstraintTag:
			if index := c.findWindowByTag(event.Tag); index >= 0 && c.windows[index].constraint == event.Proxy {
				c.holdCursor(index, event.Opcode == wayland.ConstraintActivated)
			}
		case kind == waylandWMBaseTag && event.Opcode == wayland.WMBasePing:
			wayland.Pong(c.wmBase, event.Uint(0))
		case kind == waylandXDGSurfaceTag && event.Opcode == wayland.XDGSurfaceConfigure:
			if index := c.findWindowByTag(event.Tag); index >= 0 && c.windows[index].xdgSurface == event.Proxy {
				wayland.AckConfigure(event.Proxy, event.Uint(0))
				c.windows[index].configured = true
				c.applyConfigure(index)
			}
		case kind == waylandToplevelTag && event.Opcode == wayland.ToplevelConfigure:
			if index := c.findWindowByTag(event.Tag); index >= 0 && c.windows[index].toplevel == event.Proxy {
				c.windows[index].keepConfigure(event.Int(0), event.Int(1), event.Bytes(2))
			}
		case kind == waylandLibdecorFrameTag && event.Opcode == wayland.LibdecorFrameConfigure:
			if index := c.findWindowByTag(event.Tag); index >= 0 && c.windows[index].libdecorFrame == wayland.LibdecorFrame(event.Proxy) {
				c.windows[index].keepLibdecorConfigure(event.Int(0), event.Int(1), event.Uint(2))
				c.windows[index].configured = true
				c.applyConfigure(index)
			}
		case kind == waylandDecorationTag && event.Opcode == wayland.ToplevelDecorationConfigure:
			if index := c.findWindowByTag(event.Tag); index >= 0 && c.windows[index].decoration == event.Proxy {
				c.windows[index].configuring.decoration = event.Uint(0)
			}
		case kind == waylandSurfaceTag:
			if index := c.findWindowByTag(event.Tag); index >= 0 {
				c.decodeSurface(index, &event)
			}
		case kind == waylandFractionalScaleTag && event.Opcode == wayland.FractionalScalePreferred:
			if index := c.findWindowByTag(event.Tag); index >= 0 {
				c.windows[index].fractionalScale = event.Uint(0)
				c.resize(index)
			}
		case kind == waylandToplevelTag && event.Opcode == wayland.ToplevelClose, kind == waylandLibdecorFrameTag && event.Opcode == wayland.LibdecorFrameClose:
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
// it is one the plugin uses, at the lower of version and the plugin's own,
// and for wl_compositor and wl_output of libwayland's table, beyond which a
// newer version's events would break the connection: of the seats, the
// first, and every output.
func (c *waylandConnection) bindGlobal(name uint32, iface []byte, version uint32) {
	switch string(iface) {
	case "wl_seat":
		if c.seat == 0 {
			c.seat = wayland.Bind(c.registry, name, wayland.SeatInterface, min(version, waylandSeatVersion, wayland.SeatInterface.Version()))
			wayland.Listen(c.seat, waylandSeatTag)
			c.bindTextInput()
		}
	case "zwp_text_input_manager_v3":
		c.text.manager = wayland.Bind(c.registry, name, wayland.TextInputManagerInterface, min(version, waylandTextInputVersion))
		c.bindTextInput()
	case "wl_compositor":
		c.compositor = wayland.Bind(c.registry, name, wayland.CompositorInterface, min(version, waylandCompositorVersion, wayland.CompositorInterface.Version()))
	case "wl_output":
		c.bindOutput(name, version)
	case "zxdg_output_manager_v1":
		c.xdgOutputManager = wayland.Bind(c.registry, name, wayland.XDGOutputManagerInterface, min(version, waylandXDGOutputManagerVersion))
		c.describeOutputs()
	case "wp_viewporter":
		c.viewporter = wayland.Bind(c.registry, name, wayland.ViewporterInterface, min(version, waylandViewporterVersion))
	case "wp_fractional_scale_manager_v1":
		c.fractionalScaleManager = wayland.Bind(c.registry, name, wayland.FractionalScaleManagerInterface, min(version, waylandFractionalScaleVersion))
	case "xdg_wm_base":
		c.wmBase = wayland.Bind(c.registry, name, wayland.WMBaseInterface, min(version, waylandWMBaseVersion))
		wayland.Listen(c.wmBase, waylandWMBaseTag)
	case "xdg_activation_v1":
		c.activation = wayland.Bind(c.registry, name, wayland.ActivationInterface, min(version, waylandActivationVersion))
	case "zwp_idle_inhibit_manager_v1":
		c.idleInhibitManager = wayland.Bind(c.registry, name, wayland.IdleInhibitManagerInterface, min(version, waylandIdleInhibitVersion))
	case "xdg_toplevel_icon_manager_v1":
		c.iconManager = wayland.Bind(c.registry, name, wayland.ToplevelIconManagerInterface, min(version, waylandToplevelIconVersion))
	case decorationGlobal:
		c.decorationManager = wayland.Bind(c.registry, name, wayland.DecorationManagerInterface, min(version, waylandDecorationManagerVersion))
	case "wl_shm":
		c.shm = wayland.Bind(c.registry, name, wayland.ShmInterface, min(version, waylandShmVersion))
	case "wp_cursor_shape_manager_v1":
		c.cursor.shapeManager = wayland.Bind(c.registry, name, wayland.CursorShapeManagerInterface, min(version, waylandCursorShapeVersion))
	case "zwp_pointer_constraints_v1":
		c.cursor.constraints = wayland.Bind(c.registry, name, wayland.PointerConstraintsInterface, min(version, waylandPointerConstraintsVersion))
	case "zwp_relative_pointer_manager_v1":
		c.cursor.relativeManager = wayland.Bind(c.registry, name, wayland.RelativePointerManagerInterface, min(version, waylandRelativePointerVersion))
	case "wp_pointer_warp_v1":
		c.cursor.warp = wayland.Bind(c.registry, name, wayland.PointerWarpInterface, min(version, waylandPointerWarpVersion))
	}
}

// openWindow makes window's surface as entry asks, with its viewport and
// its fractional scale where the compositor offers them, and its role
// unless entry is hidden, titled and fullscreen as entry asks, waiting for
// its first configure, and adds the window open to changes, before any
// change decoded meanwhile: at the size its first configure gave it, or
// entry's, and the scale it has, which before the compositor tells one is
// the largest of the outputs'. It answers why it could not, having made
// nothing then.
func (c *waylandConnection) openWindow(window platform.Window, entry platform.WindowEntry) error {
	if c.display == 0 {
		return errWaylandNotConnected
	}
	c.lastWindowID++
	size := openedSize(entry)
	opened := waylandWindow{window: window, id: c.lastWindowID, surface: wayland.CreateSurface(c.compositor), title: entry.Title, fullscreen: entry.Fullscreen, size: size, floating: size}
	wayland.Listen(opened.surface, makeWaylandTag(waylandSurfaceTag, opened.id))
	if c.viewporter != 0 {
		opened.viewport = wayland.GetViewport(c.viewporter, opened.surface)
	}
	if c.scalesFractionally() {
		opened.fractional = wayland.GetFractionalScale(c.fractionalScaleManager, opened.surface)
		wayland.Listen(opened.fractional, makeWaylandTag(waylandFractionalScaleTag, opened.id))
	}
	c.inhibitIdle(&opened)
	c.windows = append(c.windows, opened)
	index := len(c.windows) - 1
	decoded := len(c.changes)
	if !entry.Hidden {
		if err := c.showWindow(index); err != nil {
			c.closeWindow(window)
			return err
		}
	}
	shown := &c.windows[index]
	shown.reported = c.measure(shown)
	c.scaleSurface(shown)
	c.changes = slices.Insert(c.changes, decoded, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            shown.reported.size,
		FramebufferSize: shown.reported.framebuffer,
		Scale:           shown.reported.scale,
		Native:          platform.NativeHandle{System: platform.WindowSystemWayland, Display: uintptr(c.display), Window: uintptr(opened.surface)},
	})
	return nil
}

// showWindow gives the window at index its toplevel role, with the app ID,
// its title, the icon, fullscreen where it is, and its decorations, and commits it
// with no buffer, then waits, dispatching, until the compositor's first
// configure is acknowledged, so that a shown window is always drawable:
// about one round trip. Then it asks for the window raised, and constrains
// the pointer to it as its cursor's mode asks. Where libdecor runs, the
// window's libdecor frame is its role, in place of an xdg_surface and a
// toplevel of the plugin's own. Decoding adds no window and closes none, so
// the window stays at index meanwhile. It answers why it could not.
func (c *waylandConnection) showWindow(index int) error {
	shown := &c.windows[index]
	if c.libdecor != 0 {
		shown.libdecorFrame = c.libdecor.Decorate(shown.surface, makeWaylandTag(waylandLibdecorFrameTag, shown.id))
	}
	if shown.libdecorFrame != 0 {
		c.mapLibdecorFrame(shown)
	} else {
		shown.xdgSurface = wayland.GetXDGSurface(c.wmBase, shown.surface)
		wayland.Listen(shown.xdgSurface, makeWaylandTag(waylandXDGSurfaceTag, shown.id))
		shown.toplevel = wayland.GetToplevel(shown.xdgSurface)
		wayland.Listen(shown.toplevel, makeWaylandTag(waylandToplevelTag, shown.id))
		wayland.SetAppID(shown.toplevel, c.appID)
		wayland.SetTitle(shown.toplevel, shown.title)
		if c.toplevelIcon != 0 {
			wayland.SetToplevelIcon(c.iconManager, shown.toplevel, c.toplevelIcon)
		}
		if shown.fullscreen {
			wayland.SetFullscreen(shown.toplevel)
		}
		c.decorate(shown)
		wayland.Commit(shown.surface)
	}
	for deadline := time.Now().Add(waylandFirstConfigureTimeout); !shown.configured; {
		if time.Now().After(deadline) {
			return fmt.Errorf("host: the Wayland compositor sent no configure of a window in %v", waylandFirstConfigureTimeout)
		}
		if err := c.display.Roundtrip(); err != nil {
			return fmt.Errorf("host: %w", err)
		}
		c.decode()
	}
	c.activateWindow(index)
	c.constrain(index)
	return nil
}

// decorate asks the compositor to draw the decorations of the window w,
// whose toplevel was just made and has had nothing committed, where it
// offers xdg-decoration, as KWin and Sway do: the window asks for the
// server-side mode, and the mode the compositor grants comes with the
// window's next configure, which applies it. Where the compositor offers no
// xdg-decoration, as GNOME, weston and WSLg, libdecor makes the window's
// role and draws its decorations, and a window there that libdecor made no
// frame of, or one the compositor configures in the client-side mode, is
// bare.
func (c *waylandConnection) decorate(w *waylandWindow) {
	if c.decorationManager == 0 {
		return
	}
	w.decoration = wayland.GetToplevelDecoration(c.decorationManager, w.toplevel)
	wayland.Listen(w.decoration, makeWaylandTag(waylandDecorationTag, w.id))
	wayland.SetDecorationMode(w.decoration, wayland.DecorationModeServerSide)
}

// mapLibdecorFrame gives the window w its toplevel role through its libdecor frame,
// just made: with the app ID, its title and fullscreen where it is, and its
// content size, so that libdecor acknowledges a first configure leaving
// the size to the window at that size, and commits it with no buffer, then
// sets the icon on the toplevel libdecor made, from its next commit.
func (c *waylandConnection) mapLibdecorFrame(w *waylandWindow) {
	w.libdecorFrame.SetAppID(c.appID)
	w.libdecorFrame.SetTitle(w.title)
	if w.fullscreen {
		w.libdecorFrame.SetFullscreen()
	}
	w.libdecorFrame.Commit(int32(w.size.Width), int32(w.size.Height))
	w.libdecorFrame.Map()
	if toplevel := w.libdecorFrame.XDGToplevel(); c.toplevelIcon != 0 && toplevel != 0 {
		wayland.SetToplevelIcon(c.iconManager, toplevel, c.toplevelIcon)
	}
}

// makeToplevelIcon makes toplevelIcon of every size of icons, where the
// compositor offers xdg-toplevel-icon and wl_shm and there are icons: their
// pixels, premultiplied, in one shared memory file, a wl_buffer of each in
// a pool of it, added at scale 1. The file and the pool go once the buffers
// are made, which keep the memory. Where the file cannot be made, the
// toplevels keep the compositor's icon.
func (c *waylandConnection) makeToplevelIcon() {
	if c.iconManager == 0 || c.shm == 0 || len(c.icons) == 0 {
		return
	}
	size := 0
	for _, icon := range c.icons {
		size += 4 * len(icon.pixels)
	}
	fd, err := unix.MemfdCreate("cog-window-icon", unix.MFD_CLOEXEC)
	if err != nil {
		return
	}
	defer unix.Close(fd)
	if unix.Ftruncate(fd, int64(size)) != nil {
		return
	}
	memory, err := unix.Mmap(fd, 0, size, unix.PROT_READ|unix.PROT_WRITE, unix.MAP_SHARED)
	if err != nil {
		return
	}
	defer unix.Munmap(memory)
	pool := wayland.CreateShmPool(c.shm, fd, int32(size))
	c.toplevelIcon = wayland.CreateToplevelIcon(c.iconManager)
	offset := 0
	for _, icon := range c.icons {
		writePremultipliedARGB(memory[offset:], icon.pixels)
		buffer := wayland.CreateBuffer(pool, int32(offset), int32(icon.size), int32(icon.size), int32(4*icon.size), wayland.ShmFormatARGB8888)
		wayland.AddToplevelIconBuffer(c.toplevelIcon, buffer, 1)
		c.iconBuffers = append(c.iconBuffers, buffer)
		offset += 4 * len(icon.pixels)
	}
	wayland.DestroyShmPool(pool)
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
// its role, its xdg_surface, xdg_toplevel and their decoration, or its
// libdecor frame, while it is shown.
type waylandWindow struct {
	window     platform.Window
	id         uint32
	surface    wayland.Proxy
	xdgSurface wayland.Proxy
	toplevel   wayland.Proxy
	// decoration is its toplevel's zxdg_toplevel_decoration_v1, where the
	// compositor offers xdg-decoration.
	decoration wayland.Proxy
	// frame is its libdecor frame, which holds its role in place of
	// xdgSurface and toplevel, where libdecor runs.
	libdecorFrame wayland.LibdecorFrame
	// configured is whether its role's first configure was acknowledged.
	configured bool
	// title and fullscreen are what its toplevel was given, or is given at
	// the window's next show while it is hidden.
	title      string
	fullscreen bool
	// activationToken is the xdg_activation_token_v1 asked as it was last
	// shown, until the compositor gives its string.
	activationToken wayland.Proxy
	// viewport and fractional are its surface's wp_viewport and
	// wp_fractional_scale_v1, where the compositor offers them.
	viewport, fractional wayland.Proxy
	// size is its size in window space, and floating the size it takes out
	// of fullscreen and of a maximized or tiled state: the size asked of it
	// last, or the user's last resize of it.
	size, floating platform.Size
	// configuring is its toplevel's last configure, which its xdg_surface's
	// next applies, and applied the configure its role applied last.
	configuring, applied waylandConfigure
	// fractionalScale is the scale the compositor prefers for it in 120ths,
	// and bufferScale the buffer scale it prefers, each 0 until it tells one;
	// outputs are the names of the outputs its surface entered and has not
	// left, the last entered last.
	fractionalScale uint32
	bufferScale     int32
	outputs         []uint32
	// reported are its sizes as last reported, a zero scale until its open
	// is.
	reported waylandSizes
	// idleInhibitor is its surface's zwp_idle_inhibitor_v1, made while the
	// device is kept awake where the compositor offers idle-inhibit.
	idleInhibitor wayland.Proxy
	// cursor is the cursor asked of it; constraint is the pointer's
	// constraint to it, made for the mode constrained while it is shown and
	// its cursor's mode asks one, and held the mode the compositor holds in
	// force, as the constraint's events tell.
	cursor      platform.CursorRequest
	constraint  wayland.Proxy
	constrained platform.CursorMode
	held        platform.CursorMode
}

// keepAwake keeps the device awake, where keptAwake is true, or lets it
// sleep, unless it does already: it inhibits the session's screensaver or releases it, and gives
// every window open an idle inhibitor or destroys it.
func (c *waylandConnection) keepAwake(keptAwake bool) {
	if keptAwake == c.screenSaver.keptAwake {
		return
	}
	c.screenSaver.keepAwake(keptAwake)
	for index := range c.windows {
		if keptAwake {
			c.inhibitIdle(&c.windows[index])
		} else {
			c.windows[index].releaseIdleInhibitor()
		}
	}
}

// inhibitIdle gives window's surface an idle inhibitor, where the device is
// kept awake, the compositor offers idle-inhibit and the window has none.
func (c *waylandConnection) inhibitIdle(window *waylandWindow) {
	if c.screenSaver.keptAwake && c.idleInhibitManager != 0 && window.idleInhibitor == 0 {
		window.idleInhibitor = wayland.CreateIdleInhibitor(c.idleInhibitManager, window.surface)
	}
}

// destroy destroys the window's objects, its constraint's and its role's
// first and its surface's last.
func (w *waylandWindow) destroy() {
	w.releaseConstraint()
	w.destroyRole()
	w.releaseIdleInhibitor()
	if w.fractional != 0 {
		wayland.DestroyFractionalScale(w.fractional)
	}
	if w.viewport != 0 {
		wayland.DestroyViewport(w.viewport)
	}
	wayland.DestroySurface(w.surface)
}

// releaseIdleInhibitor destroys the window's idle inhibitor, if it has one,
// which lets the screen idle again.
func (w *waylandWindow) releaseIdleInhibitor() {
	if w.idleInhibitor != 0 {
		wayland.DestroyIdleInhibitor(w.idleInhibitor)
		w.idleInhibitor = 0
	}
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
