package plugin

import (
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/storefront"
)

// achievementName is the achievement of app 480 the unlock button unlocks.
const achievementName = "ACH_WIN_ONE_GAME"

// statName is the integer stat of app 480 the stat button sets.
const statName = "NumGames"

// storePageAppID is the app whose store page the store page button shows,
// Portal 2: Spacewar, app 480, has no store page.
const storePageAppID = 620

// The gamepad buttons the check is driven by, a keyboard pressing them through
// the keyboard gamepad.
const (
	unlockButton       = input.KeyGamepadNorth
	statButton         = input.KeyGamepadWest
	showKeyboardButton = input.KeyGamepadRightShoulder
	hideKeyboardButton = input.KeyGamepadLeftShoulder
	storePageButton    = input.KeyGamepadRightTrigger
	webPageButton      = input.KeyGamepadLeftTrigger
)

// clearOrder places the window's clear among the frame's command lists.
const clearOrder render.Order = 0

// clearColor is what each frame clears the window to.
var clearColor = render.Color{R: 0.1, G: 0.2, B: 0.3, A: 1}

// webPageURL is the page the web page button opens: Steam's own page on its
// overlay.
const webPageURL = "https://partner.steamgames.com/doc/features/overlay"

// textField is where Steam's keyboard is told the player types, the top of
// the window, so that it opens below.
var textField = platform.Rect{X: 0, Y: 0, Width: 640, Height: 40}

// buttonBindings is each button the check is driven by, with the keyboard key
// that presses it and what it does.
var buttonBindings = [...]buttonBinding{
	{button: unlockButton, key: input.KeyU, action: "unlocks achievement " + achievementName},
	{button: statButton, key: input.KeyS, action: "sets stat " + statName + ", one higher each time"},
	{button: showKeyboardButton, key: input.KeyK, action: "shows Steam's keyboard"},
	{button: hideKeyboardButton, key: input.KeyEscape, action: "hides Steam's keyboard"},
	{button: storePageButton, key: input.KeyP, action: "shows Portal 2's store page"},
	{button: webPageButton, key: input.KeyO, action: "opens Steam's page on its overlay"},
}

// beginCheck notes window, which platformnative opened, maps each key of
// buttonBindings to its button on the keyboard gamepad, and prints the
// language, the player's name and what each button does.
func beginCheck(_ *kernel.Kernel, window platform.Window, checkHandle kernel.Write[*checkState], keyboardGamepadHandle kernel.Write[input.KeyboardGamepad], storefrontHandle kernel.Read[storefront.Storefront]) kernel.NoResult {
	checkHandle.Get().window = window
	steam := storefrontHandle.Get()
	fmt.Printf("language: %q\n", steam.Language())
	fmt.Printf("player name: %q\n", steam.PlayerName())
	keyboardGamepad := input.ElevateKeyboardGamepad(keyboardGamepadHandle)
	for _, binding := range buttonBindings {
		keyboardGamepad.MapButton(binding.key, binding.button)
		fmt.Printf("%v or %v %s\n", binding.button, binding.key, binding.action)
	}
	return kernel.NoResult{}
}

// act does what each button pressed in the last ProcessInput run asks, as
// buttonBindings says, and prints it: Steam's keyboard and the web page
// through platform's on-screen keyboard and URL opener, which Steam's
// override. While Steam's keyboard is shown, the window is marked as editing a
// text field, so that the keys typed press no button but Escape.
func act(_ *kernel.Kernel, _ kernel.NoArg, stateHandle kernel.Read[*input.State], checkHandle kernel.Write[*checkState], storefrontHandle kernel.Write[storefront.Storefront], editedHandle kernel.Write[input.EditedTextFields], keyboardHandle kernel.Write[platform.OnScreenKeyboard], urlOpenerHandle kernel.Read[platform.URLOpener]) kernel.NoResult {
	state := stateHandle.Get()
	check := checkHandle.Get()
	steam := storefront.ElevateStorefront(storefrontHandle)
	edited := input.ElevateEditedTextFields(editedHandle)
	keyboard := platform.ElevateOnScreenKeyboard(keyboardHandle)
	if state.GamepadJustPressed(input.Gamepad{}, unlockButton) {
		fmt.Printf("unlocking achievement %s\n", achievementName)
		steam.UnlockAchievement(achievementName)
	}
	if state.GamepadJustPressed(input.Gamepad{}, statButton) {
		check.statValue++
		fmt.Printf("setting stat %s to %d\n", statName, check.statValue)
		steam.SetStat(statName, check.statValue)
	}
	if state.GamepadJustPressed(input.Gamepad{}, showKeyboardButton) {
		if keyboard.Show(check.window, textField) {
			edited.SetEdited(check.window, true)
			fmt.Println("keyboard shown")
		} else {
			fmt.Println("no keyboard shown: Steam shows one on a Steam Deck and in Big Picture mode")
		}
	}
	if state.GamepadJustPressed(input.Gamepad{}, hideKeyboardButton) {
		keyboard.Hide(check.window)
		edited.SetEdited(check.window, false)
		fmt.Println("keyboard hidden")
	}
	if state.GamepadJustPressed(input.Gamepad{}, storePageButton) {
		if steam.ShowStorePage(storePageAppID) {
			fmt.Println("store page shown")
		} else {
			fmt.Println("no store page shown")
		}
	}
	if state.GamepadJustPressed(input.Gamepad{}, webPageButton) {
		if err := urlOpenerHandle.Get().Open(webPageURL); err != nil {
			fmt.Println("no web page opened:", err)
		} else {
			fmt.Println("web page opened")
		}
	}
	return kernel.NoResult{}
}

// printText prints char, which was typed.
func printText(_ *kernel.Kernel, char rune) kernel.NoResult {
	fmt.Printf("typed %q\n", char)
	return kernel.NoResult{}
}

// clearWindow clears the window to clearColor, once platformnative has opened
// it.
func clearWindow(_ *kernel.Kernel, _ render.FrameEvent, frame render.Frame, checkHandle kernel.Read[*checkState]) kernel.NoResult {
	window := checkHandle.Get().window
	if window == (platform.Window{}) {
		return kernel.NoResult{}
	}
	list := frame.BeginCommandList("steamcheck", clearOrder)
	pass := list.BeginPass(render.PassDescriptor{
		Label:        "clear",
		ColorTargets: []render.ColorTarget{{Window: window, Clear: true, ClearColor: clearColor}},
	})
	pass.End()
	list.End()
	return kernel.NoResult{}
}

// buttonBinding is a button the check is driven by, with the keyboard key
// that presses it through the keyboard gamepad and what it does.
type buttonBinding struct {
	button input.Key
	key    input.Key
	action string
}
