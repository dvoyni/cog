//go:build !android && (amd64 || arm64)

package host

import (
	"encoding/binary"
	"errors"
	"fmt"
	"math"
	"os"
	"slices"
	"time"

	"github.com/dvoyni/cog/plugins/host/internal/x11"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// x11EventMask is the events each window selects as it is made: its
// structure's, whose ConfigureNotify tells its size and place and whose
// DestroyNotify tells its XID free to give again; its properties' changes,
// whose notifies of WM_STATE and _NET_WM_STATE tell a minimize and a
// restore; its focus's; and its keys'.
const x11EventMask = x11.EventMaskStructureNotify | x11.EventMaskPropertyChange | x11.EventMaskFocusChange |
	x11.EventMaskKeyPress | x11.EventMaskKeyRelease

// x11ScreenSaverResetInterval is how often the server's screensaver is reset
// while the device is kept awake, as SDL resets it.
const x11ScreenSaverResetInterval = 30 * time.Second

// The atoms the plugin interns as it connects, each its index in
// x11Connection.atoms and its name in x11AtomNames.
const (
	x11AtomWMProtocols = iota
	x11AtomWMDeleteWindow
	x11AtomNetWMPing
	x11AtomNetWMPID
	x11AtomUTF8String
	x11AtomNetWMName
	x11AtomNetWMIcon
	x11AtomNetWMState
	x11AtomNetWMStateFullscreen
	x11AtomNetWMStateHidden
	x11AtomNetActiveWindow
	x11AtomWMState
	x11AtomXSettingsSelection
	x11AtomXSettingsSettings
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
	x11AtomNetWMIcon:            "_NET_WM_ICON",
	x11AtomNetWMState:           "_NET_WM_STATE",
	x11AtomNetWMStateFullscreen: "_NET_WM_STATE_FULLSCREEN",
	x11AtomNetWMStateHidden:     "_NET_WM_STATE_HIDDEN",
	x11AtomNetActiveWindow:      "_NET_ACTIVE_WINDOW",
	x11AtomWMState:              "WM_STATE",
	// The XSETTINGS selection of screen 0, which connect names for the
	// screen DISPLAY names.
	x11AtomXSettingsSelection: "_XSETTINGS_S0",
	x11AtomXSettingsSettings:  "_XSETTINGS_SETTINGS",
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

// What a read the connection makes without waiting reads, the top three
// bits of its tag, above x11ReadShift, by which decode tells its reply.
const (
	// x11ReadState reads a window's WM_STATE or _NET_WM_STATE, the window's
	// XID in the tag's low 32 bits and the property, whose top three bits
	// are clear, above them.
	x11ReadState = iota
	// x11ReadPosition reads where a window's origin lies on the root, the
	// window's XID in the tag's low 32 bits.
	x11ReadPosition
	// x11ReadMonitors reads RandR's monitors.
	x11ReadMonitors
	// x11ReadResources reads the root's RESOURCE_MANAGER.
	x11ReadResources
	// x11ReadSettings reads the XSETTINGS owner's _XSETTINGS_SETTINGS.
	x11ReadSettings
	// x11ReadGrab is a grab of the pointer to a window, the window's XID in
	// the tag's low 32 bits.
	x11ReadGrab
	// x11ReadLockPlace reads where the pointer is in a window as its lock
	// comes in force, the window's XID in the tag's low 32 bits.
	x11ReadLockPlace
	// x11ReadPointerAxes reads which master pointers report where they are.
	x11ReadPointerAxes
	x11ReadShift = 61
)

// errX11NotConnected is what opening a window answers while the plugin holds
// no connection to the X server: its start failed, or the connection broke.
var errX11NotConnected = errors.New("host: not connected to the X server")

// x11Connection is the plugin's connection to the X server, which its window
// system and input source share: the Go connection every request and event
// goes through, the process's Xlib Display* for the surfaces, the atoms
// interned, the windows open, the keyboard, the pointer, the screen's
// scale and monitors, the cursor, and what the event handler buffered and
// the changes decoded that no Pump or AppendChanges has reported yet. It is
// used on the main thread alone.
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
	// readHandler is bufferReply, the handler of each read the connection
	// makes without waiting, made once, as the connection is, so that a read
	// allocates nothing.
	readHandler x11.ReplyHandler
	// replies are the replies readHandler buffered since the last decode,
	// each after its tag, one after another.
	replies []byte
	// changes are the window changes decoded since the last Pump took them.
	changes []platform.WindowChange
	// keyboard is what the connection keeps of the keyboard
	// (x11keys_linux.go).
	keyboard x11Keyboard
	// pointer is what the connection keeps of the pointer
	// (x11pointer_linux.go).
	pointer x11Pointer
	// scale is what the screen's scale is read from, monitors the monitors
	// RandR tells, or the screen where it tells none, and monitorsChanged
	// whether the decode under way read a change to them, which asks for
	// them again once the decode is done (x11scale_linux.go).
	scale           x11Scale
	monitors        []x11.Monitor
	monitorsChanged bool
	// cursor is what the connection keeps of the cursor
	// (x11cursor_linux.go).
	cursor x11Cursor
	// inputChanges are the input changes decoded since the last
	// AppendChanges took them, and inputCollected whether one has: until
	// then a Pump drops them, as input keeps nothing from before its first
	// run.
	inputChanges   []input.Change
	inputCollected bool
	// text is what the connection keeps of text input, which IBus's input
	// context is made of at start (x11text_linux.go).
	text linuxText
	// icons is the icon every window is given, set before connect, which
	// makes iconValues of it, the windows' _NET_WM_ICON, and drops it;
	// class is their WM_CLASS, the app ID as its instance and its class,
	// made at connect too.
	icons      []windowIcon
	class      string
	iconValues []uint32
	// screenSaver is what it keeps of the device kept awake, and
	// screenSaverReset when it last reset the server's screensaver.
	screenSaver      linuxScreenSaver
	screenSaverReset time.Time
}

// connect connects to the X server DISPLAY names, interns the atoms, sets
// the keyboard and the pointer up, reads the screen's scale and monitors,
// sets the cursor up and opens the Xlib Display*, on the main thread. It
// answers why it could not, holding no connection then.
func (c *x11Connection) connect() error {
	conn, err := x11.Dial(os.Getenv("DISPLAY"))
	if err != nil {
		return fmt.Errorf("host: %w", err)
	}
	names := x11AtomNames
	if screen := conn.Setup().Screen.Number; screen != 0 {
		names = slices.Clone(names)
		names[x11AtomXSettingsSelection] = fmt.Sprintf("_XSETTINGS_S%d", screen)
	}
	if err := conn.InternAtoms(names, c.atoms[:]); err != nil {
		conn.Close()
		return fmt.Errorf("host: %w", err)
	}
	c.conn = conn
	c.readHandler = c.bufferReply
	if err := c.startKeyboard(); err != nil {
		conn.Close()
		c.conn = nil
		return fmt.Errorf("host: %w", err)
	}
	if err := c.startPointer(); err != nil {
		conn.Close()
		c.conn = nil
		return fmt.Errorf("host: %w", err)
	}
	if err := c.startScreen(); err != nil {
		conn.Close()
		c.conn = nil
		return fmt.Errorf("host: %w", err)
	}
	if err := c.startCursor(); err != nil {
		conn.Close()
		c.conn = nil
		return fmt.Errorf("host: %w", err)
	}
	display, err := x11.XlibDisplay()
	if err != nil {
		conn.Close()
		c.conn = nil
		return fmt.Errorf("host: %w", err)
	}
	conn.SetEventHandler(c.receive)
	c.display = display
	appID := readAppID()
	c.class = appID + "\x00" + appID + "\x00"
	c.iconValues = makeNetWMIcon(c.icons, conn.MaxChangePropertyValues())
	c.icons = nil
	if c.screenSaver.keptAwake {
		_ = conn.SuspendScreenSaver(true)
	}
	return nil
}

// disconnect destroys every window left open, releases the session's
// screensaver and closes the connection, which ends the server's suspend, on
// the main thread. The Xlib Display* stays open for the process.
func (c *x11Connection) disconnect() {
	c.screenSaver.keepAwake(false)
	if c.conn != nil {
		for _, open := range c.windows {
			_ = c.conn.DestroyWindow(open.id)
		}
		c.conn.Close()
	}
	c.text.stop()
	*c = x11Connection{}
}

// keepAwake keeps the device awake, where keptAwake is true, or lets it
// sleep, unless it does already: it inhibits the session's screensaver or
// releases it, and over the connection, or from its connect where none is
// made yet, suspends the server's screensaver with MIT-SCREEN-SAVER, for the
// next pump to reset it, or ends the suspend.
func (c *x11Connection) keepAwake(keptAwake bool) {
	if keptAwake == c.screenSaver.keptAwake {
		return
	}
	c.screenSaver.keepAwake(keptAwake)
	if c.conn != nil {
		_ = c.conn.SuspendScreenSaver(keptAwake)
		c.screenSaverReset = time.Time{}
	}
}

// resetScreenSaver resets the server's screensaver, as a key pressed would,
// where the device is kept awake and x11ScreenSaverResetInterval has passed
// since it last did, for a screensaver that heeds no suspend.
func (c *x11Connection) resetScreenSaver() {
	if !c.screenSaver.keptAwake {
		return
	}
	if now := time.Now(); now.Sub(c.screenSaverReset) >= x11ScreenSaverResetInterval {
		_ = c.conn.ResetScreenSaver()
		c.screenSaverReset = now
	}
}

// receive is the connection's event handler: it buffers packet, an event or
// the error of a request with no reply, for decode, as Poll or a Roundtrip
// reads it.
func (c *x11Connection) receive(packet []byte) { c.events = append(c.events, packet...) }

// bufferReply is the handler of each read the connection makes without
// waiting: it buffers reply, or the error the read failed with, after tag,
// for decode.
func (c *x11Connection) bufferReply(tag uint64, reply []byte) {
	c.replies = binary.LittleEndian.AppendUint64(c.replies, tag)
	c.replies = append(c.replies, reply...)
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
// the window changes they make to changes and the input changes, the keys',
// the pointer's and a locked pointer's raw motion's, to inputChanges, then
// every reply to a read made without waiting, then asks for the keymap and
// the monitors again where they changed them. An event of a window closed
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
		case x11.KindConfigureNotify:
			c.receiveConfigured(x11.ConfigureNotifyOf(packet))
		case x11.KindDestroyNotify:
			c.receiveDestroyed(x11.DestroyNotifyWindow(packet))
		case x11.KindPropertyNotify:
			c.receivePropertyChanged(x11.PropertyNotifyOf(packet))
		case x11.KindFocusIn, x11.KindFocusOut:
			c.receiveFocus(x11.FocusChangeOf(packet), x11.EventCode(packet) == x11.KindFocusIn)
		case x11.KindKeyPress, x11.KindKeyRelease:
			c.receiveKey(packet, events)
		case x11.KindReply:
			c.readKeymap(packet)
		default:
			switch {
			case c.conn.IsXKBEvent(packet):
				c.receiveKeyboardChange(packet)
			case c.conn.IsRandREvent(packet):
				c.monitorsChanged = true
			case c.conn.IsRawMotion(packet):
				c.receiveRawMotion(packet)
			case c.conn.IsXInputEvent(packet):
				c.receivePointerEvent(packet)
			}
		}
	}
	c.events = c.events[:0]
	c.decodeReplies()
	c.askKeymapAgain()
	c.askMonitorsAgain()
}

// decodeReplies handles every reply readHandler buffered, in order, by what
// its tag says it reads.
func (c *x11Connection) decodeReplies() {
	for replies := c.replies; len(replies) > 0; {
		tag := binary.LittleEndian.Uint64(replies)
		size := x11.PacketSize(replies[8:])
		reply := replies[8 : 8+size]
		replies = replies[8+size:]
		switch tag >> x11ReadShift {
		case x11ReadState:
			c.receiveState(uint32(tag), x11.Atom(tag>>32), reply)
		case x11ReadPosition:
			c.receivePosition(uint32(tag), reply)
		case x11ReadMonitors:
			c.receiveMonitors(reply)
		case x11ReadResources:
			c.receiveResources(reply)
		case x11ReadSettings:
			c.receiveSettings(reply)
		case x11ReadGrab:
			c.receiveGrab(uint32(tag), reply)
		case x11ReadLockPlace:
			c.receiveLockPlace(uint32(tag), reply)
		case x11ReadPointerAxes:
			c.cursor.absolutePointers = x11.AbsolutePointersOf(reply, c.cursor.absolutePointers[:0])
		}
	}
	c.replies = c.replies[:0]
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

// receiveConfigured handles configured, a ConfigureNotify: the root's,
// which RandR sends as it changes the screen, has the monitors read again,
// and a window's has its size kept and reported where it changed, and its
// place on the root kept, which its monitor is found by. A window
// manager's synthetic ConfigureNotify places the window on the root, while
// the server's places it in its parent, a window manager's frame, so where
// it lies on the root is read.
func (c *x11Connection) receiveConfigured(configured x11.ConfigureNotify) {
	root := c.conn.Setup().Screen.Root
	if configured.Window == root {
		c.monitorsChanged = true
		return
	}
	index := c.findWindowByID(configured.Window)
	if index < 0 {
		return
	}
	if configured.Synthetic {
		c.windows[index].x = int(configured.X)
		c.windows[index].y = int(configured.Y)
	} else {
		// A read fails only where the connection has, which the next Poll
		// reports.
		_ = c.conn.TranslateCoordinates(configured.Window, root, c.readHandler, x11ReadPosition<<x11ReadShift|uint64(configured.Window))
	}
	c.resize(index, platform.Size{Width: int(configured.Width), Height: int(configured.Height)})
}

// receivePosition handles reply, to a read of where the origin of the
// window whose XID is id lies on the root, which its monitor is found by,
// not where the read failed, the window destroyed.
func (c *x11Connection) receivePosition(id uint32, reply []byte) {
	index := c.findWindowByID(id)
	if index < 0 || reply[0] == x11.KindError {
		return
	}
	x, y := x11.TranslatedPosition(reply)
	c.windows[index].x = int(x)
	c.windows[index].y = int(y)
}

// receiveFocus handles change, a FocusIn where focused is and a FocusOut
// otherwise, of a window: the window's gain of the keyboard's focus, or its
// loss, reported to input, in order with the keys, and to platform where it
// differs from the last reported. A change of a grab, which moves the
// focus for the grab alone, and one inside the window or the pointer's,
// which leave the focus as it was, are none of the window's.
func (c *x11Connection) receiveFocus(change x11.FocusChange, focused bool) {
	if change.Mode == x11.FocusModeGrab || change.Mode == x11.FocusModeUngrab ||
		change.Detail == x11.FocusDetailInferior || change.Detail == x11.FocusDetailPointer {
		return
	}
	index := c.findWindowByID(change.Window)
	if index < 0 {
		return
	}
	changed := &c.windows[index]
	c.inputChanges = append(c.inputChanges, input.Change{Kind: input.ChangeFocus, Window: changed.window, Focused: focused})
	if changed.focused != focused {
		changed.focused = focused
		c.changes = append(c.changes, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: changed.window, Focused: focused})
		c.followText()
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
// deleted: a change of the root's RESOURCE_MANAGER or of the XSETTINGS
// owner's _XSETTINGS_SETTINGS, which the scale is read from, has it read;
// a change of a window's WM_STATE or _NET_WM_STATE, by which a window
// manager tells a minimize and a restore, has the property read, tagged
// with the window's XID and, above it, the property, the reply buffered by
// readHandler. A deletion, the window withdrawn, reads no property, not
// minimized.
func (c *x11Connection) receivePropertyChanged(change x11.PropertyNotify) {
	switch {
	case change.Window == c.conn.Setup().Screen.Root && change.Atom == x11.AtomResourceManager:
		c.readResources()
		return
	case change.Window == c.scale.settingsWindow && change.Atom == c.atoms[x11AtomXSettingsSettings]:
		c.readSettings()
		return
	case change.Atom != c.atoms[x11AtomWMState] && change.Atom != c.atoms[x11AtomNetWMState]:
		return
	}
	index := c.findWindowByID(change.Window)
	if index < 0 {
		return
	}
	// A read fails only where the connection has, which the next Poll
	// reports.
	if c.conn.GetProperty(change.Window, change.Atom, x11StateReadLength, c.readHandler, x11ReadState<<x11ReadShift|uint64(change.Atom)<<32|uint64(change.Window)) != nil {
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
// nothing is drawn into it, and at its sizes as they are now, which no
// resize meanwhile reported, as it is restored.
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
	if minimized {
		c.changes = append(c.changes, platform.WindowChange{Kind: platform.WindowChangeResize, Window: changed.window, Scale: changed.scale})
		return
	}
	c.changes = append(c.changes, changed.resizeChange())
}

// openWindow makes window as entry asks, at entry's size, 800x600 where it
// has no width or height, in pixels at the screen's scale, selecting the
// pointer's XInput 2 events, titled, its _NET_WM_STATE fullscreen where
// entry is, showing the default shape's cursor, and maps and raises it
// unless entry hides it, then waits one round trip, so that the window
// exists for the Xlib Display* its surface is made over, and adds it open
// to changes, at that size and scale, with the Display* and its XID as its
// native handle. It answers why it could not.
func (c *x11Connection) openWindow(window platform.Window, entry platform.WindowEntry) error {
	if c.conn == nil {
		return errX11NotConnected
	}
	size := openedSize(entry)
	scale := c.scale.value()
	pixels := platform.Size{Width: int(math.Round(float64(size.Width) * float64(scale))), Height: int(math.Round(float64(size.Height) * float64(scale)))}
	id, err := c.conn.NewID()
	if err != nil {
		return fmt.Errorf("host: opening a window: %w", err)
	}
	if err := c.conn.CreateWindow(id, c.conn.Setup().Screen.Root, uint16(pixels.Width), uint16(pixels.Height), x11EventMask); err != nil {
		c.conn.FreeID(id)
		return fmt.Errorf("host: opening a window: %w", err)
	}
	// What follows fails only where the connection has, which the round
	// trip answers, or where the server has no XInput 2, which reports no
	// pointer.
	_ = c.conn.SelectPointerEvents(id)
	_ = c.conn.ChangeProperty(id, c.atoms[x11AtomWMProtocols], x11.AtomAtom, []uint32{uint32(c.atoms[x11AtomWMDeleteWindow]), uint32(c.atoms[x11AtomNetWMPing])})
	_ = c.conn.ChangeProperty(id, c.atoms[x11AtomNetWMPID], x11.AtomCardinal, []uint32{uint32(os.Getpid())})
	// The title in UTF-8: _NET_WM_NAME, which EWMH's window managers show,
	// and WM_NAME, which older ones do.
	_ = c.conn.ChangePropertyString(id, c.atoms[x11AtomNetWMName], c.atoms[x11AtomUTF8String], entry.Title)
	_ = c.conn.ChangePropertyString(id, x11.AtomWMName, c.atoms[x11AtomUTF8String], entry.Title)
	// The class, the app ID as its instance and its class, which a window
	// manager finds the desktop entry by, and the icon, where cogship laid
	// one beside the executable.
	_ = c.conn.ChangePropertyString(id, x11.AtomWMClass, x11.AtomString, c.class)
	if len(c.iconValues) > 0 {
		_ = c.conn.ChangeProperty(id, c.atoms[x11AtomNetWMIcon], x11.AtomCardinal, c.iconValues)
	}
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
		return fmt.Errorf("host: opening a window: %w", err)
	}
	c.windows = append(c.windows, x11Window{window: window, id: id, pixels: pixels, size: size, scale: scale, shownCursor: cursor})
	c.changes = append(c.changes, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            size,
		FramebufferSize: pixels,
		Scale:           scale,
		Native:          platform.NativeHandle{System: platform.WindowSystemX11, Display: c.display, Window: uintptr(id)},
	})
	return nil
}

// changeWindow applies to window what differs between previous and next, in
// this order: mapped and raised first, its _NET_WM_STATE written to next's
// fullscreen before, since a window manager drops it as a window is withdrawn;
// titled; taken out of fullscreen before a resize and put into it after, asked
// of the window manager while the window is mapped and written to its
// _NET_WM_STATE while it is withdrawn; withdrawn last. A size asked while the
// window is fullscreen is applied as it leaves fullscreen, in pixels at the
// scale last reported. It answers why it could not.
func (c *x11Connection) changeWindow(window platform.Window, previous, next platform.WindowEntry) error {
	if c.conn == nil {
		return errX11NotConnected
	}
	index := c.findWindow(window)
	if index < 0 {
		return fmt.Errorf("host: changing %v, which is not open", window)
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

// resize keeps pixels, the size on the server of the window at index, and
// reports its sizes where pixels or the scale in force differ from those it
// was last at: its size in window space, pixels at the scale, its
// framebuffer's, pixels, and the scale. A window minimized stays 0x0 until
// it is restored, which reports them then.
func (c *x11Connection) resize(index int, pixels platform.Size) {
	resized := &c.windows[index]
	scale := c.scale.value()
	if pixels == resized.pixels && scale == resized.scale {
		return
	}
	resized.pixels = pixels
	resized.scale = scale
	resized.size = platform.Size{Width: int(math.Round(float64(pixels.Width) / float64(scale))), Height: int(math.Round(float64(pixels.Height) / float64(scale)))}
	if !resized.iconic && !resized.hidden {
		c.changes = append(c.changes, resized.resizeChange())
	}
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

// x11Window is one window open over the connection: its XID; its size on
// the server, in pixels, and that size in window space at the scale it was
// last at, which it is reported at but while minimized; where its origin
// lies on the root, as last told, which its monitor is found by; whether it
// has the keyboard's focus, as last reported; its cursor; and the two
// properties a window manager tells a minimize by.
type x11Window struct {
	window       platform.Window
	id           uint32
	pixels, size platform.Size
	scale        float32
	x, y         int
	focused      bool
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

// resizeChange answers the resize reporting w at its sizes and scale.
func (w *x11Window) resizeChange() platform.WindowChange {
	return platform.WindowChange{Kind: platform.WindowChangeResize, Window: w.window, Size: w.size, FramebufferSize: w.pixels, Scale: w.scale}
}
