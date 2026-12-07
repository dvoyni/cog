//go:build amd64 || arm64

package platformnative

import (
	"slices"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xkb"
	"golang.org/x/sys/unix"
)

// The real modifiers' bits in a modifiers mask, as XKB numbers them, which
// tell the modifiers in force where the keyboard has no keymap: Mod1 is Alt,
// Mod2 Num Lock and Mod4 Super, as in the usual keymaps.
const (
	xkbShift   uint32 = 1 << 0
	xkbLock    uint32 = 1 << 1
	xkbControl uint32 = 1 << 2
	xkbMod1    uint32 = 1 << 3
	xkbMod2    uint32 = 1 << 4
	xkbMod4    uint32 = 1 << 6
)

// waylandKeyboard is what the connection keeps of the seat's wl_keyboard:
// its keymap and the modifiers and layout in force, the window with its
// focus, the key repeating, the labels of the layout in force, and the
// input changes decoded that no AppendChanges has taken yet.
type waylandKeyboard struct {
	// proxy is the wl_keyboard, 0 while the seat has none.
	proxy wayland.Proxy
	// keymap is the keymap the compositor sent last, nil before one.
	keymap *xkb.Keymap
	// effective is the modifiers in force, depressed, latched or locked,
	// locked those locked, and layout the keymap's layout in force, as
	// wl_keyboard.modifiers told them last.
	effective, locked, layout uint32
	// window is the window with the keyboard's focus, while focused.
	window  platform.Window
	focused bool
	repeat  waylandRepeat
	// compositorRepeats is whether the compositor sends each repeat itself,
	// as a key marked repeated, as wl_keyboard does from its version 10, so
	// that the pump counts none.
	compositorRepeats bool
	labels            [input.KeyMouseLeft]rune
	// changes are the input changes decoded since AppendChanges last took
	// them, and collected whether it has run once: until it has, nothing is
	// kept.
	changes   []input.Change
	collected bool
}

// waylandRepeat is how the keyboard repeats the key held: rate times a
// second, none at 0, after delay, as wl_keyboard.repeat_info told them, and
// the key repeating, KeyUnknown for none, whose next repeat falls due at
// next.
type waylandRepeat struct {
	rate  int32
	delay time.Duration
	key   input.Key
	next  time.Time
}

// decodeKeyboard handles an event of the keyboard's: it reads the keymap,
// follows the focus, the modifiers, the layout and the repeat's rate, and
// adds the changes they make to the input changes, and the focus's to the
// window changes.
func (c *waylandConnection) decodeKeyboard(event *wayland.Event) {
	switch event.Opcode {
	case wayland.KeyboardKeymap:
		c.readKeymap(event.Uint(0), int(event.Int(1)), event.Uint(2))
	case wayland.KeyboardEnter:
		c.enterKeyboard(event.Object(1))
	case wayland.KeyboardLeave:
		c.leaveKeyboard()
	case wayland.KeyboardKey:
		c.pressKey(event.Uint(2), event.Uint(3), time.Now())
	case wayland.KeyboardModifiers:
		c.setModifiers(event.Uint(1), event.Uint(2), event.Uint(3), event.Uint(4))
	case wayland.KeyboardRepeatInfo:
		c.setRepeatInfo(event.Int(0), event.Int(1))
	}
}

// followCapabilities asks the seat for its keyboard where capabilities says
// it has one and the connection holds none, and releases the one it holds
// where the seat has none any more, its focus lost, and follows its pointer
// alike.
func (c *waylandConnection) followCapabilities(capabilities uint32) {
	c.followPointer(capabilities)
	keyboard := &c.keyboard
	hasKeyboard := capabilities&wayland.SeatCapabilityKeyboard != 0
	switch {
	case hasKeyboard && keyboard.proxy == 0:
		keyboard.proxy = wayland.GetKeyboard(c.seat)
		keyboard.compositorRepeats = wayland.Version(keyboard.proxy) >= 10
		wayland.Listen(keyboard.proxy, waylandKeyboardTag)
	case !hasKeyboard && keyboard.proxy != 0:
		c.leaveKeyboard()
		wayland.ReleaseKeyboard(keyboard.proxy)
		keyboard.proxy = 0
	}
}

// readKeymap reads the keymap the compositor sent in fd, size bytes in
// format, which none but libxkbcommon's text one is, and closes fd. A
// keymap of no format leaves the keyboard with none, and one that cannot be
// read keeps the one before. It reports the layout changed where the labels
// changed.
func (c *waylandConnection) readKeymap(format uint32, fd int, size uint32) {
	defer unix.Close(fd)
	keyboard := &c.keyboard
	if format != wayland.KeymapFormatXKBV1 {
		keyboard.keymap = nil
	} else if text, err := unix.Mmap(fd, 0, int(size), unix.PROT_READ, unix.MAP_PRIVATE); err == nil {
		if keymap, err := xkb.ReadKeymap(text); err == nil {
			keyboard.keymap = keymap
		}
		unix.Munmap(text)
	}
	keyboard.relabel()
}

// enterKeyboard gives the keyboard's focus to the window of surface, taking
// it from the window that had it, and reports both. A surface of no window
// open, as one destroyed since, takes nothing. IBus and the text input
// follow the focus.
func (c *waylandConnection) enterKeyboard(surface wayland.Proxy) {
	index := c.findWindowBySurface(surface)
	if index < 0 || c.keyboard.focused && c.keyboard.window == c.windows[index].window {
		return
	}
	c.leaveKeyboard()
	c.keyboard.window, c.keyboard.focused = c.windows[index].window, true
	c.reportFocus(c.keyboard.window, true)
	c.followText()
}

// findWindowBySurface answers the index in windows of the window of
// surface, or -1, as for 0, a surface destroyed since.
func (c *waylandConnection) findWindowBySurface(surface wayland.Proxy) int {
	for index := range c.windows {
		if surface != 0 && c.windows[index].surface == surface {
			return index
		}
	}
	return -1
}

// leaveKeyboard takes the keyboard's focus from the window that has it,
// stopping the repeat, and reports it lost. Input releases the keys held.
// IBus and the text input follow the focus.
func (c *waylandConnection) leaveKeyboard() {
	if !c.keyboard.focused {
		return
	}
	c.keyboard.focused = false
	c.keyboard.repeat.key = input.KeyUnknown
	c.reportFocus(c.keyboard.window, false)
	c.followText()
}

// reportFocus reports window's gain of the keyboard's focus, or its loss, to
// platform and to input.
func (c *waylandConnection) reportFocus(window platform.Window, focused bool) {
	c.changes = append(c.changes, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: window, Focused: focused})
	c.keyboard.appendInput(input.Change{Kind: input.ChangeFocus, Window: window, Focused: focused})
}

// pressKey reports the key of evdev code going down at now in the window
// with the focus, up, or repeating, as state says, with the modifiers in
// force, and the text it types where a text field is edited there, through
// IBus where it holds the key (waylandtext_linux.go). A key cog names none,
// and one with no window focused, reports nothing. A press stops the
// repeat, and starts the key's own where the keymap marks it repeating, the
// rate is not 0 and the compositor counts none; a key the compositor
// repeats is a press, which input tells a repeat from the keys held.
func (c *waylandConnection) pressKey(code, state uint32, now time.Time) {
	keyboard := &c.keyboard
	key := evdevKey(code)
	if !keyboard.focused || key == input.KeyUnknown {
		return
	}
	repeat := &keyboard.repeat
	switch {
	case state == wayland.KeyPressed:
		repeat.key = input.KeyUnknown
		if !keyboard.compositorRepeats && repeat.rate > 0 && keyboard.keymap != nil && keyboard.keymap.Repeats(code+8) {
			repeat.key, repeat.next = key, now.Add(repeat.delay)
		}
	case state == wayland.KeyReleased && key == repeat.key:
		repeat.key = input.KeyUnknown
	}
	c.reportKey(input.Change{Kind: input.ChangeKey, Window: keyboard.window, Key: key, Pressed: state != wayland.KeyReleased, Modifiers: keyboard.modifiers()}, code)
}

// setModifiers keeps the modifiers depressed, latched and locked, and the
// keymap's layout group, and reports the layout changed where the labels
// changed with it.
func (c *waylandConnection) setModifiers(depressed, latched, locked, group uint32) {
	keyboard := &c.keyboard
	keyboard.effective, keyboard.locked = depressed|latched|locked, locked
	if group != keyboard.layout {
		keyboard.layout = group
		keyboard.relabel()
	}
}

// setRepeatInfo keeps the repeat's rate a second and its delay in
// milliseconds. A rate of 0 stops the repeat.
func (c *waylandConnection) setRepeatInfo(rate, delay int32) {
	repeat := &c.keyboard.repeat
	repeat.rate, repeat.delay = max(rate, 0), time.Duration(max(delay, 0))*time.Millisecond
	if repeat.rate == 0 {
		repeat.key = input.KeyUnknown
	}
}

// countRepeats reports each repeat of the key repeating that fell due by
// now as its press, with the modifiers in force and the text it types, as
// the pump counts them.
func (c *waylandConnection) countRepeats(now time.Time) {
	keyboard := &c.keyboard
	repeat := &keyboard.repeat
	if repeat.key == input.KeyUnknown {
		return
	}
	period := time.Second / time.Duration(repeat.rate)
	for ; !repeat.next.After(now); repeat.next = repeat.next.Add(period) {
		c.reportKey(input.Change{Kind: input.ChangeKey, Window: keyboard.window, Key: repeat.key, Pressed: true, Modifiers: keyboard.modifiers()}, uint32(keyEvdevCodes[repeat.key]))
	}
}

// forget forgets window, closed: it takes the focus from it, stopping the
// repeat, with nothing reported, and drops the changes it had yet to report.
func (k *waylandKeyboard) forget(window platform.Window) {
	if k.focused && k.window == window {
		k.focused = false
		k.repeat.key = input.KeyUnknown
	}
	k.changes = slices.DeleteFunc(k.changes, func(change input.Change) bool {
		return change.Kind != input.ChangeLayout && change.Window == window
	})
}

// appendInput keeps change for the next AppendChanges, once one has run.
func (k *waylandKeyboard) appendInput(change input.Change) {
	if k.collected {
		k.changes = append(k.changes, change)
	}
}

// appendChanges appends the input changes decoded since its last call to
// changes, and answers it.
func (k *waylandKeyboard) appendChanges(changes []input.Change) []input.Change {
	changes = append(changes, k.changes...)
	k.changes = k.changes[:0]
	k.collected = true
	return changes
}

// modifiers answers the modifiers in force: those the keymap resolves the
// masks to, or with no keymap the real modifiers' usual meanings. Caps Lock
// and Num Lock are in force while locked.
func (k *waylandKeyboard) modifiers() input.Modifiers {
	real, capsLock, numLock := k.effective, k.locked&xkbLock != 0, k.locked&xkbMod2 != 0
	if k.keymap != nil {
		real = k.keymap.RealModifiers(k.effective)
		capsLock, numLock = k.keymap.CapsLock(k.locked), k.keymap.NumLock(k.locked)
	}
	var modifiers input.Modifiers
	for _, pair := range [...]struct {
		in       bool
		modifier input.Modifiers
	}{
		{real&xkbShift != 0, input.ModifierShift},
		{real&xkbControl != 0, input.ModifierControl},
		{real&xkbMod1 != 0, input.ModifierAlt},
		{real&xkbMod4 != 0, input.ModifierSuper},
		{capsLock, input.ModifierCapsLock},
		{numLock, input.ModifierNumLock},
	} {
		if pair.in {
			modifiers |= pair.modifier
		}
	}
	return modifiers
}

// relabel reads the label of every keyboard key in the keymap's layout in
// force, none with no keymap, and reports the layout changed where they
// differ from those before.
func (k *waylandKeyboard) relabel() {
	before := k.labels
	k.labels = [input.KeyMouseLeft]rune{}
	if k.keymap != nil {
		for key, code := range keyEvdevCodes {
			if code != 0 {
				k.labels[key] = k.keymap.Label(uint32(code)+8, k.layout)
			}
		}
	}
	if k.labels != before {
		k.appendInput(input.Change{Kind: input.ChangeLayout})
	}
}

// label answers key's label in the layout in force, 0 for none and for a
// key that is none of the keyboard's.
func (k *waylandKeyboard) label(key input.Key) rune {
	if key >= input.KeyMouseLeft {
		return 0
	}
	return k.labels[key]
}
