//go:build amd64 || arm64

package platformnative

import (
	"slices"
	"unsafe"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
	"golang.org/x/sys/unix"
)

// PickLinuxWindowSystem answers the window system the start order picks in
// this session, unforced, as a plugin's Init would.
func PickLinuxWindowSystem() (platform.WindowSystem, error) {
	return startOrder(probeSession(), LinuxWindowSystemAuto)
}

// WaylandOffersSeat answers whether the compositor at WAYLAND_DISPLAY offers
// a wl_seat, whose keyboard sends the keymap the keys are labelled by:
// weston's headless backend offers none.
func WaylandOffersSeat() bool {
	return slices.Contains(probeSession().globals, "wl_seat")
}

// RequestWaylandClose feeds p's dispatcher xdg_toplevel.close for window, as
// libwayland calls it as the compositor sends the close, and answers whether
// window is open in p. It allocates nothing.
func RequestWaylandClose(p *Plugin, window platform.Window) bool {
	connection := &p.native.wayland
	index := connection.findWindow(window)
	if index < 0 {
		return false
	}
	opened := &connection.windows[index]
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

// WaylandShown answers whether window has its toplevel role in p, which a
// shown window has and a hidden one lacks, and whether window is open in p.
func WaylandShown(p *Plugin, window platform.Window) (shown, open bool) {
	connection := &p.native.wayland
	index := connection.findWindow(window)
	if index < 0 {
		return false, false
	}
	return connection.windows[index].toplevel != 0, true
}
