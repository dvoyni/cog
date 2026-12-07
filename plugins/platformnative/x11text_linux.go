//go:build amd64 || arm64

package platformnative

import (
	"math"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// setEdited keeps whether a text field is edited in window, and has IBus
// follow.
func (c *x11Connection) setEdited(window platform.Window, edited bool) {
	c.text.setEdited(window, edited)
	c.followText()
}

// setEditedArea keeps where the field edited in window lies, area in
// window space with cursor its cursor's offset from area's left edge, and
// gives it to IBus where IBus has the focus in window.
func (c *x11Connection) setEditedArea(window platform.Window, area platform.Rect, cursor int) {
	c.text.setEditedArea(c, window, area, cursor)
}

// pollInputMethod reads what IBus sent and reports what it made of the
// keys, and has IBus follow the focus and the field's window where it
// moved.
func (c *x11Connection) pollInputMethod() {
	c.text.pollInputMethod()
	c.followText()
}

// followText has IBus follow the keyboard's focus (linuxText.follow).
func (c *x11Connection) followText() {
	focus, focused := c.keyboardFocus()
	c.text.follow(c, focus, focused)
}

// reportKey reports change, the key of event, with the text it types
// (linuxText's reportKey): its keysym in the group and with the real
// modifiers event's state holds, the server's before the key, which IBus
// is given too.
func (c *x11Connection) reportKey(change input.Change, event x11.KeyEvent) {
	state := uint32(event.State)
	keysym := c.keyboard.keymap.Keysym(uint32(event.Keycode), state>>13&3, state&0xFF)
	c.text.reportKey(c, change, keysym, uint32(event.Keycode)-8, state&0xFF)
}

// appendInput keeps change for the next AppendChanges.
func (c *x11Connection) appendInput(change input.Change) {
	c.inputChanges = append(c.inputChanges, change)
}

// isOpen answers whether window is open.
func (c *x11Connection) isOpen(window platform.Window) bool { return c.findWindow(window) >= 0 }

// keyboardFocus answers the window with the keyboard's focus, as last
// reported, and whether one has it.
func (c *x11Connection) keyboardFocus() (platform.Window, bool) {
	for index := range c.windows {
		if c.windows[index].focused {
			return c.windows[index].window, true
		}
	}
	return platform.Window{}, false
}

// forwardedModifiers answers the modifiers state's real modifiers hold in
// force.
func (c *x11Connection) forwardedModifiers(state uint32) input.Modifiers {
	return c.keyboard.modifiers(state)
}

// inputMethodArea answers the field edited in root coordinates, as IBus
// takes it on X11: in pixels at its window's scale, grown to whole pixels,
// from where its window's origin lies on the root, as last told, or in
// window space for a window closed since, whose focus IBus loses at the
// next follow.
func (c *x11Connection) inputMethodArea(edited *linuxEditedWindow) linuxInputMethodArea {
	index := c.findWindow(edited.window)
	if index < 0 {
		return linuxInputMethodArea{x: edited.x, y: edited.y, width: edited.width, height: edited.height}
	}
	open := &c.windows[index]
	scale := float64(open.scale)
	left := math.Floor(float64(edited.x) * scale)
	top := math.Floor(float64(edited.y) * scale)
	right := math.Ceil(float64(edited.x+edited.width) * scale)
	bottom := math.Ceil(float64(edited.y+edited.height) * scale)
	return linuxInputMethodArea{
		x:      int32(open.x) + int32(left),
		y:      int32(open.y) + int32(top),
		width:  int32(right - left),
		height: int32(bottom - top),
	}
}
