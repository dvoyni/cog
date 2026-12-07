//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xkb"
)

// The real modifiers of X11's state, its low byte, that are the same in
// every keymap.
const (
	x11ShiftMask   = 1 << 0
	x11LockMask    = 1 << 1
	x11ControlMask = 1 << 2
	// The real modifiers Alt, Num Lock and Super are where the server has no
	// XKB to read the keymap from: Mod1, Mod2 and Mod4.
	x11DefaultAlt     = 1 << 3
	x11DefaultNumLock = 1 << 4
	x11DefaultSuper   = 1 << 6
)

// The keysyms of the keys that lock their modifiers at a press, rather than
// hold them while held.
const (
	keysymCapsLock  xkb.Keysym = 0xffe5
	keysymShiftLock xkb.Keysym = 0xffe6
)

// x11Keyboard is what X11's connection keeps of the keyboard: the server's
// keymap, as XkbGetMap answers it, the group in force, each key's label in
// it, which real modifiers Alt, Super and Num Lock are, whether detectable
// autorepeat took, and for each lock key held whether its press locked its
// modifiers.
type x11Keyboard struct {
	keymap xkb.Keymap
	group  uint8
	labels [input.KeyMouseLeft]rune
	// alt, super and numLock are the real modifiers of Alt, Super and Num
	// Lock.
	alt, super, numLock uint32
	// detectableAutorepeat is whether the server sends a key it repeats as
	// presses alone: where it is not, a release and a press of the same key
	// at the same time are folded into a press.
	detectableAutorepeat bool
	locked               [256]bool
	// keymapChanged is whether the decode under way read a change to the
	// keymap, which asks for it again once the decode is done.
	keymapChanged bool
	// receiveKeymap is the connection's receiveReply, made once as it
	// connects, so that asking for the keymap again allocates nothing.
	receiveKeymap x11.ReplyHandler
}

// startKeyboard sets up the keyboard as the connection starts, waiting for
// the server's answers: detectable autorepeat set, the keyboard's changes
// selected, and the group in force and the keymap read, so that the labels
// are known before the first window opens. A server with no XKB gives no
// labels, and its repeats are folded.
func (c *x11Connection) startKeyboard() error {
	k := &c.keyboard
	k.receiveKeymap = c.receiveReply
	k.alt, k.super, k.numLock = x11DefaultAlt, x11DefaultSuper, x11DefaultNumLock
	if !c.conn.Extensions().XKB.Present {
		return nil
	}
	if err := c.conn.SetDetectableAutorepeat(func(_ uint64, reply []byte) { k.detectableAutorepeat = x11.DetectableAutorepeatOf(reply) }, 0); err != nil {
		return err
	}
	if err := c.conn.SelectKeyboardChanges(); err != nil {
		return err
	}
	if err := c.conn.GetKeyboardGroup(func(_ uint64, reply []byte) {
		if reply[0] == x11.KindReply {
			k.group = x11.KeyboardGroupOf(reply)
		}
	}, 0); err != nil {
		return err
	}
	if err := c.conn.GetKeymap(func(_ uint64, reply []byte) { c.readKeymap(reply) }, 0); err != nil {
		return err
	}
	return c.conn.Sync()
}

// receiveReply is the handler of the keymap asked for again: it buffers
// reply for decode, in order with the events, as receive does.
func (c *x11Connection) receiveReply(_ uint64, reply []byte) { c.receive(reply) }

// receiveKeyboardChange handles an XKB event: a new keyboard or a change to
// the keymap asks for the keymap again, once the decode is done, and a
// change of the group switches the labels to it.
func (c *x11Connection) receiveKeyboardChange(packet []byte) {
	k := &c.keyboard
	switch x11.XKBEventKind(packet) {
	case x11.XKBNewKeyboardNotify, x11.XKBMapNotify:
		k.keymapChanged = true
	case x11.XKBStateNotify:
		k.group = x11.StateNotifyGroup(packet)
		c.readLabels()
	}
}

// askKeymapAgain asks for the keymap again where the decode just done read
// a change to it. Its reply is decoded in order with the events.
func (c *x11Connection) askKeymapAgain() {
	k := &c.keyboard
	if !k.keymapChanged {
		return
	}
	k.keymapChanged = false
	// It fails only where the connection has, which the next Poll answers.
	_ = c.conn.GetKeymap(k.receiveKeymap, 0)
}

// readKeymap reads reply, the server's answer to XkbGetMap, into the
// keymap, finds which real modifiers Alt, Super and Num Lock are in it, and
// reads the labels anew. A reply that is an error, or one the keymap's
// reader refuses, leaves no keymap, and so no label.
func (c *x11Connection) readKeymap(reply []byte) {
	k := &c.keyboard
	if reply[0] != x11.KindReply {
		reply = nil
	}
	// A reply the reader refuses leaves the keymap empty.
	_ = k.keymap.ReadServerKeymap(reply)
	k.alt = k.keymap.ModifiersOf(xkb.KeysymAltL, xkb.KeysymAltR, xkb.KeysymMetaL, xkb.KeysymMetaR)
	k.super = k.keymap.ModifiersOf(xkb.KeysymSuperL, xkb.KeysymSuperR)
	k.numLock = k.keymap.ModifiersOf(xkb.KeysymNumLock)
	c.readLabels()
}

// readLabels reads each key's label in the group in force, the character
// its first level types there, and has the next AppendChanges report a
// layout change where they differ from those before, once input has asked
// for them.
func (c *x11Connection) readLabels() {
	k := &c.keyboard
	labels := k.labels
	for key, code := range keyEvdevCodes {
		k.labels[key] = 0
		if code != 0 {
			k.labels[key] = k.keymap.Label(uint32(code)+8, uint32(k.group))
		}
	}
	if labels != k.labels && c.inputCollected {
		c.inputChanges = append(c.inputChanges, input.Change{Kind: input.ChangeLayout})
	}
}

// receiveKey handles packet, a KeyPress or a KeyRelease, the packets after
// it being next: a key of a window open is reported by its place, with the
// modifiers in force after it, and the text it types where a text field is
// edited (x11text_linux.go). Where detectable autorepeat did not take, a
// release followed by a press of the same key at the same time is the
// server's repeat, its release dropped, and the press reported, which input
// tells a repeat as it holds the key.
func (c *x11Connection) receiveKey(packet, next []byte) {
	event := x11.KeyEventOf(packet)
	if event.Keycode < 8 {
		return
	}
	index, key := c.findWindowByID(event.Window), evdevKeys[event.Keycode-8]
	if index < 0 || key == input.KeyUnknown {
		return
	}
	pressed := x11.EventCode(packet) == x11.KindKeyPress
	if !pressed && !c.keyboard.detectableAutorepeat && isRepeatRelease(event, next) {
		return
	}
	c.reportKey(input.Change{
		Kind:      input.ChangeKey,
		Window:    c.windows[index].window,
		Key:       key,
		Pressed:   pressed,
		Modifiers: c.keyboard.modifiersAfter(event.Keycode, uint32(event.State), pressed),
	}, event)
}

// isRepeatRelease answers whether released, a release, is the first half
// of the release and press the server makes of a repeat without detectable
// autorepeat: next starts with a press of the same key in the same window
// at the same time.
func isRepeatRelease(released x11.KeyEvent, next []byte) bool {
	if x11.PacketSize(next) == 0 || x11.EventCode(next) != x11.KindKeyPress {
		return false
	}
	pressed := x11.KeyEventOf(next)
	return pressed.Keycode == released.Keycode && pressed.Time == released.Time && pressed.Window == released.Window
}

// modifiersAfter answers the modifiers in force after keycode's key went
// down, or up: state, an event's, is the server's before it, and the key's
// own modifiers, its modifier map's, are set by a press and cleared by a
// release, as XKB does after the event. A lock key, Caps Lock's, Num
// Lock's or Shift Lock's, locks its modifiers at a press where they were
// off, and unlocks them at the release where they were on.
func (k *x11Keyboard) modifiersAfter(keycode uint8, state uint32, pressed bool) input.Modifiers {
	if own := k.keymap.ModifierMap(uint32(keycode)); own != 0 {
		switch {
		case !k.isLockKey(keycode):
			if pressed {
				state |= own
			} else {
				state &^= own
			}
		case pressed:
			k.locked[keycode] = state&own != own
			state |= own
		case !k.locked[keycode]:
			state &^= own
		}
	}
	return k.modifiers(state)
}

// isLockKey answers whether keycode's key locks its modifiers at a press,
// rather than holding them while held: whether it types Caps Lock, Num Lock
// or Shift Lock in the group in force.
func (k *x11Keyboard) isLockKey(keycode uint8) bool {
	keysym := k.keymap.Keysym(uint32(keycode), uint32(k.group), 0)
	return keysym == keysymCapsLock || keysym == xkb.KeysymNumLock || keysym == keysymShiftLock
}

// x11ModifierMask is a modifier and the real modifiers of X11's state that
// hold it in force, any of them, 0 where none does.
type x11ModifierMask struct {
	modifier input.Modifiers
	mask     uint32
}

// modifierMasks answers each modifier's real modifiers in the keymap.
func (k *x11Keyboard) modifierMasks() [6]x11ModifierMask {
	return [...]x11ModifierMask{
		{input.ModifierShift, x11ShiftMask},
		{input.ModifierControl, x11ControlMask},
		{input.ModifierAlt, k.alt},
		{input.ModifierSuper, k.super},
		{input.ModifierCapsLock, x11LockMask},
		{input.ModifierNumLock, k.numLock},
	}
}

// modifiers answers the modifiers state's real modifiers hold in force.
func (k *x11Keyboard) modifiers(state uint32) input.Modifiers {
	var modifiers input.Modifiers
	for _, m := range k.modifierMasks() {
		if state&m.mask != 0 {
			modifiers |= m.modifier
		}
	}
	return modifiers
}
