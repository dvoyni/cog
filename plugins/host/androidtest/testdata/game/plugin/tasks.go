package plugin

import (
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// printEvent prints event, a line "event" followed by its type and its
// fields.
func printEvent[E any](_ *kernel.Kernel, _ *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
	fmt.Printf("event %T %+v\n", event, event)
	return event, in
}

// act acts on the keys pressed in the last ProcessInput run, in the first
// window open, printing a line "game" saying what it did: KeyE edits a text
// field and shows the on-screen keyboard, and KeyQ closes the window and
// terminates the game, as a game closing its last window does.
func act(k *kernel.Kernel, _ kernel.NoArg, stateHandle kernel.Read[*input.State], managerHandle kernel.Write[*platform.WindowManager], fieldsHandle kernel.Write[input.EditedTextFields], keyboardHandle kernel.Write[platform.OnScreenKeyboard]) kernel.NoResult {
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
	if state.JustPressed(input.KeyQ) {
		manager.Close(window)
		k.Terminate()
		fmt.Println("game window closed and terminated")
	}
	return kernel.NoResult{}
}
