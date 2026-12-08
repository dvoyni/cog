package plugin

import (
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// openedURL is the URL KeyU opens, which a phone's browser takes.
const openedURL = "https://example.com/"

// unopenedURL is the URL KeyN opens, of a scheme no app takes.
const unopenedURL = "cog-androidtest-none:nothing"

// printEvent prints event, a line "event" followed by its type and its
// fields.
func printEvent[E any](_ *kernel.Kernel, _ *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
	fmt.Printf("event %T %+v\n", event, event)
	return event, in
}

// act acts on the keys pressed in the last ProcessInput run, in the first
// window open, printing a line "game" saying what it did: KeyE edits a text
// field and shows the on-screen keyboard, KeyU opens openedURL and KeyN
// unopenedURL, and KeyQ closes the window and terminates the game, as a game
// closing its last window does.
func act(k *kernel.Kernel, _ kernel.NoArg, stateHandle kernel.Read[*input.State], managerHandle kernel.Write[*platform.WindowManager], fieldsHandle kernel.Write[input.EditedTextFields], keyboardHandle kernel.Write[platform.OnScreenKeyboard], openerHandle kernel.Read[platform.URLOpener]) kernel.NoResult {
	state := stateHandle.Get()
	manager := managerHandle.Get()
	window := manager.FirstOpenWindow()
	if window == (platform.Window{}) {
		return kernel.NoResult{}
	}
	if state.JustPressed(input.KeyE) {
		input.ElevateEditedTextFields(fieldsHandle).SetEdited(window, true)
		shown := platform.ElevateOnScreenKeyboard(keyboardHandle).Show(window, platform.Rect{Width: 100, Height: 20})
		fmt.Printf("game keyboard shown %v\n", shown)
	}
	for _, url := range [...]struct {
		key input.Key
		url string
	}{{input.KeyU, openedURL}, {input.KeyN, unopenedURL}} {
		if state.JustPressed(url.key) {
			fmt.Printf("game url %s opened: %v\n", url.url, openerHandle.Get().Open(url.url))
		}
	}
	if state.JustPressed(input.KeyQ) {
		manager.Close(window)
		k.Terminate()
		fmt.Println("game window closed and terminated")
	}
	return kernel.NoResult{}
}
