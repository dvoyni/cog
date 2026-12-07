package input

import "github.com/dvoyni/cog/plugins/platform"

// KeyboardMouseSocket is the seam of the keyboard and the mouse: it reports
// what they did, and the focus changes, since the last ProcessInput run, and
// the key labels of the current layout. At most one plugin fills it, in its
// Init, with configurator.BindSocket(kernel.Fill[input.KeyboardMouseSocket](...)); a kernel
// with none reads no key, text, pointer or scroll and labels no key. Only
// ProcessInput calls it, on the main thread.
type KeyboardMouseSocket interface {
	// AppendChanges appends the changes since its last call to changes, in
	// the order they happened, and answers it. Each gain and loss of the focus
	// is one of them, beside the one platform's WindowsSocket reports from its
	// Pump, so a loss releases the keys that went down before it. A release is
	// reported where the system reports one, and input makes up the others.
	AppendChanges(changes []Change) []Change
	// Label answers the character the current layout prints on key, a
	// keyboard key, unshifted, or 0. ProcessInput asks it for every keyboard
	// key on its first run and at each ChangeLayout.
	Label(key Key) rune
	// SetEdited says whether a text field is edited in window, as
	// EditedTextFields holds it: true as one starts being edited there, and
	// false as editing stops or the window closes while edited, when the source
	// may know the window no more. ProcessInput calls it once for each change,
	// at its first run after it, so a source may follow it with the system's
	// text input in window.
	SetEdited(window platform.Window, edited bool)
	// SetEditedArea says where the text field edited in window lies, area in
	// window space, and cursor, the distance of its cursor from area's left
	// edge in window-space points, as EditedTextFields' SetArea set it, so a
	// source may place an input method's candidates beside the field.
	// ProcessInput calls it after SetEdited's true where an area was set, and
	// again each time it changes while the field is edited.
	SetEditedArea(window platform.Window, area platform.Rect, cursor int)
}

// GamepadSocket is the seam of the gamepads: it reports what they did since the
// last ProcessInput run. It speaks in slots, a number of its own choosing for
// each gamepad connected, which a later one may take once it disconnects. At
// most one plugin fills it, in its Init, with
// configurator.BindSocket(kernel.Fill[input.GamepadSocket](...)); a kernel with none has no
// gamepad but the keyboard gamepad, which input presents itself. Only
// ProcessInput calls it, on the main thread.
type GamepadSocket interface {
	// AppendChanges appends the changes since its last call to changes, in the
	// order they happened, and answers it. Its first call reports the gamepads
	// already plugged in. A gamepad connects with no button held and every axis
	// at 0: what is already down or away from rest is reported after its
	// connection. A slot found holding another device than at the call
	// before is a ChangeGamepadDisconnected and a ChangeGamepadConnected. A
	// source that fails reports every gamepad disconnected, so nothing stays
	// held.
	AppendChanges(changes []Change) []Change
	// Name answers what the gamepad in slot calls itself, or empty.
	// ProcessInput asks it as it folds the slot's ChangeGamepadConnected.
	Name(slot int) string
}
