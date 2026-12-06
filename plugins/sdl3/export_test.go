//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3

import (
	"slices"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3/internal/sdl"
)

// RequestClose pushes to SDL's queue the close request the window manager
// sends at the user's close of window, as SDL_EVENT_WINDOW_CLOSE_REQUESTED
// naming its SDL window, for the next Pump to poll, and answers whether SDL
// took it and window is open. It runs on the main thread.
func RequestClose(p *Plugin, window platform.Window) bool {
	return pushWindowEvent(p, window, sdl.EventWindowCloseRequested)
}

// ReportFocus pushes to SDL's queue window's gain of the keyboard focus, or
// its loss when focused is false, as the system sends it, for the next Pump
// to poll, and answers whether SDL took it and window is open. It runs on the
// main thread.
func ReportFocus(p *Plugin, window platform.Window, focused bool) bool {
	if focused {
		return pushWindowEvent(p, window, sdl.EventWindowFocusGained)
	}
	return pushWindowEvent(p, window, sdl.EventWindowFocusLost)
}

// ReportMinimized pushes to SDL's queue window's minimize, or its restore
// when minimized is false, as the system sends it, for the next Pump to
// poll, and answers whether SDL took it and window is open. It runs on the
// main thread.
func ReportMinimized(p *Plugin, window platform.Window, minimized bool) bool {
	if minimized {
		return pushWindowEvent(p, window, sdl.EventWindowMinimized)
	}
	return pushWindowEvent(p, window, sdl.EventWindowRestored)
}

// pushWindowEvent pushes to SDL's queue a window event of kind naming
// window's SDL window, and answers whether SDL took it and window is open.
func pushWindowEvent(p *Plugin, window platform.Window, kind sdl.EventType) bool {
	return push(p, window, func(event *sdl.Event, _ float32) { event.Type = kind })
}

// Title answers the title the system shows on window, as SDL tells it, ""
// for a window not open. It runs on the main thread.
func Title(p *Plugin, window platform.Window) string {
	index := windowSystem{plugin: p}.find(window)
	if index < 0 {
		return ""
	}
	return sdl.GetWindowTitle(p.windows[index].handle)
}

// Shown answers whether the system shows window, as SDL tells it, false for
// a window not open. It runs on the main thread.
func Shown(p *Plugin, window platform.Window) bool {
	index := windowSystem{plugin: p}.find(window)
	return index >= 0 && sdl.GetWindowFlags(p.windows[index].handle)&sdl.WindowHidden == 0
}

// ShownCursor answers the shape of the cursor SDL shows over its windows,
// whether it is visible, and whether it is SDL's default cursor or the system
// cursor p made for a shape, which SDL names by an SDL_Cursor* alone. It runs
// on the main thread.
func ShownCursor(p *Plugin) (shape platform.CursorShape, visible, known bool) {
	shown, visible := sdl.GetCursor(), sdl.CursorVisible()
	if shown == sdl.GetDefaultCursor() {
		return platform.CursorShapeDefault, visible, true
	}
	index := slices.Index(p.cursors[:], shown)
	if shown == 0 || index < 0 {
		return 0, visible, false
	}
	return platform.CursorShape(index), visible, true
}

// NativeWindow answers the window window's native handle names, 0 for a
// window not open. It runs on the main thread.
func NativeWindow(p *Plugin, window platform.Window) uintptr {
	opened := windowSystem{plugin: p}.opened(window)
	if opened == nil {
		return 0
	}
	native, _ := nativeHandle(opened)
	return native.Window
}

// VideoDriver answers the name of the video driver SDL started, "" before it
// started its video. It runs on the main thread.
func VideoDriver() string {
	return sdl.GetCurrentVideoDriver()
}

// PushKey pushes to SDL's queue the event SDL sends as the key at scancode
// goes down in window, the window with the keyboard's focus, or up when down
// is false, with mod in force, a repeat when repeat is true, and answers
// whether SDL took it and window is open. It runs on the main thread.
func PushKey(p *Plugin, window platform.Window, scancode sdl.Scancode, mod sdl.Keymod, down, repeat bool) bool {
	return push(p, window, func(event *sdl.Event, _ float32) {
		key := event.Keyboard()
		key.Type = sdl.EventKeyUp
		if down {
			key.Type = sdl.EventKeyDown
		}
		key.Scancode, key.Mod, key.Down, key.Repeat = scancode, mod, down, repeat
	})
}

// PushInputKey pushes to SDL's queue the event SDL sends as the key at key's
// place goes down in window, or up when pressed is false, with modifiers in
// force, a repeat when repeat is true, as PushKey does with key's scancode,
// and answers whether SDL took it, window is open and key has a scancode. It
// runs on the main thread.
func PushInputKey(p *Plugin, window platform.Window, key input.Key, modifiers input.Modifiers, pressed, repeat bool) bool {
	scancode := slices.Index(scancodeKeys[:], key)
	if scancode <= 0 {
		return false
	}
	var mod sdl.Keymod
	for _, pair := range modifierMods {
		if modifiers&pair.modifier != 0 {
			mod |= pair.mod
		}
	}
	return PushKey(p, window, sdl.Scancode(scancode), mod, pressed, repeat)
}

// PushKeymapChanged pushes to SDL's queue the event SDL sends as the
// keyboard's layout changes, and answers whether SDL took it. It runs on the
// main thread.
func PushKeymapChanged() bool {
	var event sdl.Event
	event.Type = sdl.EventKeymapChanged
	return sdl.PushEvent(&event)
}

// PushMouseCrossing pushes to SDL's queue the event SDL sends as the pointer
// enters window, or leaves it when entered is false, and answers whether SDL
// took it and window is open. It runs on the main thread.
func PushMouseCrossing(p *Plugin, window platform.Window, entered bool) bool {
	if entered {
		return pushWindowEvent(p, window, sdl.EventWindowMouseEnter)
	}
	return pushWindowEvent(p, window, sdl.EventWindowMouseLeave)
}

// PushMouseMotion pushes to SDL's queue the event SDL sends as the mouse
// which names moves by delta to position in window, both in window space,
// which SDL tells in the window's SDL window coordinates, and answers whether
// SDL took it and window is open. It runs on the main thread.
func PushMouseMotion(p *Plugin, window platform.Window, which sdl.MouseID, position, delta platform.Point) bool {
	return push(p, window, func(event *sdl.Event, perUnit float32) {
		motion := event.MouseMotion()
		motion.Type, motion.Which = sdl.EventMouseMotion, which
		motion.X, motion.Y = position.X/perUnit, position.Y/perUnit
		motion.XRel, motion.YRel = delta.X/perUnit, delta.Y/perUnit
	})
}

// PushMouseButton pushes to SDL's queue the event SDL sends as button of the
// mouse which names goes down at position in window, in window space, or up
// when down is false, and answers whether SDL took it and window is open. It
// runs on the main thread.
func PushMouseButton(p *Plugin, window platform.Window, which sdl.MouseID, button uint8, down bool, position platform.Point) bool {
	return push(p, window, func(event *sdl.Event, perUnit float32) {
		mouseButton := event.MouseButton()
		mouseButton.Type = sdl.EventMouseButtonUp
		if down {
			mouseButton.Type = sdl.EventMouseButtonDown
		}
		mouseButton.Which, mouseButton.Button, mouseButton.Down, mouseButton.Clicks = which, button, down, 1
		mouseButton.X, mouseButton.Y = position.X/perUnit, position.Y/perUnit
	})
}

// PushMouseWheel pushes to SDL's queue the event SDL sends as the mouse's
// wheel scrolls x to the right and y away from the user with the pointer at
// position in window, in window space, and answers whether SDL took it and
// window is open. It runs on the main thread.
func PushMouseWheel(p *Plugin, window platform.Window, x, y float32, position platform.Point) bool {
	return push(p, window, func(event *sdl.Event, perUnit float32) {
		wheel := event.MouseWheel()
		wheel.Type, wheel.X, wheel.Y = sdl.EventMouseWheel, x, y
		wheel.MouseX, wheel.MouseY = position.X/perUnit, position.Y/perUnit
	})
}

// PushText pushes to SDL's queue the event SDL sends as text is typed in
// window, the window with the keyboard's focus, or as an input method
// commits it there, and answers whether SDL took it, window is open and the
// text fits in pushedTexts. The text is copied into pushedTexts, since SDL
// keeps its address alone, so that a push allocates nothing. It runs on the
// main thread.
func PushText(p *Plugin, window platform.Window, text string) bool {
	if len(text) >= len(pushedTexts) {
		return false
	}
	if pushedTextsEnd+len(text) >= len(pushedTexts) {
		pushedTextsEnd = 0
	}
	start := pushedTextsEnd
	pushedTextsEnd += copy(pushedTexts[start:], text)
	pushedTexts[pushedTextsEnd] = 0
	pushedTextsEnd++
	return push(p, window, func(event *sdl.Event, _ float32) {
		textInput := event.TextInput()
		textInput.Type, textInput.Text = sdl.EventTextInput, &pushedTexts[start]
	})
}

// pushedTexts holds the text of each event PushText pushed, each ended by a
// NUL, one after another from where pushedTextsEnd says, and from its start
// again once the next would not fit: a text stays there until SDL polls it
// unless more than it holds is pushed meanwhile. The package's memory, it
// never moves.
var (
	pushedTexts    [1 << 16]byte
	pushedTextsEnd int
)

// TextInputActive answers whether SDL's text input is on in window, as SDL
// tells it, false for a window not open. It runs on the main thread.
func TextInputActive(p *Plugin, window platform.Window) bool {
	opened := windowSystem{plugin: p}.opened(window)
	return opened != nil && sdl.TextInputActive(opened.handle)
}

// TextInputArea answers the area SDL holds for an input method in window,
// and the offset of the text's cursor from its left edge, in window space,
// which SDL tells in the window's SDL window coordinates; zero for none, and
// for a window not open. It runs on the main thread.
func TextInputArea(p *Plugin, window platform.Window) (platform.Rect, int) {
	opened := windowSystem{plugin: p}.opened(window)
	if opened == nil {
		return platform.Rect{}, 0
	}
	handle := opened.handle
	area, cursor, _ := sdl.GetTextInputArea(handle)
	perUnit := float32(windowSpacePerUnit(handle, sdl.GetWindowDisplayScale(handle)))
	return platform.Rect{
		X:      float32(area.X) * perUnit,
		Y:      float32(area.Y) * perUnit,
		Width:  float32(area.W) * perUnit,
		Height: float32(area.H) * perUnit,
	}, int(float32(cursor)*perUnit + 0.5)
}

// push pushes to SDL's queue the event fill makes, given how many points of
// window space one unit of window's SDL window coordinates covers, naming
// window's SDL window, and answers whether SDL took it and window is open.
// How many it covers is as p last read it, since SDL's calls answering a
// float allocate, and a push allocates nothing.
func push(p *Plugin, window platform.Window, fill func(event *sdl.Event, perUnit float32)) bool {
	opened := windowSystem{plugin: p}.opened(window)
	if opened == nil {
		return false
	}
	pushedEvent = sdl.Event{}
	fill(&pushedEvent, float32(opened.sizes.perUnit))
	pushedEvent.Window().WindowID = opened.id
	return sdl.PushEvent(&pushedEvent)
}

// pushedEvent is the event push fills, the package's, so that a push
// allocates nothing; SDL copies it into its queue.
var pushedEvent sdl.Event
