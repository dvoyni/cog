//go:build amd64 || arm64

package platformnative

import (
	"unsafe"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// madeTextInput is the compositor's text input the driver makes events of,
// as the compositor follows it: the plugin it last made one for, and the
// window it entered, while entered, which the compositor knows before the
// client decodes a thing. It also holds the arguments of the event made
// last and the text of a commit_string, a C string, made once, so that
// making one allocates nothing.
var madeTextInput struct {
	plugin    *Plugin
	window    platform.Window
	entered   bool
	arguments [3]uint64
	text      [256]byte
}

// MakeWaylandText feeds p's dispatcher what the compositor sends as an input
// method commits text in window over text-input-v3: the keyboard's enter of
// window first where its focus is elsewhere, the text input's enter of
// window's surface where it entered none or another, then commit_string of
// text and done. The compositor sends the commit only once the plugin has
// enabled its text input, after it found no IME on the bus, so it first
// decodes what the dispatcher buffered and polls p's IBus until it is found
// or gone, which reports the keys it held meanwhile, as p's pump would. It
// answers whether window is open in p, ErrInputMethodFound where an IME
// answers on the bus, so the compositor sends no commit over text-input-v3,
// and why the text could not be made.
func MakeWaylandText(p *Plugin, window platform.Window, text string) (bool, error) {
	connection := &p.native.wayland
	index := connection.findWindow(window)
	if index < 0 {
		return false, nil
	}
	if len(text)+1 > len(madeTextInput.text) {
		return true, ErrTextTooLong
	}
	if !connection.keyboard.focused || connection.keyboard.window != window {
		MakeWaylandFocus(p, window, true)
	}
	connection.decode()
	switch found, err := settleInputMethod(connection, &connection.text.linuxText); {
	case err != nil:
		return true, err
	case found:
		return true, ErrInputMethodFound
	}
	if madeTextInput.plugin != p || !madeTextInput.entered || madeTextInput.window != window {
		dispatchTextInputEvent(connection, wayland.TextInputEnter, uint64(connection.windows[index].surface))
		madeTextInput.plugin = p
		madeTextInput.window = window
		madeTextInput.entered = true
	}
	copy(madeTextInput.text[:], text)
	madeTextInput.text[len(text)] = 0
	dispatchTextInputEvent(connection, wayland.TextInputCommitString, uint64(uintptr(unsafe.Pointer(&madeTextInput.text))))
	dispatchTextInputEvent(connection, wayland.TextInputDone, 0)
	return true, nil
}

// dispatchTextInputEvent feeds the dispatcher the zwp_text_input_v3 event
// opcode with arguments, as libwayland calls it as the compositor sends it
// to the seat's text input: no client can make the compositor send it, and
// weston and WSLg offer no text-input-v3.
func dispatchTextInputEvent(connection *waylandConnection, opcode uint32, arguments ...uint64) {
	copy(madeTextInput.arguments[:], arguments)
	wayland.Dispatch(waylandTextInputTag, uintptr(connection.text.proxy), uintptr(opcode),
		wayland.TextInputInterface.Event(opcode), uintptr(unsafe.Pointer(&madeTextInput.arguments)))
}

// WaylandTextInput answers whether p's text input is on in window, as a
// text field is edited there, and the area p gave the input method there,
// IBus or the compositor's text input (readTextInput), and whether window
// is open in p.
func WaylandTextInput(p *Plugin, window platform.Window) (on bool, area platform.Rect, cursor int, open bool) {
	connection := &p.native.wayland
	if connection.findWindow(window) < 0 {
		return false, platform.Rect{}, 0, false
	}
	on, area, cursor = readTextInput(&connection.text.linuxText, window)
	return on, area, cursor, true
}
