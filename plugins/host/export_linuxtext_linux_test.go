//go:build !android && (amd64 || arm64)

package host

import (
	"errors"
	"time"

	"github.com/dvoyni/cog/plugins/platform"
)

// ErrInputMethodFound is what MakeWaylandText and MakeX11Text answer where
// an IME answers on the bus, whose commits no client can make.
var ErrInputMethodFound = errors.New("an input method answers on the bus, through IBus's protocol")

// ErrTextTooLong is what MakeWaylandText and MakeX11Text answer for text
// longer than the buffer it is made in.
var ErrTextTooLong = errors.New("the text is longer than the driver's buffer of the commit")

// inputMethodSettleTimeout is how long the driver waits for the plugin to
// find IBus or find it gone.
const inputMethodSettleTimeout = 2 * time.Second

// inputMethodPoller is a connection whose pollInputMethod polls IBus as its
// pump does.
type inputMethodPoller interface{ pollInputMethod() }

// settleInputMethod polls text's IBus through connection, while it has the
// focus, until it is found or gone, and answers whether it was found, or
// that it was neither in inputMethodSettleTimeout.
func settleInputMethod(connection inputMethodPoller, text *linuxText) (bool, error) {
	for deadline := time.Now().Add(inputMethodSettleTimeout); text.focused; time.Sleep(time.Millisecond) {
		connection.pollInputMethod()
		switch {
		case text.inputMethod.Found():
			return true, nil
		case text.inputMethod.Gone():
			return false, nil
		case time.Now().After(deadline):
			return false, errors.New("IBus was neither found nor gone in " + inputMethodSettleTimeout.String())
		}
	}
	return false, nil
}

// readTextInput answers whether text input is on in window, as a text field
// is edited there, and the area text gave the input method there, with its
// cursor's offset from the area's left edge, zero where it gave none: the
// rectangle text keeps runs from the cursor to the field's right edge, in
// window space, so the area is that widened left by the cursor's offset. No
// client can read back what IBus or a compositor holds.
func readTextInput(text *linuxText, window platform.Window) (on bool, area platform.Rect, cursor int) {
	index := text.findEdited(window)
	if index < 0 {
		return false, platform.Rect{}, 0
	}
	edited := &text.edited[index]
	if !edited.placed {
		return true, platform.Rect{}, 0
	}
	area = platform.Rect{X: float32(edited.x) - float32(edited.cursor), Y: float32(edited.y), Width: float32(edited.width) + float32(edited.cursor), Height: float32(edited.height)}
	return true, area, edited.cursor
}

// madeX11Text is the text of the commit MakeX11Text makes, kept here, so
// that making one allocates nothing.
var madeX11Text [256]byte

// MakeX11Text has p told text committed in window as IBus's input context
// tells a CommitText the IME sent: no client can have an IME commit, and on
// X11 nothing else commits text. It gives window the keyboard's focus first
// where it lacks it, a FocusIn sent as the server sends it, decodes what p
// read, and settles p's lookup of IBus, which reports the keys it held
// meanwhile, as p's pump would. It answers whether window is open in p,
// ErrInputMethodFound where an IME answers on the bus, and why the text
// could not be made.
func MakeX11Text(p *Plugin, window platform.Window, text string) (bool, error) {
	connection := &p.native.x11
	index := connection.findWindow(window)
	if index < 0 {
		return false, nil
	}
	if len(text) > len(madeX11Text) {
		return true, ErrTextTooLong
	}
	if !connection.windows[index].focused {
		if _, err := MakeX11Focus(p, window, true); err != nil {
			return true, err
		}
	}
	connection.decode()
	switch found, err := settleInputMethod(connection, &connection.text); {
	case err != nil:
		return true, err
	case found:
		return true, ErrInputMethodFound
	}
	n := copy(madeX11Text[:], text)
	linuxInputMethod{text: &connection.text, system: connection}.CommitText(madeX11Text[:n])
	return true, nil
}

// X11TextInput answers whether p's text input is on in window, as a text
// field is edited there, and the area p gave IBus there (readTextInput),
// and whether window is open in p.
func X11TextInput(p *Plugin, window platform.Window) (on bool, area platform.Rect, cursor int, open bool) {
	connection := &p.native.x11
	if connection.findWindow(window) < 0 {
		return false, platform.Rect{}, 0, false
	}
	on, area, cursor = readTextInput(&connection.text, window)
	return on, area, cursor, true
}
