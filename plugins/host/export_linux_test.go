//go:build !android && (amd64 || arm64)

package host

import (
	"encoding/binary"
	"errors"
	"os"
	"slices"
	"time"
	"unsafe"

	"github.com/dvoyni/cog/plugins/host/internal/wayland"
	"github.com/dvoyni/cog/plugins/host/internal/x11"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"golang.org/x/sys/unix"
)

// PickLinuxWindowSystem answers the window system the start order picks in
// this session, unforced, as a plugin's Init would.
func PickLinuxWindowSystem() (platform.WindowSystem, error) {
	return startOrder(probeSession(), LinuxWindowSystemAuto)
}

// WaylandSendsKeymap answers whether the compositor at WAYLAND_DISPLAY sends
// the keymap the keys are labelled by as the plugin connects, its seat's
// keyboard's: weston's headless backend offers no seat, and headless
// Mutter's has no keyboard.
func WaylandSendsKeymap() bool {
	var c waylandConnection
	if c.connect() != nil {
		return false
	}
	defer c.disconnect()
	return c.keyboard.keymap != nil
}

// RequestWaylandClose feeds p's dispatcher xdg_toplevel.close for window, as
// libwayland calls it as the compositor sends the close, or where libdecor
// holds window's role, feeds libdecor's close callback, as libdecor calls it
// then, and answers whether window is open in p. It allocates nothing.
func RequestWaylandClose(p *Plugin, window platform.Window) bool {
	connection := &p.native.wayland
	index := connection.findWindow(window)
	if index < 0 {
		return false
	}
	opened := &connection.windows[index]
	if opened.libdecorFrame != 0 {
		wayland.BufferLibdecorFrameClose(uintptr(opened.libdecorFrame), makeWaylandTag(waylandLibdecorFrameTag, opened.id))
		return true
	}
	wayland.Dispatch(makeWaylandTag(waylandToplevelTag, opened.id), uintptr(opened.toplevel), wayland.ToplevelClose, wayland.ToplevelInterface.Event(wayland.ToplevelClose), 0)
	return true
}

// RequestX11Close sends window WM_DELETE_WINDOW over p's connection, as a
// window manager sends it at the close button, sent to the window with no
// event mask, which the server delivers to the client that made it, p, and
// waits one round trip, by which p has read it. It answers whether window
// is open in p, and why the round trip failed.
func RequestX11Close(p *Plugin, window platform.Window) (bool, error) {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return false, nil
	}
	id := connection.windows[index].id
	message := x11.ClientMessage{Window: id, Type: connection.atoms[x11AtomWMProtocols]}
	message.Data[0] = uint32(connection.atoms[x11AtomWMDeleteWindow])
	if err := connection.conn.SendClientMessage(id, 0, message); err != nil {
		return true, err
	}
	return true, connection.conn.Roundtrip()
}

// madeKeyboardEvent holds the arguments of the wl_keyboard event the driver
// makes last, and the empty wl_array of the keys held its enter carries,
// both made once, so that making one allocates nothing.
var madeKeyboardEvent struct {
	arguments [5]uint64
	noKeys    struct{ size, alloc, data uintptr }
}

// dispatchKeyboardEvent feeds p's dispatcher the wl_keyboard event opcode
// with arguments, as libwayland calls it as the compositor sends it to the
// keyboard: no client can make the compositor send it, and weston's
// headless backend has no seat.
func dispatchKeyboardEvent(p *Plugin, opcode uint32, arguments ...uint64) {
	copy(madeKeyboardEvent.arguments[:], arguments)
	wayland.Dispatch(waylandKeyboardTag, uintptr(p.native.wayland.keyboard.proxy), uintptr(opcode),
		wayland.KeyboardInterface.Event(opcode), uintptr(unsafe.Pointer(&madeKeyboardEvent.arguments)))
}

// MakeWaylandFocus feeds p's dispatcher wl_keyboard.enter of window's
// surface, or its leave where focused is false, and answers whether window
// is open in p. It allocates nothing.
func MakeWaylandFocus(p *Plugin, window platform.Window, focused bool) bool {
	connection := &p.native.wayland
	index := connection.findWindow(window)
	if index < 0 {
		return false
	}
	surface := uint64(connection.windows[index].surface)
	if focused {
		dispatchKeyboardEvent(p, wayland.KeyboardEnter, 0, surface, uint64(uintptr(unsafe.Pointer(&madeKeyboardEvent.noKeys))))
	} else {
		dispatchKeyboardEvent(p, wayland.KeyboardLeave, 0, surface)
	}
	return true
}

// MakeWaylandKey feeds p's dispatcher what the compositor sends as key goes
// down in window, or up, with modifiers in force: the keyboard's enter of
// window first where the focus is elsewhere, the keyboard's repeats turned
// off where they are on, the modifiers, and the key, marked repeated where
// repeat is true, as a wl_keyboard at version 10 marks the repeats the
// compositor counts. It answers whether window is open in p, and allocates
// nothing.
func MakeWaylandKey(p *Plugin, window platform.Window, key input.Key, modifiers input.Modifiers, pressed, repeat bool) bool {
	keyboard := &p.native.wayland.keyboard
	if keyboard.window != window || !keyboard.focused {
		if !MakeWaylandFocus(p, window, true) {
			return false
		}
	}
	if keyboard.repeat.rate != 0 {
		dispatchKeyboardEvent(p, wayland.KeyboardRepeatInfo, 0, 0)
	}
	var depressed, locked uint64
	for _, pair := range [...]struct {
		modifier input.Modifiers
		locks    bool
		mask     uint32
	}{
		{input.ModifierShift, false, xkbShift},
		{input.ModifierControl, false, xkbControl},
		{input.ModifierAlt, false, xkbMod1},
		{input.ModifierSuper, false, xkbMod4},
		{input.ModifierCapsLock, true, xkbLock},
		{input.ModifierNumLock, true, xkbMod2},
	} {
		switch {
		case modifiers&pair.modifier == 0:
		case pair.locks:
			locked |= uint64(pair.mask)
		default:
			depressed |= uint64(pair.mask)
		}
	}
	dispatchKeyboardEvent(p, wayland.KeyboardModifiers, 0, depressed, 0, locked, uint64(keyboard.layout))
	state := uint64(wayland.KeyReleased)
	switch {
	case repeat:
		state = wayland.KeyRepeated
	case pressed:
		state = wayland.KeyPressed
	}
	dispatchKeyboardEvent(p, wayland.KeyboardKey, 0, 0, uint64(keyEvdevCodes[key]), state)
	return true
}

// MakeWaylandKeymap feeds p's dispatcher wl_keyboard.keymap of text, a
// keymap the compositor could send, through a memfd as it sends one.
func MakeWaylandKeymap(p *Plugin, text []byte) error {
	fd, err := unix.MemfdCreate("keymap", unix.MFD_CLOEXEC)
	if err != nil {
		return err
	}
	if _, err := unix.Write(fd, append(slices.Clone(text), 0)); err != nil {
		unix.Close(fd)
		return err
	}
	dispatchKeyboardEvent(p, wayland.KeyboardKeymap, wayland.KeymapFormatXKBV1, uint64(fd), uint64(len(text)+1))
	return nil
}

// MakeWaylandLayout feeds p's dispatcher wl_keyboard.modifiers switching
// the keymap's layout to layout, the modifiers kept as they are, as the
// compositor sends a switch between the layouts of its keymap.
func MakeWaylandLayout(p *Plugin, layout uint32) {
	keyboard := &p.native.wayland.keyboard
	dispatchKeyboardEvent(p, wayland.KeyboardModifiers, 0, uint64(keyboard.effective&^keyboard.locked), 0, uint64(keyboard.locked), uint64(layout))
}

// WaylandTitle answers the title p gave window's toplevel, or gives it at its
// next show where window is hidden, and whether window is open in p: no
// client can read a toplevel's title back from the compositor.
func WaylandTitle(p *Plugin, window platform.Window) (string, bool) {
	connection := &p.native.wayland
	index := connection.findWindow(window)
	if index < 0 {
		return "", false
	}
	return connection.windows[index].title, true
}

// WaylandShown answers whether window has its toplevel role in p, its own
// or libdecor's, which a shown window has and a hidden one lacks, and
// whether window is open in p.
func WaylandShown(p *Plugin, window platform.Window) (shown, open bool) {
	connection := &p.native.wayland
	index := connection.findWindow(window)
	if index < 0 {
		return false, false
	}
	return connection.windows[index].toplevel != 0 || connection.windows[index].libdecorFrame != 0, true
}

// ErrNoX11WindowManager is what MinimizeX11 answers where no window manager
// runs on the X server, so that nothing minimizes a window or restores it.
var ErrNoX11WindowManager = errors.New("no window manager runs on the X server")

// The atoms the driver uses that the plugin interns none of, interned as
// the driver first needs them, by index in x11DriverAtoms.
const (
	x11DriverAtomWMChangeState = iota
	x11DriverAtomNetSupportingWMCheck
	x11DriverAtomNetRequestFrameExtents
	x11DriverAtomNetFrameExtents
	x11DriverAtomCount
)

// x11DriverAtoms are the driver's atoms, interned once for the test
// process, which talks to one X server, and x11WindowManager whether a
// window manager runs on it, once x11DriverAtomsInterned.
var (
	x11DriverAtoms         [x11DriverAtomCount]x11.Atom
	x11DriverAtomsInterned bool
	x11WindowManager       bool
)

// The core request the driver makes that the plugin does not, and what its
// reply tells of a window unmapped and of one the server shows.
const (
	opcodeGetWindowAttributes = 3
	mapStateUnmapped          = 0
	mapStateViewable          = 2
)

// ReadX11Title answers window's title as the server holds it for the window
// manager to show, its _NET_WM_NAME, after a round trip of p's connection,
// and whether window is open in p.
func ReadX11Title(p *Plugin, window platform.Window) (string, bool, error) {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return "", false, nil
	}
	value, err := readX11Property(connection.conn, connection.windows[index].id, connection.atoms[x11AtomNetWMName])
	return string(value), true, err
}

// ReadX11Shown answers whether window is mapped on the server, after a
// round trip of p's connection, and whether window is open in p. Where a
// window manager runs it maps the window as the plugin's request reaches
// it, after p's round trip, so a window found unmapped is read again for up
// to 250ms.
func ReadX11Shown(p *Plugin, window platform.Window) (bool, bool, error) {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return false, false, nil
	}
	if err := checkX11WindowManager(connection.conn); err != nil {
		return false, true, err
	}
	id := connection.windows[index].id
	for deadline := time.Now().Add(250 * time.Millisecond); ; time.Sleep(5 * time.Millisecond) {
		mapState, err := readX11MapState(connection.conn, id)
		if err != nil {
			return false, true, err
		}
		shown := mapState != mapStateUnmapped
		if shown || !x11WindowManager || time.Now().After(deadline) {
			return shown, true, nil
		}
	}
}

// readX11MapState answers the map state the server gives window, after a
// round trip of conn, and the error the server answered the request with.
func readX11MapState(conn *x11.Conn, window uint32) (byte, error) {
	var mapState byte
	var failed error
	conn.Begin(opcodeGetWindowAttributes, 0).Uint32(window)
	if _, err := conn.Call(func(_ uint64, reply []byte) {
		if reply[0] == x11.KindError {
			failed = x11.ErrorOf(reply)
			return
		}
		mapState = reply[26]
	}, 0); err != nil {
		return 0, err
	}
	if err := conn.Sync(); err != nil {
		return 0, err
	}
	return mapState, failed
}

// MinimizeX11 has the window manager minimize window, or restore it where
// minimized is false, as a user does: a minimize is ICCCM's WM_CHANGE_STATE
// to IconicState, sent to the root as a client's minimize button sends it,
// and a restore _NET_ACTIVE_WINDOW from a pager, as a taskbar's click sends
// it. A window hidden is shown minimized. It waits one round trip of p's
// connection, and answers whether window is open in p, and
// ErrNoX11WindowManager where none runs. Once a first
// call has interned the atoms it needs, it allocates nothing.
func MinimizeX11(p *Plugin, window platform.Window, minimized bool) (bool, error) {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return false, nil
	}
	if err := checkX11WindowManager(connection.conn); err != nil {
		return true, err
	}
	if !x11WindowManager {
		return true, ErrNoX11WindowManager
	}
	id := connection.windows[index].id
	message := x11.ClientMessage{Window: id, Type: x11DriverAtoms[x11DriverAtomWMChangeState], Data: [5]uint32{x11IconicState}}
	if minimized {
		// A window manager minimizes only a window it manages, mapped: one
		// hidden is mapped first, as Windows' SW_MINIMIZE shows a hidden
		// window minimized. Mapping a window mapped does nothing.
		if err := connection.conn.MapWindow(id); err != nil {
			return true, err
		}
	} else {
		message = x11.ClientMessage{Window: id, Type: connection.atoms[x11AtomNetActiveWindow], Data: [5]uint32{x11SourcePager}}
	}
	if err := connection.conn.SendClientMessage(connection.conn.Setup().Screen.Root, x11.EventMaskSubstructureNotify|x11.EventMaskSubstructureRedirect, message); err != nil {
		return true, err
	}
	return true, connection.conn.Roundtrip()
}

// x11SourcePager is the source a _NET_ACTIVE_WINDOW names for a pager or a
// taskbar, as a user's click there sends it.
const x11SourcePager = 2

// SettleX11WindowManager waits until the window manager running on the X
// server DISPLAY names, where one does, has handled every event the server
// sent it before: it asks the frame extents of a window of its own with
// _NET_REQUEST_FRAME_EXTENTS, and waits for the window manager to write
// them, which it does in the order of its events. A new connection is given
// the XIDs of one just closed, so that a window manager behind on the
// closed connection's windows would take the new one's for them. It
// answers why it could not, and where the window manager answered nothing
// in 2s.
func SettleX11WindowManager() error {
	conn, err := x11.Dial(os.Getenv("DISPLAY"))
	if err != nil {
		return err
	}
	defer conn.Close()
	if err := checkX11WindowManager(conn); err != nil || !x11WindowManager {
		return err
	}
	settled := false
	conn.SetEventHandler(func(packet []byte) {
		settled = settled || x11.EventCode(packet) == x11.KindPropertyNotify && x11.PropertyNotifyOf(packet).Atom == x11DriverAtoms[x11DriverAtomNetFrameExtents]
	})
	window, err := conn.NewID()
	if err != nil {
		return err
	}
	root := conn.Setup().Screen.Root
	if err := conn.CreateWindow(window, root, 1, 1, x11.EventMaskPropertyChange); err != nil {
		return err
	}
	request := x11.ClientMessage{Window: window, Type: x11DriverAtoms[x11DriverAtomNetRequestFrameExtents]}
	if err := conn.SendClientMessage(root, x11.EventMaskSubstructureNotify|x11.EventMaskSubstructureRedirect, request); err != nil {
		return err
	}
	for deadline := time.Now().Add(2 * time.Second); !settled; time.Sleep(time.Millisecond) {
		if err := conn.Poll(); err != nil {
			return err
		}
		if time.Now().After(deadline) {
			return errors.New("the window manager wrote no _NET_FRAME_EXTENTS asked in 2s")
		}
	}
	return nil
}

// checkX11WindowManager interns the driver's atoms over conn and reads
// whether a window manager runs, as EWMH tells it: the root's
// _NET_SUPPORTING_WM_CHECK names a window whose own names itself. It does
// so once for the test process.
func checkX11WindowManager(conn *x11.Conn) error {
	if x11DriverAtomsInterned {
		return nil
	}
	if err := conn.InternAtoms([]string{
		x11DriverAtomWMChangeState:          "WM_CHANGE_STATE",
		x11DriverAtomNetSupportingWMCheck:   "_NET_SUPPORTING_WM_CHECK",
		x11DriverAtomNetRequestFrameExtents: "_NET_REQUEST_FRAME_EXTENTS",
		x11DriverAtomNetFrameExtents:        "_NET_FRAME_EXTENTS",
	}, x11DriverAtoms[:]); err != nil {
		return err
	}
	check := x11DriverAtoms[x11DriverAtomNetSupportingWMCheck]
	named, err := readX11Property(conn, conn.Setup().Screen.Root, check)
	if err != nil {
		return err
	}
	if len(named) == 4 {
		supporting := binary.LittleEndian.Uint32(named)
		// A window manager gone leaves the root's property naming a
		// window destroyed, which the read fails on.
		self, err := readX11Property(conn, supporting, check)
		x11WindowManager = err == nil && len(self) == 4 && binary.LittleEndian.Uint32(self) == supporting
	}
	x11DriverAtomsInterned = true
	return nil
}

// readX11Property answers window's property as conn reads it, waiting for
// the reply, or why it could not.
func readX11Property(conn *x11.Conn, window uint32, property x11.Atom) ([]byte, error) {
	var value []byte
	var failed error
	if err := conn.GetProperty(window, property, 1024, func(_ uint64, reply []byte) {
		if reply[0] == x11.KindError {
			failed = x11.ErrorOf(reply)
			return
		}
		_, _, read := x11.PropertyValue(reply)
		value = slices.Clone(read)
	}, 0); err != nil {
		return nil, err
	}
	if err := conn.Sync(); err != nil {
		return nil, err
	}
	return value, failed
}

// MakeX11Key sends window, open in p, the KeyPress of key, or its
// KeyRelease where pressed is false, at time, as the server sends it with
// modifiers in force after it, over p's connection to the window with no
// event mask, which the server delivers to p, and waits one round trip, by
// which p has read it. Its state is the server's before the event: key's own
// modifiers, its modifier map's, are off before its press and on before its
// release, but for a lock key's, and the group in force is in it. It
// answers whether window is open in p, whether the key could be made, which
// it cannot for a key with no evdev code or a modifier the server's keymap
// gives no real modifier, and why the round trip failed. The pointer's
// events the driver makes after it carry modifiers, as the server's do. It
// allocates nothing.
func MakeX11Key(p *Plugin, window platform.Window, key input.Key, modifiers input.Modifiers, pressed bool, time uint32) (open, made bool, err error) {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return false, false, nil
	}
	if key >= input.KeyMouseLeft || keyEvdevCodes[key] == 0 {
		return true, false, nil
	}
	keyboard := &connection.keyboard
	keycode := keyEvdevCodes[key] + 8
	var state uint32
	for _, m := range keyboard.modifierMasks() {
		if modifiers&m.modifier == 0 {
			continue
		}
		if m.mask == 0 {
			return true, false, nil
		}
		state |= m.mask
	}
	followMadeX11Pointer(p)
	madeX11Pointer.modifiers = state
	if own := keyboard.keymap.ModifierMap(uint32(keycode)); own != 0 && !keyboard.isLockKey(keycode) {
		if pressed {
			state &^= own
		} else {
			state |= own
		}
	}
	kind := uint8(x11.KindKeyRelease)
	if pressed {
		kind = x11.KindKeyPress
	}
	id := connection.windows[index].id
	event := x11.KeyEvent{Keycode: keycode, Time: time, Window: id, State: uint16(state) | uint16(keyboard.group)<<13}
	if err := connection.conn.SendKeyEvent(id, 0, kind, event); err != nil {
		return true, true, err
	}
	return true, true, connection.conn.Roundtrip()
}

// MakeX11Focus sends window, open in p, the FocusIn of its gain of the
// keyboard's focus, or the FocusOut of its loss where focused is false, as
// the server sends them as the focus moves between it and a window of
// another client's, over p's connection to the window with no event mask,
// which the server delivers to p, and waits one round trip, by which p has
// read it. It answers whether window is open in p, and why the round trip
// failed. It allocates nothing.
func MakeX11Focus(p *Plugin, window platform.Window, focused bool) (bool, error) {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return false, nil
	}
	id := connection.windows[index].id
	kind := uint8(x11.KindFocusOut)
	if focused {
		kind = x11.KindFocusIn
	}
	if err := connection.conn.SendFocusChange(id, 0, kind, x11.FocusChange{Window: id, Detail: x11.FocusDetailNonlinear, Mode: x11.FocusModeNormal}); err != nil {
		return true, err
	}
	return true, connection.conn.Roundtrip()
}

// OwnXServerVariable names the environment variable set in a test process
// that runs on an X server of its own, whose layout its tests may switch.
const OwnXServerVariable = ownXServerVariable

// LockX11Group locks group over p's connection, as a layout switch the user
// makes does, and waits one round trip, by which p has read the server's
// XKBStateNotify of it.
func LockX11Group(p *Plugin, group uint8) error {
	connection := &p.native.x11
	if err := connection.conn.LockKeyboardGroup(group); err != nil {
		return err
	}
	return connection.conn.Roundtrip()
}

// X11KeptAwake answers whether p keeps the device awake over its connection
// to the X server, the server's screensaver suspended with
// MIT-SCREEN-SAVER, which no client can read back, false where p holds no
// connection; and whether p can suspend it, which it cannot where the server
// lacks MIT-SCREEN-SAVER at 1.1.
func X11KeptAwake(p *Plugin) (keptAwake, suspendable bool) {
	connection := &p.native.x11
	if connection.conn == nil {
		return false, true
	}
	return connection.screenSaver.keptAwake, connection.conn.CanSuspendScreenSaver()
}

// WaylandKeptAwake answers whether p keeps the device awake through
// idle-inhibit, an idle inhibitor on the surface of every window open, and
// at least one open, which no client can read back from the compositor,
// false where p holds no connection; and whether the compositor offers
// idle-inhibit, without which p makes no inhibitor.
func WaylandKeptAwake(p *Plugin) (keptAwake, offered bool) {
	connection := &p.native.wayland
	if connection.display == 0 {
		return false, true
	}
	if connection.idleInhibitManager == 0 {
		return false, false
	}
	uninhibited := slices.ContainsFunc(connection.windows, func(window waylandWindow) bool { return window.idleInhibitor == 0 })
	return len(connection.windows) > 0 && !uninhibited, true
}
