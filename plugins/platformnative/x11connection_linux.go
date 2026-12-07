//go:build amd64 || arm64

package platformnative

import (
	"errors"
	"fmt"
	"os"
	"slices"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// x11EventMask is the events each window selects as it is made: its
// structure's, whose DestroyNotify tells its XID free to give again, and its
// keys'.
const x11EventMask = x11.EventMaskStructureNotify |
	x11.EventMaskKeyPress | x11.EventMaskKeyRelease

// The atoms the plugin interns as it connects, each its index in
// x11Connection.atoms and its name in x11AtomNames.
const (
	x11AtomWMProtocols = iota
	x11AtomWMDeleteWindow
	x11AtomNetWMPing
	x11AtomNetWMPID
	x11AtomCount
)

// x11AtomNames are the names of the atoms the plugin interns, by index.
var x11AtomNames = []string{
	x11AtomWMProtocols:    "WM_PROTOCOLS",
	x11AtomWMDeleteWindow: "WM_DELETE_WINDOW",
	x11AtomNetWMPing:      "_NET_WM_PING",
	x11AtomNetWMPID:       "_NET_WM_PID",
}

// errX11NotConnected is what opening a window answers while the plugin holds
// no connection to the X server: its start failed, or the connection broke.
var errX11NotConnected = errors.New("platformnative: not connected to the X server")

// x11Connection is the plugin's connection to the X server, which its window
// system and input source share: the Go connection every request and event
// goes through, the process's Xlib Display* for the surfaces, the atoms
// interned, the windows open, the keyboard, and what the event handler
// buffered and the changes decoded that no Pump or AppendChanges has
// reported yet. It is used on the main thread alone.
type x11Connection struct {
	conn *x11.Conn
	// display is the Xlib Display* each window's native handle carries.
	display uintptr
	atoms   [x11AtomCount]x11.Atom
	// windows are the windows open, in the order they opened, found by
	// scanning, since a game has few.
	windows []x11Window
	// events are the packets the event handler buffered since the last
	// decode, one after another.
	events []byte
	// changes are the window changes decoded since the last Pump took them.
	changes []platform.WindowChange
	// keyboard is what the connection keeps of the keyboard
	// (x11keys_linux.go).
	keyboard x11Keyboard
	// inputChanges are the input changes decoded since the last
	// AppendChanges took them, and inputCollected whether one has: until
	// then a Pump drops them, as input keeps nothing from before its first
	// run.
	inputChanges   []input.Change
	inputCollected bool
}

// x11Window is one window open over the connection, its XID.
type x11Window struct {
	window platform.Window
	id     uint32
}

// connect connects to the X server DISPLAY names, interns the atoms, sets
// the keyboard up and opens the Xlib Display*, on the main thread. It
// answers why it could not, holding no connection then.
func (c *x11Connection) connect() error {
	conn, err := x11.Dial(os.Getenv("DISPLAY"))
	if err != nil {
		return fmt.Errorf("platformnative: %w", err)
	}
	if err := conn.InternAtoms(x11AtomNames, c.atoms[:]); err != nil {
		conn.Close()
		return fmt.Errorf("platformnative: %w", err)
	}
	c.conn = conn
	if err := c.startKeyboard(); err != nil {
		conn.Close()
		c.conn = nil
		return fmt.Errorf("platformnative: %w", err)
	}
	display, err := x11.XlibDisplay()
	if err != nil {
		conn.Close()
		c.conn = nil
		return fmt.Errorf("platformnative: %w", err)
	}
	conn.SetEventHandler(c.receive)
	c.display = display
	return nil
}

// disconnect destroys every window left open and closes the connection, on
// the main thread. The Xlib Display* stays open for the process.
func (c *x11Connection) disconnect() {
	if c.conn != nil {
		for _, open := range c.windows {
			_ = c.conn.DestroyWindow(open.id)
		}
		c.conn.Close()
	}
	*c = x11Connection{}
}

// receive is the connection's event handler: it buffers packet, an event or
// the error of a request with no reply, for decode, as Poll or a Roundtrip
// reads it.
func (c *x11Connection) receive(packet []byte) { c.events = append(c.events, packet...) }

// read writes the requests buffered, reads what the server sent without
// waiting and decodes it. Where the connection broke, it reports every
// window closed and disconnects, keeping the input changes decoded for
// AppendChanges.
func (c *x11Connection) read() {
	err := c.conn.Poll()
	c.decode()
	if err == nil {
		return
	}
	changes, inputChanges, inputCollected := c.changes, c.inputChanges, c.inputCollected
	for _, closed := range c.windows {
		changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeClosed, Window: closed.window})
	}
	c.disconnect()
	c.changes, c.inputChanges, c.inputCollected = changes, inputChanges, inputCollected
}

// decode handles every packet the event handler buffered, in order, adding
// the window changes they make to changes and the input changes to
// inputChanges, then asks for the keymap again where they changed it. An
// event of a window closed since is dropped, and so is an error, which no
// request the plugin sends without a reply makes but of a window another
// client destroyed. The one reply buffered is the keymap asked for again.
func (c *x11Connection) decode() {
	for events := c.events; len(events) > 0; {
		size := x11.PacketSize(events)
		packet := events[:size]
		events = events[size:]
		switch x11.EventCode(packet) {
		case x11.KindClientMessage:
			c.receiveClientMessage(x11.ClientMessageOf(packet))
		case x11.KindDestroyNotify:
			c.receiveDestroyed(x11.DestroyNotifyWindow(packet))
		case x11.KindKeyPress, x11.KindKeyRelease:
			c.receiveKey(packet, events)
		case x11.KindReply:
			c.readKeymap(packet)
		default:
			if c.conn.IsXKBEvent(packet) {
				c.receiveKeyboardChange(packet)
			}
		}
	}
	c.events = c.events[:0]
	c.askKeymapAgain()
}

// receiveClientMessage handles message, a ClientMessage sent to a window: a
// window manager's WM_DELETE_WINDOW, the user's close, as its close
// request, and its _NET_WM_PING, answered at once, so that the window
// manager does not take the game for frozen.
func (c *x11Connection) receiveClientMessage(message x11.ClientMessage) {
	if message.Type != c.atoms[x11AtomWMProtocols] {
		return
	}
	switch x11.Atom(message.Data[0]) {
	case c.atoms[x11AtomWMDeleteWindow]:
		if index := c.findWindowByID(message.Window); index >= 0 {
			c.changes = append(c.changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: c.windows[index].window})
		}
	case c.atoms[x11AtomNetWMPing]:
		// EWMH's answer: the message back to the root, naming the root.
		// It is written at the next Poll; a send failing on a broken
		// connection, the next Poll reports.
		root := c.conn.Setup().Screen.Root
		message.Window = root
		_ = c.conn.SendClientMessage(root, x11.EventMaskSubstructureNotify|x11.EventMaskSubstructureRedirect, message)
	}
}

// receiveDestroyed handles window's DestroyNotify, the last event of it: its
// XID is free to give again, and a window of the game's another client
// destroyed is reported closed.
func (c *x11Connection) receiveDestroyed(window uint32) {
	if index := c.findWindowByID(window); index >= 0 {
		c.changes = append(c.changes, platform.WindowChange{Kind: platform.WindowChangeClosed, Window: c.windows[index].window})
		c.windows = slices.Delete(c.windows, index, index+1)
	}
	c.conn.FreeID(window)
}

// openWindow makes window as entry asks, at entry's size, 800x600 where it
// has no width or height, and maps it unless entry hides it, then waits one
// round trip, so that the window exists for the Xlib Display* its surface
// is made over, and adds it open to changes, at scale 1, with the Display*
// and its XID as its native handle. It answers why it could not.
func (c *x11Connection) openWindow(window platform.Window, entry platform.WindowEntry) error {
	if c.conn == nil {
		return errX11NotConnected
	}
	size := openedSize(entry)
	id, err := c.conn.NewID()
	if err != nil {
		return fmt.Errorf("platformnative: opening a window: %w", err)
	}
	if err := c.conn.CreateWindow(id, c.conn.Setup().Screen.Root, uint16(size.Width), uint16(size.Height), x11EventMask); err != nil {
		c.conn.FreeID(id)
		return fmt.Errorf("platformnative: opening a window: %w", err)
	}
	// What follows fails only where the connection has, which the round
	// trip answers.
	_ = c.conn.ChangeProperty(id, c.atoms[x11AtomWMProtocols], x11.AtomAtom, []uint32{uint32(c.atoms[x11AtomWMDeleteWindow]), uint32(c.atoms[x11AtomNetWMPing])})
	_ = c.conn.ChangeProperty(id, c.atoms[x11AtomNetWMPID], x11.AtomCardinal, []uint32{uint32(os.Getpid())})
	if !entry.Hidden {
		_ = c.conn.MapWindow(id)
	}
	if err := c.conn.Roundtrip(); err != nil {
		return fmt.Errorf("platformnative: opening a window: %w", err)
	}
	c.windows = append(c.windows, x11Window{window: window, id: id})
	c.changes = append(c.changes, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            size,
		FramebufferSize: size,
		Scale:           1,
		Native:          platform.NativeHandle{System: platform.WindowSystemX11, Display: c.display, Window: uintptr(id)},
	})
	return nil
}

// closeWindow destroys window, and drops the changes it had yet to report.
// It answers whether window was open.
func (c *x11Connection) closeWindow(window platform.Window) bool {
	index := c.findWindow(window)
	if index < 0 {
		return false
	}
	_ = c.conn.DestroyWindow(c.windows[index].id)
	c.windows = slices.Delete(c.windows, index, index+1)
	c.changes = slices.DeleteFunc(c.changes, func(change platform.WindowChange) bool { return change.Window == window })
	return true
}

// findWindow answers the index of window in windows, or -1.
func (c *x11Connection) findWindow(window platform.Window) int {
	return slices.IndexFunc(c.windows, func(open x11Window) bool { return open.window == window })
}

// findWindowByID answers the index in windows of the window whose XID is
// id, or -1.
func (c *x11Connection) findWindowByID(id uint32) int {
	return slices.IndexFunc(c.windows, func(open x11Window) bool { return open.id == id })
}
