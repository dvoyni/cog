// Package xkb is platformnative's reader of the XKB keyboard data Linux
// gives, in Go with no libxkbcommon: the keymap and Compose readers the
// plugin's keys, labels and text on X11 and Wayland are made from.
//
// ReadKeymap reads the text keymap a Wayland compositor sends in
// wl_keyboard.keymap, libxkbcommon's own dump at format version 1, into a
// Keymap: each key's keysyms by layout and level, the levels its modifiers
// pick, whether it repeats, and the masks of Caps Lock and Num Lock. It
// compiles what lookups need as libxkbcommon 1.13 does, the types it gives
// keys declared with none and the virtual modifiers' mappings it works out
// from the interpretations and the modifier map among them, and skips
// actions, indicators and statements it does not know. Lookups, and
// KeysymRune, which turns a keysym into its character, allocate nothing, and
// none of it holds a lock: a Keymap is read on the main thread and used
// there.
//
// Keymap.ReadServerKeymap reads the keymap an X server answers XkbGetMap with
// into a Keymap instead, its key types, symbols and modifier map, the server
// having compiled it: its modifiers are the real ones alone, as X11's key
// events carry them, and reading it again into the same Keymap allocates
// nothing. ModifierMap and ModifiersOf answer the real modifiers a key sets,
// from which X11 finds Alt, Super and Num Lock. It is tested against the same
// recorded answers, each keymap loaded with xkbcomp into an Xvfb of the
// test's own.
//
// LoadComposeTable reads the locale's Compose file or the user's, and a
// ComposeState fed the keysyms of the keys pressed composes text from them as
// libxkbcommon's does.
//
// Both readers share the keysym layer of keysym.go: Keysym, its names and
// KeysymRune. Its tables, the keysym names, the legacy keysyms' code points
// and the case mappings libxkbcommon chooses automatic types by, are
// generated from libxkbcommon 1.13.2's sources by testdata/keysym/generate.
// The keymap reader is tested against libxkbcommon's answers about the
// keymaps the Linux keyboard research (cog#1259) compared, and one written by
// hand, which testdata/keymap/record recorded through purego; the Compose
// reader against its answers about en_US.UTF-8's Compose file and others,
// which testdata/compose/record recorded.
package xkb
