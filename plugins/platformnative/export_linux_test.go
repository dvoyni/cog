//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// PickLinuxWindowSystem answers the window system the start order picks in
// this session, unforced, as a plugin's Init would.
func PickLinuxWindowSystem() (platform.WindowSystem, error) {
	return startOrder(probeSession(), LinuxWindowSystemAuto)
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

// MakeX11Key sends window, open in p, the KeyPress of key, or its
// KeyRelease where pressed is false, at time, as the server sends it with
// modifiers in force after it, over p's connection to the window with no
// event mask, which the server delivers to p, and waits one round trip, by
// which p has read it. Its state is the server's before the event: key's own
// modifiers, its modifier map's, are off before its press and on before its
// release, but for a lock key's, and the group in force is in it. It
// answers whether window is open in p, whether the key could be made, which
// it cannot for a key with no evdev code or a modifier the server's keymap
// gives no real modifier, and why the round trip failed. It allocates
// nothing.
func MakeX11Key(p *Plugin, window platform.Window, key input.Key, modifiers input.Modifiers, pressed bool, time uint32) (open, made bool, err error) {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return false, false, nil
	}
	if key >= input.KeyMouseLeft || evdevCodes[key] == 0 {
		return true, false, nil
	}
	keyboard := &connection.keyboard
	keycode := evdevCodes[key] + 8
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
