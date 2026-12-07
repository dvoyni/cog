//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// SetEdited turns the text input system on in window as a text field starts
// being edited there, its content view, the text input client, made its
// first responder, so that the keys the pump hands it are typed, after the
// layout, its dead keys, press-and-hold and an input method, and off as
// editing stops, dropping what an input method marked, so that no input
// method catches a key typed meanwhile. A window not open, as one closed
// while edited, is left alone.
func (s appKitInput) SetEdited(window platform.Window, edited bool) {
	state := &s.plugin.native
	if index := state.find(window); index >= 0 {
		state.windows[index].native.SetEdited(edited)
	}
}

// SetEditedArea sets where the text field edited in window lies, area in
// window space with its cursor's offset, which the text input client
// answers as an input method asks where to place its candidates. A window
// not open, or with no field edited, is left alone.
func (s appKitInput) SetEditedArea(window platform.Window, area platform.Rect, cursor int) {
	state := &s.plugin.native
	if index := state.find(window); index >= 0 {
		state.windows[index].native.SetEditedArea(float64(area.X), float64(area.Y), float64(area.Width), float64(area.Height), float64(cursor))
	}
}

// interpret hands event, a key going down that readKey kept from the
// application, to the text input client of its window where a text field is
// edited there, which commits what it types, and answers whether the text
// input system took the key, an input method's rather than the player's.
func (state *nativeState) interpret(event uintptr) (taken bool) {
	if !appkit.AnyEdited() || appkit.TypeOf(event) != appkit.EventKeyDown {
		return false
	}
	index := state.findNative(appkit.WindowOf(event))
	return index >= 0 && state.windows[index].native.Interpret(event)
}

// takeTyped reports what the text input committed since the last call, in
// windows open, from the next AppendChanges where it has run once, and
// clears it: each character as text, and each character taken back, as
// press-and-hold takes back the letter held for the accent chosen, as
// Backspace pressed and released, as SDL reports it.
func (state *nativeState) takeTyped() {
	if !state.inputCollected {
		appkit.ClearTyped()
		return
	}
	for _, typed := range appkit.TypedText() {
		index := state.findNative(typed.Window)
		if index < 0 {
			continue
		}
		window := state.windows[index].window
		if !typed.Erased {
			state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeText, Window: window, Char: typed.Char})
			continue
		}
		backspace := input.Change{Kind: input.ChangeKey, Window: window, Key: input.KeyBackspace, Pressed: true}
		state.inputChanges = append(state.inputChanges, backspace)
		backspace.Pressed = false
		state.inputChanges = append(state.inputChanges, backspace)
	}
	appkit.ClearTyped()
}
