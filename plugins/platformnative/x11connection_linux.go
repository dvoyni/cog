//go:build amd64 || arm64

package platformnative

import (
	"encoding/binary"
	"errors"
	"fmt"
	"math"
	"os"
	"slices"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// x11EventMask is the events each window selects as it is made: its
// structure's, whose DestroyNotify tells its XID free to give again, and its
// properties' changes, whose notifies of WM_STATE and _NET_WM_STATE tell a
// minimize and a restore, and its keys'.
const x11EventMask = x11.EventMaskStructureNotify | x11.EventMaskPropertyChange |
	x11.EventMaskKeyPress | x11.EventMaskKeyRelease

// The atoms the plugin interns as it connects, each its index in
// x11Connection.atoms and its name in x11AtomNames.
const (
	x11AtomWMProtocols = iota
	x11AtomWMDeleteWindow
	x11AtomNetWMPing
	x11AtomNetWMPID
	x11AtomUTF8String
	x11AtomNetWMName
	x11AtomNetWMState
	x11AtomNetWMStateFullscreen
	x11AtomNetWMStateHidden
	x11AtomNetActiveWindow
	x11AtomWMState
	x11AtomCount
)

// x11AtomNames are the names of the atoms the plugin interns, by index.
var x11AtomNames = []string{
	x11AtomWMProtocols:          "WM_PROTOCOLS",
	x11AtomWMDeleteWindow:       "WM_DELETE_WINDOW",
	x11AtomNetWMPing:            "_NET_WM_PING",
	x11AtomNetWMPID:             "_NET_WM_PID",
	x11AtomUTF8String:           "UTF8_STRING",
	x11AtomNetWMName:            "_NET_WM_NAME",
	x11AtomNetWMState:           "_NET_WM_STATE",
	x11AtomNetWMStateFullscreen: "_NET_WM_STATE_FULLSCREEN",
	x11AtomNetWMStateHidden:     "_NET_WM_STATE_HIDDEN",
	x11AtomNetActiveWindow:      "_NET_ACTIVE_WINDOW",
	x11AtomWMState:              "WM_STATE",
}

// x11IconicState is ICCCM's IconicState, a window minimized: the state
// WM_STATE holds and WM_CHANGE_STATE asks.
const x11IconicState = 3

// What EWMH's messages to the root carry: a _NET_WM_STATE message's action,
// and the source a message names, here an application's.
const (
	x11StateRemove       = 0
	x11StateAdd          = 1
	x11SourceApplication = 1
)

// x11StateReadLength is the most of a window's WM_STATE or _NET_WM_STATE
// read, in 32-bit units: more than the states EWMH defines.
const x11StateReadLength = 32

// errX11NotConnected is what opening a window answers while the plugin holds
// no connection to the X server: its start failed, or the connection broke.
var errX11NotConnected = errors.New("platformnative: not connected to the X server")

// x11Connection is the plugin's connection to the X server, which its window
// system and input source share: the Go connection every request and event
// goes through, the process's Xlib Display* for the surfaces, the atoms
// interned, the windows open, the keyboard, the cursor, and what the event
// handler buffered and the changes decoded that no Pump or AppendChanges
// has reported yet. It is used on the main thread alone.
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
	// stateReplyHandler is bufferStateReply, the handler of each read of a
	// window's WM_STATE or _NET_WM_STATE, made once, as the connection is,
	// so that a read allocates nothing.
	stateReplyHandler x11.ReplyHandler
	// stateReplies are the replies stateReplyHandler buffered since the last
	// decode, each after its tag, one after another.
	stateReplies []byte
	// changes are the window changes decoded since the last Pump took them.
	changes []platform.WindowChange
	// keyboard is what the connection keeps of the keyboard
	// (x11keys_linux.go).
	keyboard x11Keyboard
	// cursor is what the connection keeps of the cursor
	// (x11cursor_linux.go).
	cursor x11Cursor
	// inputChanges are the input changes decoded since the last
	// AppendChanges took them, and inputCollected whether one has: until
	// then a Pump drops them, as input keeps nothing from before its first
	// run.
	inputChanges   []input.Change
	inputCollected bool
}

// connect connects to the X server DISPLAY names, interns the atoms, sets
// the keyboard and the cursor up and opens the Xlib Display*, on the main
// thread. It answers why it could not, holding no connection then.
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
	if err := c.startCursor(); err != nil {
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
	c.stateReplyHandler = c.bufferStateReply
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

// bufferStateReply is the handler of each read of a window's WM_STATE or
// _NET_WM_STATE: it buffers reply, or the error the read failed with, after
// tag, for decode.
func (c *x11Connection) bufferStateReply(tag uint64, reply []byte) {
	c.stateReplies = binary.LittleEndian.AppendUint64(c.stateReplies, tag)
	c.stateReplies = append(c.stateReplies, reply...)
}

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
// the window changes they make to changes and the input changes, a locked
// pointer's raw motion's among them, to inputChanges, then every reply to a read of a window's state, then asks
// for the keymap again where they changed it. An event of a window closed
// since is dropped, and so is an error, which no request the plugin sends
// without a reply makes but of a window another client destroyed. The one
// reply buffered among the events is the keymap asked for again.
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
		case x11.KindPropertyNotify:
			c.receivePropertyChanged(x11.PropertyNotifyOf(packet))
		case x11.KindKeyPress, x11.KindKeyRelease:
			c.receiveKey(packet, events)
		case x11.KindReply:
			c.readKeymap(packet)
		default:
			switch {
			case c.conn.IsXKBEvent(packet):
				c.receiveKeyboardChange(packet)
			case c.conn.IsRawMotion(packet):
				c.receiveRawMotion(packet)
			}
		}
	}
	c.events = c.events[:0]
	for replies := c.stateReplies; len(replies) > 0; {
		tag := binary.LittleEndian.Uint64(replies)
		size := x11.PacketSize(replies[8:])
		c.receiveState(uint32(tag), x11.Atom(tag>>32), replies[8:8+size])
		replies = replies[8+size:]
	}
	c.stateReplies = c.stateReplies[:0]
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
		message.Window = c.conn.Setup().Screen.Root
		c.sendToRoot(message)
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

// receivePropertyChanged handles change, a window's property changed or
// deleted: a change of its WM_STATE or _NET_WM_STATE, by which a window
// manager tells a minimize and a restore, has the property read, tagged
// with the window's XID and, above it, the property, the reply buffered by
// stateReplyHandler. A deletion, the window withdrawn, reads no property,
// not minimized.
func (c *x11Connection) receivePropertyChanged(change x11.PropertyNotify) {
	if change.Atom != c.atoms[x11AtomWMState] && change.Atom != c.atoms[x11AtomNetWMState] {
		return
	}
	index := c.findWindowByID(change.Window)
	if index < 0 {
		return
	}
	// A read fails only where the connection has, which the next Poll
	// reports.
	if c.conn.GetProperty(change.Window, change.Atom, x11StateReadLength, c.stateReplyHandler, uint64(change.Window)|uint64(change.Atom)<<32) != nil {
		return
	}
	if changed := &c.windows[index]; change.Atom == c.atoms[x11AtomWMState] {
		changed.iconicReads++
	} else {
		changed.hiddenReads++
	}
}

// receiveState handles reply, to a read of property, the WM_STATE or the
// _NET_WM_STATE of the window whose XID is id: unless a later read of the
// property is unanswered, it keeps whether the property minimizes the
// window, holding IconicState or _NET_WM_STATE_HIDDEN, not where the read
// failed, the window destroyed. As the window is minimized it reports it
// 0x0, its size and its framebuffer's, at the scale last reported, so that
// nothing is drawn into it, and at its sizes again as it is restored.
func (c *x11Connection) receiveState(id uint32, property x11.Atom, reply []byte) {
	index := c.findWindowByID(id)
	if index < 0 {
		return
	}
	minimizes := false
	if reply[0] != x11.KindError {
		_, format, value := x11.PropertyValue(reply)
		for ; format == 32 && len(value) >= 4; value = value[4:] {
			unit := binary.LittleEndian.Uint32(value)
			if property == c.atoms[x11AtomWMState] {
				// WM_STATE's first unit is the state, the icon's window after.
				minimizes = unit == x11IconicState
				break
			}
			if x11.Atom(unit) == c.atoms[x11AtomNetWMStateHidden] {
				minimizes = true
				break
			}
		}
	}
	changed := &c.windows[index]
	wasMinimized := changed.iconic || changed.hidden
	if property == c.atoms[x11AtomWMState] {
		changed.iconicReads--
		if changed.iconicReads == 0 {
			changed.iconic = minimizes
		}
	} else {
		changed.hiddenReads--
		if changed.hiddenReads == 0 {
			changed.hidden = minimizes
		}
	}
	minimized := changed.iconic || changed.hidden
	if minimized == wasMinimized {
		return
	}
	resize := platform.WindowChange{Kind: platform.WindowChangeResize, Window: changed.window, Scale: changed.scale}
	if !minimized {
		resize.Size = changed.size
		resize.FramebufferSize = changed.framebuffer
	}
	c.changes = append(c.changes, resize)
}

// openWindow makes window as entry asks, at entry's size, 800x600 where it
// has no width or height, titled, its _NET_WM_STATE fullscreen where entry
// is, showing the default shape's cursor, and maps and raises it unless
// entry hides it, then waits one round trip, so that the window exists for
// the Xlib Display* its surface is made over, and adds it open to changes,
// at scale 1, with the Display* and its XID as its native handle. It
// answers why it could not.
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
	// The title in UTF-8: _NET_WM_NAME, which EWMH's window managers show,
	// and WM_NAME, which older ones do.
	_ = c.conn.ChangePropertyString(id, c.atoms[x11AtomNetWMName], c.atoms[x11AtomUTF8String], entry.Title)
	_ = c.conn.ChangePropertyString(id, x11.AtomWMName, c.atoms[x11AtomUTF8String], entry.Title)
	if entry.Fullscreen {
		c.writeFullscreen(id, true)
	}
	cursor := c.makeShapeCursor(platform.CursorShapeDefault)
	_ = c.conn.SetWindowCursor(id, cursor)
	if !entry.Hidden {
		_ = c.conn.MapWindow(id)
		// Raised, and given the focus, by the window manager.
		c.sendToRoot(x11.ClientMessage{Window: id, Type: c.atoms[x11AtomNetActiveWindow], Data: [5]uint32{x11SourceApplication}})
	}
	if err := c.conn.Roundtrip(); err != nil {
		return fmt.Errorf("platformnative: opening a window: %w", err)
	}
	c.windows = append(c.windows, x11Window{window: window, id: id, size: size, framebuffer: size, scale: 1, shownCursor: cursor})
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

// changeWindow applies to window what differs between previous and next,
// in sdl3's order: mapped and raised first, its _NET_WM_STATE written to
// next's fullscreen before, since a window manager drops it as a window is
// withdrawn; titled; taken out of fullscreen before a resize and put into
// it after, asked of the window manager while the window is mapped and
// written to its _NET_WM_STATE while it is withdrawn; withdrawn last. A
// size asked while the window is fullscreen is applied as it leaves
// fullscreen, in pixels at the scale last reported. It answers why it
// could not.
func (c *x11Connection) changeWindow(window platform.Window, previous, next platform.WindowEntry) error {
	if c.conn == nil {
		return errX11NotConnected
	}
	index := c.findWindow(window)
	if index < 0 {
		return fmt.Errorf("platformnative: changing %v, which is not open", window)
	}
	changed := &c.windows[index]
	// The requests fail only where the connection has, which the next Poll
	// reports.
	if previous.Hidden && !next.Hidden {
		c.writeFullscreen(changed.id, next.Fullscreen)
		_ = c.conn.MapWindow(changed.id)
		c.sendToRoot(x11.ClientMessage{Window: changed.id, Type: c.atoms[x11AtomNetActiveWindow], Data: [5]uint32{x11SourceApplication}})
	}
	if previous.Title != next.Title {
		_ = c.conn.ChangePropertyString(changed.id, c.atoms[x11AtomNetWMName], c.atoms[x11AtomUTF8String], next.Title)
		_ = c.conn.ChangePropertyString(changed.id, x11.AtomWMName, c.atoms[x11AtomUTF8String], next.Title)
	}
	mapped := !previous.Hidden
	if mapped && previous.Fullscreen && !next.Fullscreen {
		c.requestFullscreen(changed.id, false)
	}
	if !next.Fullscreen && (previous.Fullscreen || previous.Size != next.Size) && next.Size.Width > 0 && next.Size.Height > 0 {
		scale := float64(changed.scale)
		_ = c.conn.ResizeWindow(changed.id, uint16(math.Round(float64(next.Size.Width)*scale)), uint16(math.Round(float64(next.Size.Height)*scale)))
	}
	if mapped && !previous.Fullscreen && next.Fullscreen {
		c.requestFullscreen(changed.id, true)
	}
	if !mapped && next.Hidden && previous.Fullscreen != next.Fullscreen {
		c.writeFullscreen(changed.id, next.Fullscreen)
	}
	if mapped && next.Hidden {
		_ = c.conn.WithdrawWindow(changed.id, c.conn.Setup().Screen.Root)
	}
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

// writeFullscreen writes the _NET_WM_STATE of the window whose XID is id,
// holding _NET_WM_STATE_FULLSCREEN where fullscreen is, and empty otherwise:
// how EWMH has a client set it while the window is withdrawn, which the
// window manager reads as it maps the window. A window mapped is changed by
// requestFullscreen instead.
func (c *x11Connection) writeFullscreen(id uint32, fullscreen bool) {
	state := []uint32{uint32(c.atoms[x11AtomNetWMStateFullscreen])}
	if !fullscreen {
		state = state[:0]
	}
	_ = c.conn.ChangeProperty(id, c.atoms[x11AtomNetWMState], x11.AtomAtom, state)
}

// requestFullscreen asks the window manager to put the window whose XID is
// id into fullscreen, or to take it out where fullscreen is false, with
// EWMH's _NET_WM_STATE message, from an application: how a client changes
// the state of a window mapped, which the window manager manages.
func (c *x11Connection) requestFullscreen(id uint32, fullscreen bool) {
	message := x11.ClientMessage{Window: id, Type: c.atoms[x11AtomNetWMState], Data: [5]uint32{x11StateRemove, uint32(c.atoms[x11AtomNetWMStateFullscreen]), 0, x11SourceApplication}}
	if fullscreen {
		message.Data[0] = x11StateAdd
	}
	c.sendToRoot(message)
}

// sendToRoot sends message to the root, as EWMH has a client send the
// window manager its messages. It is written at the next Poll; a send
// failing on a broken connection, the next Poll reports.
func (c *x11Connection) sendToRoot(message x11.ClientMessage) {
	_ = c.conn.SendClientMessage(c.conn.Setup().Screen.Root, x11.EventMaskSubstructureNotify|x11.EventMaskSubstructureRedirect, message)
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

// x11Window is one window open over the connection, its XID, its sizes as
// last reported while it was not minimized, which a restore reports again,
// whether it has the keyboard's focus, its cursor, and the two properties a
// window manager tells a minimize by.
type x11Window struct {
	window            platform.Window
	id                uint32
	size, framebuffer platform.Size
	scale             float32
	focused           bool
	// cursor is the cursor asked for it, and shownCursor the cursor it
	// shows, which the request's shape, hidden or locked, makes.
	cursor      platform.CursorRequest
	shownCursor uint32
	// iconic and hidden are whether its WM_STATE holds IconicState and its
	// _NET_WM_STATE _NET_WM_STATE_HIDDEN, as last read, either of which is
	// a minimize, and iconicReads and hiddenReads the reads of each
	// unanswered: only the last one's answer is kept, since a change made
	// after an earlier one was sent has a read of its own.
	iconic, hidden           bool
	iconicReads, hiddenReads int
}
