//go:build amd64 || arm64

package platformnative

import (
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xkb"
)

// waylandTextInputVersion is the highest version of
// zwp_text_input_manager_v3 the plugin binds.
const waylandTextInputVersion = 1

// waylandText is what the connection keeps of text input: what X11 keeps
// alike (linuxtext_linux.go), and the seat's zwp_text_input_v3 and the
// window it entered.
//
// Text comes, in this order, from IBus's protocol wherever an IME answers
// on the bus, from text-input-v3 where none does, and from the keys, through
// the plugin's own Compose, wherever nothing holds them.
type waylandText struct {
	linuxText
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
}

// startText makes IBus's input context, a key held for at most timeout,
// zero meaning 200 ms, and reads the locale's Compose table, where it has
// one.
func (c *waylandConnection) startText(timeout time.Duration) { c.text.start(c, timeout) }

// stopText closes IBus's input context and destroys the seat's text input
// and its manager.
func (c *waylandConnection) stopText() {
	text := &c.text
	text.stop()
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
	c.text.setEdited(window, edited)
	c.followText()
}

// setEditedArea keeps where the field edited in window lies, area in
// window space with cursor its cursor's offset from area's left edge, and
// gives it to IBus and to the text input where they serve window.
func (c *waylandConnection) setEditedArea(window platform.Window, area platform.Rect, cursor int) {
	text := &c.text
	edited := text.setEditedArea(c, window, area, cursor)
	if edited != nil && text.enabled && text.window == window {
		wayland.SetTextInputCursorRectangle(text.proxy, edited.x, edited.y, edited.width, edited.height)
		wayland.CommitTextInput(text.proxy)
	}
}

// pollInputMethod reads what IBus sent and reports what it made of the
// keys, and has the text input follow where IBus is found gone.
func (c *waylandConnection) pollInputMethod() {
	c.text.pollInputMethod()
	c.followText()
}

// followText has IBus follow the keyboard's focus (linuxText.follow). Then
// it enables the text input in the window it entered where IBus has the
// focus there and is gone, and disables it otherwise.
func (c *waylandConnection) followText() {
	text := &c.text
	edited := text.follow(c, c.keyboard.window, c.keyboard.focused)
	enable := edited != nil && text.proxy != 0 && text.entered && text.focus == text.window && text.inputMethod.Gone()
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
	if edited.placed {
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
			text.typeText(c, text.window, text.committed)
		}
		text.committed = text.committed[:0]
	}
}

// reportKey reports change, a key of evdev code going down or up in the
// window with the keyboard's focus, with the text it types (linuxText's
// reportKey). IBus takes the real modifiers in force, which the keymap
// resolves the mask to, and are the mask's low byte with none.
func (c *waylandConnection) reportKey(change input.Change, code uint32) {
	keyboard := &c.keyboard
	keysym := xkb.NoSymbol
	state := keyboard.effective & 0xFF
	if keyboard.keymap != nil {
		keysym = keyboard.keymap.Keysym(code+8, keyboard.layout, keyboard.effective)
		state = keyboard.keymap.RealModifiers(keyboard.effective)
	}
	c.text.reportKey(c, change, keysym, code, state)
}

// appendInput keeps change for the next AppendChanges, once one has run.
func (c *waylandConnection) appendInput(change input.Change) { c.keyboard.appendInput(change) }

// isOpen answers whether window is open.
func (c *waylandConnection) isOpen(window platform.Window) bool { return c.findWindow(window) >= 0 }

// keyboardFocus answers the window with the keyboard's focus, and whether
// one has it.
func (c *waylandConnection) keyboardFocus() (platform.Window, bool) {
	return c.keyboard.window, c.keyboard.focused
}

// forwardedModifiers answers the modifiers in force, as wl_keyboard told
// them last.
func (c *waylandConnection) forwardedModifiers(uint32) input.Modifiers { return c.keyboard.modifiers() }

// inputMethodArea answers the field edited, relative to its window, in
// window space, as IBus takes it on Wayland.
func (c *waylandConnection) inputMethodArea(edited *linuxEditedWindow) linuxInputMethodArea {
	return linuxInputMethodArea{x: edited.x, y: edited.y, width: edited.width, height: edited.height, relative: true}
}
