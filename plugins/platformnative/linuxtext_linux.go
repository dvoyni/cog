//go:build amd64 || arm64

package platformnative

import (
	"math"
	"slices"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/dbus"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xkb"
)

// linuxHeldKeyCount is how many keys IBus may hold unanswered at once
// before the oldest is forgotten: far more than a key's answer leaves room
// for in InputMethodTimeout.
const linuxHeldKeyCount = 64

// linuxText is what X11 and Wayland alike keep of text input: the windows a
// text field is edited in, IBus's input context, the window it was told has
// the focus and the place it was given for its candidates, the Compose
// sequence the keys type, and the keys IBus holds.
//
// Text comes from IBus's protocol wherever an IME answers on the bus, and
// from the keys, through the plugin's own Compose, wherever nothing holds
// them. Wayland's text-input-v3 is its own (waylandtext_linux.go).
//
// Its calls take system, the window system the text is typed in.
type linuxText struct {
	// edited are the windows a text field is edited in, as input told them,
	// in the order editing started there.
	edited []linuxEditedWindow
	// inputMethod is IBus's input context, made at start, nil before; it has
	// the focus in focus while focused, as the window with the keyboard's
	// focus has a field edited, and area is the place it was given last for
	// its candidates, once areaGiven.
	inputMethod *dbus.InputContext
	focus       platform.Window
	focused     bool
	area        linuxInputMethodArea
	areaGiven   bool
	// compose is the Compose sequence typed by the keys IBus does not hold,
	// over the locale's Compose table, or none where it has none.
	compose xkb.ComposeState
	// held are the keys IBus holds, each at its tag modulo their count, and
	// lastTag the tag given last.
	held    [linuxHeldKeyCount]linuxHeldKey
	lastTag uint64
}

// linuxTextSystem is what text input needs of the window system it is typed
// in, X11's connection or Wayland's.
type linuxTextSystem interface {
	// appendInput keeps change, a key or a character typed, for the input
	// source's next AppendChanges.
	appendInput(change input.Change)
	// isOpen answers whether window is open.
	isOpen(window platform.Window) bool
	// keyboardFocus answers the window with the keyboard's focus, and
	// whether one has it.
	keyboardFocus() (platform.Window, bool)
	// forwardedModifiers answers the modifiers in force as the IME hands back
	// a key with state, the real modifiers IBus was given with it.
	forwardedModifiers(state uint32) input.Modifiers
	// inputMethodArea answers the place IBus is given for its candidates of
	// edited, the field edited in a window open.
	inputMethodArea(edited *linuxEditedWindow) linuxInputMethodArea
}

// linuxEditedWindow is a window a text field is edited in, and what the
// input method is given of the field: the rectangle from its cursor to its
// right edge, in window space grown to whole points, and the cursor's
// offset from the field's left edge, where input placed the field.
type linuxEditedWindow struct {
	window              platform.Window
	x, y, width, height int32
	cursor              int
	placed              bool
}

// linuxInputMethodArea is the place IBus is given for its candidates: a
// rectangle in root coordinates, or relative to the window where relative
// is set.
type linuxInputMethodArea struct {
	x, y, width, height int32
	relative            bool
}

// linuxHeldKey is a key IBus holds, by the tag it was handed with: its
// change, and its keysym, which types its text if IBus lets it through.
type linuxHeldKey struct {
	tag    uint64
	change input.Change
	keysym xkb.Keysym
}

// start makes IBus's input context, telling t what the IME made of the keys
// typed in system, a key held for at most timeout, zero meaning 200 ms, and
// reads the locale's Compose table, where it has one.
func (t *linuxText) start(system linuxTextSystem, timeout time.Duration) {
	t.inputMethod = dbus.NewInputContext(timeout, linuxInputMethod{text: t, system: system})
	if table, err := xkb.LoadComposeTable(xkb.ComposeLocale()); err == nil {
		t.compose = xkb.NewComposeState(table)
	}
}

// stop closes IBus's input context.
func (t *linuxText) stop() {
	if t.inputMethod != nil {
		t.inputMethod.Close()
	}
}

// setEdited keeps whether a text field is edited in window. The system has
// IBus follow after.
func (t *linuxText) setEdited(window platform.Window, edited bool) {
	index := t.findEdited(window)
	switch {
	case edited && index < 0:
		t.edited = append(t.edited, linuxEditedWindow{window: window})
	case !edited && index >= 0:
		t.edited = slices.Delete(t.edited, index, index+1)
	}
}

// setEditedArea keeps where the field edited in window lies, area in
// window space with cursor its cursor's offset from area's left edge, gives
// it to IBus where IBus has the focus in window, and answers it, or nil
// where no field is edited in window.
func (t *linuxText) setEditedArea(system linuxTextSystem, window platform.Window, area platform.Rect, cursor int) *linuxEditedWindow {
	index := t.findEdited(window)
	if index < 0 {
		return nil
	}
	edited := &t.edited[index]
	left := float64(area.X) + float64(cursor)
	edited.x = int32(math.Floor(left))
	edited.y = int32(math.Floor(float64(area.Y)))
	edited.width = int32(math.Ceil(float64(area.X+area.Width))) - edited.x
	edited.height = int32(math.Ceil(float64(area.Y+area.Height))) - edited.y
	edited.cursor = cursor
	edited.placed = true
	t.place(system)
	return edited
}

// pollInputMethod reads what IBus sent and reports what it made of the
// keys. The system has IBus follow after, as it may be found gone.
func (t *linuxText) pollInputMethod() {
	if t.inputMethod != nil {
		t.inputMethod.Poll()
	}
}

// follow has IBus follow the focus: it has the focus while window, with the
// keyboard's focus where focused is, has a field edited, given where the
// field lies, and starting the Compose sequence afresh as the focus moves.
// While it has the focus, the field's place is given again where it moved,
// as with its window. It answers the field IBus has the focus in, or nil.
func (t *linuxText) follow(system linuxTextSystem, window platform.Window, focused bool) *linuxEditedWindow {
	if t.inputMethod == nil {
		return nil
	}
	index := -1
	if focused {
		index = t.findEdited(window)
	}
	if t.focused && (index < 0 || t.focus != window) {
		t.inputMethod.FocusOut()
		t.focused = false
		t.compose.Reset()
	}
	if index < 0 {
		return nil
	}
	if !t.focused {
		t.focus = window
		t.focused = true
		t.place(system)
		t.inputMethod.FocusIn()
		t.compose.Reset()
	} else {
		t.place(system)
	}
	return &t.edited[index]
}

// place gives IBus the place of the field it has the focus in, where input
// placed it, unless IBus was given that place last.
func (t *linuxText) place(system linuxTextSystem) {
	if !t.focused {
		return
	}
	index := t.findEdited(t.focus)
	if index < 0 || !t.edited[index].placed {
		return
	}
	area := system.inputMethodArea(&t.edited[index])
	if t.areaGiven && area == t.area {
		return
	}
	t.area = area
	t.areaGiven = true
	t.inputMethod.SetCursorLocation(area.x, area.y, area.width, area.height, area.relative)
}

// reportKey reports change, a key going down or up in the window with the
// keyboard's focus, of evdev code, typing keysym with state, the real
// modifiers in force before it, with the text it types: where IBus holds
// it, once IBus lets it through, typing its keysym's text, and otherwise at
// once, typing its text through the Compose sequence.
func (t *linuxText) reportKey(system linuxTextSystem, change input.Change, keysym xkb.Keysym, code, state uint32) {
	if t.inputMethod != nil {
		if !change.Pressed {
			state |= dbus.ReleaseMask
		}
		tag := t.lastTag + 1
		if t.inputMethod.ProcessKeyEvent(tag, uint32(keysym), code, state) {
			t.lastTag = tag
			t.held[tag%linuxHeldKeyCount] = linuxHeldKey{tag: tag, change: change, keysym: keysym}
			return
		}
	}
	system.appendInput(change)
	t.typeKey(system, change, keysym, true)
}

// typeKey types the text of change, a key going down in a window where a
// text field is edited, with no Control held: through the Compose sequence
// where composes is set, which drops the text of a key in a sequence, or
// replaces it with the sequence's once composed, and otherwise keysym's
// character, unless it is a control one, as Backspace and Enter type.
func (t *linuxText) typeKey(system linuxTextSystem, change input.Change, keysym xkb.Keysym, composes bool) {
	if !change.Pressed || change.Modifiers&input.ModifierControl != 0 || t.findEdited(change.Window) < 0 {
		return
	}
	if composes && t.compose.Feed(keysym) {
		switch t.compose.Status() {
		case xkb.ComposeComposing, xkb.ComposeCancelled:
			return
		case xkb.ComposeComposed:
			for _, char := range t.compose.Text() {
				t.typeChar(system, change.Window, char)
			}
			return
		}
	}
	t.typeChar(system, change.Window, xkb.KeysymRune(keysym))
}

// typeText reports each character of committed typed in window, where a
// text field is edited there.
func (t *linuxText) typeText(system linuxTextSystem, window platform.Window, committed []byte) {
	if t.findEdited(window) < 0 {
		return
	}
	for _, char := range string(committed) {
		t.typeChar(system, window, char)
	}
}

// typeChar reports char typed in window, unless it is none or a control
// character, as Backspace and Enter type.
func (t *linuxText) typeChar(system linuxTextSystem, window platform.Window, char rune) {
	if char >= ' ' && char != 0x7F {
		system.appendInput(input.Change{Kind: input.ChangeText, Window: window, Char: char})
	}
}

// findEdited answers the index in edited of window, or -1.
func (t *linuxText) findEdited(window platform.Window) int {
	for index := range t.edited {
		if t.edited[index].window == window {
			return index
		}
	}
	return -1
}

// linuxInputMethod is told, from IBus's input context's Poll, what the IME
// made of the keys typed in system, and reports it there as the keyboard's
// input changes.
type linuxInputMethod struct {
	text   *linuxText
	system linuxTextSystem
}

// Key reports the key IBus held as tag, which it lets through, with the
// text its keysym types, the IME having passed the Compose sequence over.
// A key held so long that its place was given another is forgotten, and so
// is one of a window closed since.
func (m linuxInputMethod) Key(tag uint64) {
	t := m.text
	held := &t.held[tag%linuxHeldKeyCount]
	if held.tag != tag || !m.system.isOpen(held.change.Window) {
		return
	}
	m.system.appendInput(held.change)
	t.typeKey(m.system, held.change, held.keysym, false)
}

// ForwardKey reports the key the IME hands back, of evdev keycode, in the
// window with the keyboard's focus, with the modifiers in force, and the
// text keyval types.
func (m linuxInputMethod) ForwardKey(keyval, keycode, state uint32) {
	window, focused := m.system.keyboardFocus()
	if !focused {
		return
	}
	change := input.Change{Kind: input.ChangeKey, Window: window, Key: evdevKey(keycode), Pressed: state&dbus.ReleaseMask == 0, Modifiers: m.system.forwardedModifiers(state &^ dbus.ReleaseMask)}
	if change.Key != input.KeyUnknown {
		m.system.appendInput(change)
	}
	m.text.typeKey(m.system, change, xkb.Keysym(keyval), false)
}

// CommitText types the text the IME commits in the window IBus has the
// focus in.
func (m linuxInputMethod) CommitText(committed []byte) {
	if t := m.text; t.focused {
		t.typeText(m.system, t.focus, committed)
	}
}
