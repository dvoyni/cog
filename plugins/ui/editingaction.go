package ui

import (
	"slices"
	"unicode"

	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/input"
)

// The operating systems whose habits differ, as runtime.GOOS names them. Any other is as Linux.
const (
	operatingSystemMacOS   = "darwin"
	operatingSystemWindows = "windows"
)

// editingModifiers are the modifiers an editingKey tells apart. Shift selects, whatever the key.
const editingModifiers = input.ModifierControl | input.ModifierAlt | input.ModifierSuper

// editingKey is a key of the keyboard and those of editingModifiers held with it.
type editingKey struct {
	key       input.Key
	modifiers input.Modifiers
}

// commonEditingKeys are what keys do in a text field on every system, macOSEditingKeys what
// others do on macOS, and otherEditingKeys on the rest.
var (
	commonEditingKeys = map[editingKey]engine.EditingAction{
		{key: input.KeyLeft}:      engine.EditingActionMoveLeft,
		{key: input.KeyRight}:     engine.EditingActionMoveRight,
		{key: input.KeyUp}:        engine.EditingActionMoveUp,
		{key: input.KeyDown}:      engine.EditingActionMoveDown,
		{key: input.KeyPageUp}:    engine.EditingActionMovePageUp,
		{key: input.KeyPageDown}:  engine.EditingActionMovePageDown,
		{key: input.KeyHome}:      engine.EditingActionMoveToLineStart,
		{key: input.KeyEnd}:       engine.EditingActionMoveToLineEnd,
		{key: input.KeyBackspace}: engine.EditingActionDeleteBackward,
		{key: input.KeyDelete}:    engine.EditingActionDeleteForward,
		{key: input.KeyEscape}:    engine.EditingActionCancel,
	}
	macOSEditingKeys = map[editingKey]engine.EditingAction{
		{input.KeyLeft, input.ModifierAlt}:        engine.EditingActionMoveWordLeft,
		{input.KeyRight, input.ModifierAlt}:       engine.EditingActionMoveWordRight,
		{input.KeyLeft, input.ModifierSuper}:      engine.EditingActionMoveLineLeft,
		{input.KeyRight, input.ModifierSuper}:     engine.EditingActionMoveLineRight,
		{input.KeyUp, input.ModifierSuper}:        engine.EditingActionMoveToTextStart,
		{input.KeyDown, input.ModifierSuper}:      engine.EditingActionMoveToTextEnd,
		{input.KeyBackspace, input.ModifierAlt}:   engine.EditingActionDeleteWordBackward,
		{input.KeyDelete, input.ModifierAlt}:      engine.EditingActionDeleteWordForward,
		{input.KeyBackspace, input.ModifierSuper}: engine.EditingActionDeleteToLineStart,
	}
	otherEditingKeys = map[editingKey]engine.EditingAction{
		{input.KeyLeft, input.ModifierControl}:      engine.EditingActionMoveWordLeft,
		{input.KeyRight, input.ModifierControl}:     engine.EditingActionMoveWordRight,
		{input.KeyHome, input.ModifierControl}:      engine.EditingActionMoveToTextStart,
		{input.KeyEnd, input.ModifierControl}:       engine.EditingActionMoveToTextEnd,
		{input.KeyBackspace, input.ModifierControl}: engine.EditingActionDeleteWordBackward,
		{input.KeyDelete, input.ModifierControl}:    engine.EditingActionDeleteWordForward,
	}
)

// submittingKeys submit a field, or break its line, whatever is held with them.
var submittingKeys = []input.Key{input.KeyEnter, input.KeyNumpadEnter}

// modifierKeys are held with others to change what those do, Shift to type a capital or to select,
// and so count among keysThatEdit.
var modifierKeys = []input.Key{
	input.KeyLeftShift, input.KeyRightShift, input.KeyLeftControl, input.KeyRightControl,
	input.KeyLeftAlt, input.KeyRightAlt, input.KeyLeftSuper, input.KeyRightSuper,
}

// keysThatEdit are the keys that edit text or move in it, with something held with them or not, on
// any system, and the modifier keys, but for those that print a character, in their order. One that
// ends the editing without changing the text does not edit it.
var keysThatEdit = listKeysThatEdit()

// listKeysThatEdit answers keysThatEdit.
func listKeysThatEdit() []input.Key {
	keys := slices.Concat(submittingKeys, modifierKeys)
	for _, actions := range []map[editingKey]engine.EditingAction{commonEditingKeys, macOSEditingKeys, otherEditingKeys} {
		for pressed, action := range actions {
			if action != engine.EditingActionCancel {
				keys = append(keys, pressed.key)
			}
		}
	}
	slices.Sort(keys)
	return slices.Compact(keys)
}

// findEditingAction answers what the press of key, of the keyboard, does in a text field, beside
// what it types, on operatingSystem.
func findEditingAction(key input.KeyEvent, operatingSystem string) engine.EditingAction {
	if slices.Contains(submittingKeys, key.Key) {
		return engine.EditingActionEnter
	}
	pressed := editingKey{key: key.Key, modifiers: key.Modifiers & editingModifiers}
	systemKeys := otherEditingKeys
	shortcutModifier := input.ModifierControl
	if operatingSystem == operatingSystemMacOS {
		systemKeys = macOSEditingKeys
		shortcutModifier = input.ModifierSuper
	}
	if action, ok := commonEditingKeys[pressed]; ok {
		return action
	}
	if action, ok := systemKeys[pressed]; ok {
		return action
	}
	switch {
	case pressed.modifiers == shortcutModifier && key.Modifiers&input.ModifierShift == 0 && isShortcutKey(key, 'a', input.KeyA):
		return engine.EditingActionSelectAll
	case pressed.modifiers&input.ModifierSuper != 0, pressed.modifiers&(input.ModifierControl|input.ModifierAlt) == input.ModifierControl:
		return engine.EditingActionShortcut
	}
	return engine.EditingActionNone
}

// isShortcutKey is whether key is the one of a shortcut named for letter: the one the layout prints
// it on or, where it prints no Latin letter on key, the one it is on on a US keyboard.
func isShortcutKey(key input.KeyEvent, letter rune, onUSKeyboard input.Key) bool {
	if unicode.Is(unicode.Latin, key.Label) {
		return unicode.ToLower(key.Label) == letter
	}
	return key.Key == onUSKeyboard
}
