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
	// Pump, so a loss releases the keys that went down before it.
	AppendChanges(changes []Change) []Change
	// Label answers the character the current layout prints on key, a
	// keyboard key, unshifted, or 0. ProcessInput asks it for every keyboard
	// key on its first run and at each ChangeLayout.
	Label(key Key) rune
}
