// Package uitest runs ui in a real kernel on render's fake GPU, for ui's own tests
// and for a game's tests of its screens.
//
// A test makes a Harness for the game's type of element IDs, spawns it with
// render's, canvas's and ui's configs and its own plugins, which are listed after
// ui, opens a window, gives it a function that declares a screen, and steps:
//
//	h := uitest.NewHarness[GameID](t)
//	h.Spawn(nil, nil, nil)
//	h.OpenWindow(platform.Size{Width: 320, Height: 240})
//	h.Declare(func(tree ui.Tree[GameID]) {
//		tree.Add(0, tree.ColorPanel(ui.ColorParams{}).ID(panelID).Width(100).Height(20))
//	})
//	h.Step()
//	rect, found := h.Rect(panelID)
//
// Each Step runs one update, the screen declared and laid out, and draws one frame.
// Inspections answers each frame in ui's words, what layout made of every element, Rect
// where an element was laid out, from them, and the embedded canvastest harness's
// Frames what each frame drew, in canvas's words.
//
// What the player does waits for the next Step's update. Click clicks an element by its
// ID, and fails the test where something else would get the click; KeyboardMouse is the
// rest of what a keyboard and a mouse do, and Gamepads what gamepads do. Hover moves the
// pointer onto one, Drag and DragOnto drag one, until Drop, Type types into a text field, and
// SetFocused takes the window's focus away. Windows and OnScreenKeyboard answer the headless
// windows and on-screen keyboard, for a safe area or a covered area. Interactions answers
// what each update's game was told, Focused what has focus, Editing which text field is
// edited, and CursorShape the cursor's shape:
//
//	h.Click(closeID)
//	h.Step()
//
// The harness fails the test on any error the kernel logs, unless it is a ui.Report
// of a kind the test named with ExpectReport, a canvas.Report or a render.Report of a
// kind named with the embedded harness's, or an error a match given ExpectError
// answers true of.
package uitest
