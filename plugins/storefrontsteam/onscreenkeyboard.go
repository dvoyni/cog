//go:build windows || linux || darwin

package storefrontsteam

import "github.com/dvoyni/cog/plugins/platform"

// onScreenKeyboard is the platform.OnScreenKeyboardSocket over the process's
// Steam: Steam's floating keyboard while Steam is open, and none while it is
// not. It holds nothing, since Steam is the process's.
type onScreenKeyboard struct{}

// NewOnScreenKeyboard answers Steam's floating keyboard, which the game's
// plugin gives platform in its Init with
// configurator.OverrideSocket[platform.OnScreenKeyboardSocket](NewOnScreenKeyboard),
// in place of the system's: it takes the parameters of an override and
// ignores them, the system's keyboard included. It reaches the Steam
// NewBackend opens, at each call, so it may be made before or after the
// backend, and opens nothing while Steam is not open.
func NewOnScreenKeyboard(platform.OnScreenKeyboardSocket, bool, bool) platform.OnScreenKeyboardSocket {
	return &onScreenKeyboard{}
}

// Show opens Steam's floating keyboard of one line beside field, with
// ShowFloatingGamepadTextInput, and answers whether it opened: it types into
// the game as the operating system's keyboard does. Steam opens it only on a
// Steam Deck and in Big Picture mode, and answers false everywhere else, as
// Show does while Steam is not open. Steam takes no window, and places the
// keyboard by field's window-space coordinates, whole points, as it would the
// window's pixels: the two are one on a Steam Deck, whose scale is 1.
func (onScreenKeyboard) Show(_ platform.Window, field platform.Rect) bool {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	if processSteam == nil {
		return false
	}
	return processSteam.api.showFloatingGamepadTextInput(processSteam.utils, floatingTextInputModeSingleLine,
		int32(field.X), int32(field.Y), int32(field.Width), int32(field.Height))
}

// Hide dismisses Steam's floating keyboard, with
// DismissFloatingGamepadTextInput, whichever window it opened over. It does
// nothing while Steam is not open.
func (onScreenKeyboard) Hide(platform.Window) {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	if processSteam == nil {
		return
	}
	processSteam.api.dismissFloatingGamepadTextInput(processSteam.utils)
}

// CoveredArea answers the empty Rect: Steam does not tell where its keyboard
// is, and it floats beside the field rather than covering it.
func (onScreenKeyboard) CoveredArea(platform.Window) platform.Rect { return platform.Rect{} }
