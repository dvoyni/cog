package input

// KeyboardMouseSocket is the seam of the keyboard and the mouse: it reports
// what they did, and the focus changes, since the last ProcessInput run, and
// the key labels of the current layout. At most one plugin binds it, in its
// Init, with configurator.BindSocket[input.KeyboardMouseSocket]; a kernel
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
}

// GamepadSocket is the seam of the gamepads: it reports what they did since the
// last ProcessInput run. It speaks in slots, a number of its own choosing for
// each gamepad connected, which a later one may take once it disconnects. At
// most one plugin binds it, in its Init, with
// configurator.BindSocket[input.GamepadSocket]; a kernel with none has no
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
