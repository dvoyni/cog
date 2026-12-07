//go:build amd64 || arm64

package platformnative

import (
	"math"
	"slices"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/dbus"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xkb"
)

// waylandTextInputVersion is the highest version of
// zwp_text_input_manager_v3 the plugin binds.
const waylandTextInputVersion = 1

// waylandHeldKeyCount is how many keys IBus may hold unanswered at once
// before the oldest is forgotten: far more than a key's answer leaves room
// for in InputMethodTimeout.
const waylandHeldKeyCount = 64

// waylandText is what the connection keeps of text input: the windows a
// text field is edited in, IBus's input context and the window it was told
// has the focus, the Compose sequence the keys type, the seat's
// zwp_text_input_v3 and the window it entered, and the keys IBus holds.
//
// Text comes, in this order, from IBus's protocol wherever an IME answers
// on the bus, from text-input-v3 where none does, and from the keys, through
// the plugin's own Compose, wherever nothing holds them.
type waylandText struct {
	// edited are the windows a text field is edited in, as input told them,
	// in the order editing started there.
	edited []waylandEditedWindow
	// inputMethod is IBus's input context, made at start, nil before; it has
	// the focus in focus while focused, as the window with the keyboard's
	// focus has a field edited.
	inputMethod *dbus.InputContext
	focus       platform.Window
	focused     bool
	// compose is the Compose sequence typed by the keys IBus does not hold,
	// over the locale's Compose table, or none where it has none.
	compose xkb.ComposeState
	// manager is zwp_text_input_manager_v3, where the compositor offers it,
	// and proxy the seat's zwp_text_input_v3 made from it; it entered window
	// while entered, and is enabled there while enabled, as IBus is gone.
	manager, proxy wayland.Proxy
	window         platform.Window
	entered        bool
	enabled        bool
	// committed is the text the input method committed over text-input-v3
	// since its last done, which applies it.
	committed []byte
	// held are the keys IBus holds, each at its tag modulo their count, and
	// lastTag the tag given last.
	held    [waylandHeldKeyCount]waylandHeldKey
	lastTag uint64
}

// waylandEditedWindow is a window a text field is edited in, and what the
// input method is given of the field: the rectangle from its cursor to its
// right edge, in window space grown to whole points, and the cursor's
// offset from the field's left edge, where input placed the field.
type waylandEditedWindow struct {
	window              platform.Window
	x, y, width, height int32
	cursor              int
	placed              bool
}

// waylandHeldKey is a key IBus holds, by the tag it was handed with: its
// change, and its keysym, which types its text if IBus lets it through.
type waylandHeldKey struct {
	tag    uint64
	change input.Change
	keysym xkb.Keysym
}

// startText makes IBus's input context, telling c what the IME made of the
// keys, a key held for at most timeout, zero meaning 200 ms, and reads the
// locale's Compose table, where it has one.
func (c *waylandConnection) startText(timeout time.Duration) {
	c.text.inputMethod = dbus.NewInputContext(timeout, waylandInputMethod{connection: c})
	if table, err := xkb.LoadComposeTable(xkb.ComposeLocale()); err == nil {
		c.text.compose = xkb.NewComposeState(table)
	}
}

// stopText closes IBus's input context and destroys the seat's text input
// and its manager.
func (c *waylandConnection) stopText() {
	text := &c.text
	if text.inputMethod != nil {
		text.inputMethod.Close()
	}
	if text.proxy != 0 {
		wayland.DestroyTextInput(text.proxy)
	}
	if text.manager != 0 {
		wayland.DestroyTextInputManager(text.manager)
	}
}

// bindTextInput asks the text input manager for the seat's text input, once
// the compositor announced both.
func (c *waylandConnection) bindTextInput() {
	text := &c.text
	if text.manager != 0 && c.seat != 0 && text.proxy == 0 {
		text.proxy = wayland.GetTextInput(text.manager, c.seat)
		wayland.Listen(text.proxy, waylandTextInputTag)
	}
}

// setEdited keeps whether a text field is edited in window, and has IBus
// and the text input follow.
func (c *waylandConnection) setEdited(window platform.Window, edited bool) {
	text := &c.text
	index := text.findEdited(window)
	switch {
	case edited && index < 0:
		text.edited = append(text.edited, waylandEditedWindow{window: window})
	case !edited && index >= 0:
		text.edited = slices.Delete(text.edited, index, index+1)
	}
	c.followText()
}

// setEditedArea keeps where the field edited in window lies, area in
// window space with cursor its cursor's offset from area's left edge, and
// gives it to IBus and to the text input where they serve window.
func (c *waylandConnection) setEditedArea(window platform.Window, area platform.Rect, cursor int) {
	text := &c.text
	index := text.findEdited(window)
	if index < 0 {
		return
	}
	edited := &text.edited[index]
	left := float64(area.X) + float64(cursor)
	edited.x = int32(math.Floor(left))
	edited.y = int32(math.Floor(float64(area.Y)))
	edited.width = int32(math.Ceil(float64(area.X+area.Width))) - edited.x
	edited.height = int32(math.Ceil(float64(area.Y+area.Height))) - edited.y
	edited.cursor = cursor
	edited.placed = true
	if text.focused && text.focus == window {
		text.inputMethod.SetCursorLocation(edited.x, edited.y, edited.width, edited.height, true)
	}
	if text.enabled && text.window == window {
		wayland.SetTextInputCursorRectangle(text.proxy, edited.x, edited.y, edited.width, edited.height)
		wayland.CommitTextInput(text.proxy)
	}
}

// pollInputMethod reads what IBus sent and reports what it made of the
// keys, and has the text input follow where IBus is found gone.
func (c *waylandConnection) pollInputMethod() {
	if c.text.inputMethod == nil {
		return
	}
	c.text.inputMethod.Poll()
	c.followText()
}

// followText has IBus follow the focus: it has the focus while the window
// with the keyboard's focus has a field edited, given where the field lies,
// and starting the Compose sequence afresh as the focus moves. Then it
// enables the text input in the window it entered where IBus has the focus
// there and is gone, and disables it otherwise.
func (c *waylandConnection) followText() {
	text := &c.text
	if text.inputMethod == nil {
		return
	}
	index := -1
	if c.keyboard.focused {
		index = text.findEdited(c.keyboard.window)
	}
	if text.focused && (index < 0 || text.focus != c.keyboard.window) {
		text.inputMethod.FocusOut()
		text.focused = false
		text.compose.Reset()
	}
	if index >= 0 && !text.focused {
		if edited := &text.edited[index]; edited.placed {
			text.inputMethod.SetCursorLocation(edited.x, edited.y, edited.width, edited.height, true)
		}
		text.inputMethod.FocusIn()
		text.focus = c.keyboard.window
		text.focused = true
		text.compose.Reset()
	}
	enable := text.proxy != 0 && text.entered && text.focused && text.focus == text.window && text.inputMethod.Gone()
	if enable == text.enabled {
		return
	}
	text.enabled = enable
	if !enable {
		wayland.DisableTextInput(text.proxy)
		wayland.CommitTextInput(text.proxy)
		return
	}
	wayland.EnableTextInput(text.proxy)
	if edited := &text.edited[index]; edited.placed {
		wayland.SetTextInputCursorRectangle(text.proxy, edited.x, edited.y, edited.width, edited.height)
	}
	wayland.CommitTextInput(text.proxy)
}

// decodeTextInput handles an event of the text input: it follows the
// surface it entered, keeps the text the input method commits, and types it
// at done. The preedit goes undrawn, and nothing is deleted around the
// cursor, as the plugin gives the input method no text around it.
func (c *waylandConnection) decodeTextInput(event *wayland.Event) {
	text := &c.text
	switch event.Opcode {
	case wayland.TextInputEnter:
		if index := c.findWindowBySurface(event.Object(0)); index >= 0 {
			text.window = c.windows[index].window
			text.entered = true
			text.enabled = false
			c.followText()
		}
	case wayland.TextInputLeave:
		text.entered = false
		text.enabled = false
	case wayland.TextInputCommitString:
		text.committed = append(text.committed[:0], event.Bytes(0)...)
	case wayland.TextInputDone:
		if text.entered {
			c.typeText(text.window, text.committed)
		}
		text.committed = text.committed[:0]
	}
}

// reportKey reports change, a key of evdev code going down or up in the
// window with the keyboard's focus, with the text it types: where IBus holds
// it, once IBus lets it through, typing its keysym's text, and otherwise at
// once, typing its text through the Compose sequence.
func (c *waylandConnection) reportKey(change input.Change, code uint32) {
	keyboard := &c.keyboard
	text := &c.text
	// IBus takes the real modifiers in force, which the keymap resolves the
	// mask to, and are the mask's low byte with none.
	keysym := xkb.NoSymbol
	state := keyboard.effective & 0xFF
	if keyboard.keymap != nil {
		keysym = keyboard.keymap.Keysym(code+8, keyboard.layout, keyboard.effective)
		state = keyboard.keymap.RealModifiers(keyboard.effective)
	}
	if text.inputMethod != nil {
		if !change.Pressed {
			state |= dbus.ReleaseMask
		}
		tag := text.lastTag + 1
		if text.inputMethod.ProcessKeyEvent(tag, uint32(keysym), code, state) {
			text.lastTag = tag
			text.held[tag%waylandHeldKeyCount] = waylandHeldKey{tag: tag, change: change, keysym: keysym}
			return
		}
	}
	keyboard.appendInput(change)
	c.typeKey(change, keysym, true)
}

// typeKey types the text of change, a key going down in a window where a
// text field is edited, with no Control held: through the Compose sequence
// where composes is set, which drops the text of a key in a sequence, or
// replaces it with the sequence's once composed, and otherwise keysym's
// character, unless it is a control one, as Backspace and Enter type.
func (c *waylandConnection) typeKey(change input.Change, keysym xkb.Keysym, composes bool) {
	text := &c.text
	if !change.Pressed || change.Modifiers&input.ModifierControl != 0 || text.findEdited(change.Window) < 0 {
		return
	}
	if composes && text.compose.Feed(keysym) {
		switch text.compose.Status() {
		case xkb.ComposeComposing, xkb.ComposeCancelled:
			return
		case xkb.ComposeComposed:
			for _, char := range text.compose.Text() {
				c.typeChar(change.Window, char)
			}
			return
		}
	}
	c.typeChar(change.Window, xkb.KeysymRune(keysym))
}

// typeText reports each character of committed typed in window, where a
// text field is edited there.
func (c *waylandConnection) typeText(window platform.Window, committed []byte) {
	if c.text.findEdited(window) < 0 {
		return
	}
	for _, char := range string(committed) {
		c.typeChar(window, char)
	}
}

// typeChar reports char typed in window, unless it is none or a control
// character, as Backspace and Enter type.
func (c *waylandConnection) typeChar(window platform.Window, char rune) {
	if char >= ' ' && char != 0x7F {
		c.keyboard.appendInput(input.Change{Kind: input.ChangeText, Window: window, Char: char})
	}
}

// findEdited answers the index in edited of window, or -1.
func (t *waylandText) findEdited(window platform.Window) int {
	for index := range t.edited {
		if t.edited[index].window == window {
			return index
		}
	}
	return -1
}

// waylandInputMethod is told, from IBus's input context's Poll, what the IME
// made of the keys, and reports it over connection as the keyboard's input
// changes.
type waylandInputMethod struct{ connection *waylandConnection }

// Key reports the key IBus held as tag, which it lets through, with the
// text its keysym types, the IME having passed the Compose sequence over.
// A key held so long that its place was given another is forgotten, and so
// is one of a window closed since.
func (m waylandInputMethod) Key(tag uint64) {
	c := m.connection
	held := &c.text.held[tag%waylandHeldKeyCount]
	if held.tag != tag || c.findWindow(held.change.Window) < 0 {
		return
	}
	c.keyboard.appendInput(held.change)
	c.typeKey(held.change, held.keysym, false)
}

// ForwardKey reports the key the IME hands back, of evdev keycode, in the
// window with the keyboard's focus, with the modifiers in force, and the
// text keyval types.
func (m waylandInputMethod) ForwardKey(keyval, keycode, state uint32) {
	c := m.connection
	keyboard := &c.keyboard
	if !keyboard.focused {
		return
	}
	change := input.Change{Kind: input.ChangeKey, Window: keyboard.window, Key: evdevKey(keycode), Pressed: state&dbus.ReleaseMask == 0, Modifiers: keyboard.modifiers()}
	if change.Key != input.KeyUnknown {
		keyboard.appendInput(change)
	}
	c.typeKey(change, xkb.Keysym(keyval), false)
}

// CommitText types the text the IME commits in the window IBus has the
// focus in.
func (m waylandInputMethod) CommitText(committed []byte) {
	c := m.connection
	if c.text.focused {
		c.typeText(c.text.focus, committed)
	}
}
