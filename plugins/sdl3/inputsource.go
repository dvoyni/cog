//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3

import (
	"slices"
	"unicode"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3/internal/sdl"
)

// inputSource is the plugin's input.KeyboardMouseSocket: it reports the keys,
// the mouse and the layout changes the window system's Pump polls from SDL,
// and labels the keys by SDL's layout. input calls it on the main thread
// alone.
type inputSource struct {
	// plugin holds what the next AppendChanges reports, and the modifiers of
	// the last key event reported.
	plugin *Plugin
}

// AppendChanges appends to changes the input changes the window system's
// Pump polled since its last call, in the order SDL queued them, and answers
// it.
func (s inputSource) AppendChanges(changes []input.Change) []input.Change {
	changes = append(changes, s.plugin.inputChanges...)
	s.plugin.inputChanges = s.plugin.inputChanges[:0]
	s.plugin.inputCollected = true
	return changes
}

// Label answers the character the current layout prints on key, unshifted:
// SDL_GetKeyFromScancode of its scancode with no modifier, or 0 for a key
// that types a control character or none, as Enter and F1, and for a key
// that is none of the keyboard's. It starts SDL's video first unless it is
// started, since SDL reads the system's layout as it starts it, and answers
// 0 when it could not.
func (inputSource) Label(key input.Key) rune {
	scancode := slices.Index(scancodeKeys[:], key)
	if scancode <= 0 || startVideo() != nil {
		return 0
	}
	keycode := sdl.GetKeyFromScancode(sdl.Scancode(scancode), sdl.KmodNone)
	if keycode&sdl.KeycodeScancodeMask != 0 || unicode.IsControl(rune(keycode)) {
		return 0
	}
	return rune(keycode)
}

// SetEdited does nothing: following the text fields edited with SDL's text
// input is not built yet.
func (inputSource) SetEdited(platform.Window, bool) {}

// SetEditedArea does nothing: placing an input method's candidates is not
// built yet.
func (inputSource) SetEditedArea(platform.Window, platform.Rect, int) {}

// report reports event from the next AppendChanges when it is SDL's of the
// keyboard or the mouse in a window open, and drops every other. Positions
// and motion are converted to the window's window space. A key is reported
// by its position, its modifiers kept for the mouse's buttons and scrolls,
// which SDL gives none; a repeat is a press, which input tells from the keys
// held. The mouse SDL makes up from touch and a pen is reported as the mouse.
// The pointer's position as it enters is SDL's mouse state as the event is
// polled. Window space is at the window's scale as last reported, which a
// resize and a change of its display or scale read anew. A scroll counts
// lines, positive Y down. A button no Key names reports nothing. SDL's keymap
// change is a layout change, the first one too, which Wayland's keyboard
// sends once a window opens.
func (s inputSource) report(event *sdl.Event) {
	if event.Type == sdl.EventKeymapChanged {
		s.plugin.inputChanges = append(s.plugin.inputChanges, input.Change{Kind: input.ChangeLayout})
		return
	}
	// Every event of a window has its ID where SDL_WindowEvent has it.
	opened := windowSystem(s).findID(event.Window().WindowID)
	if opened == nil {
		return
	}
	change := input.Change{Window: opened.window}
	switch event.Type {
	case sdl.EventKeyDown, sdl.EventKeyUp:
		key := event.Keyboard()
		s.plugin.modifiers = modifiers(key.Mod)
		change.Kind, change.Pressed, change.Modifiers = input.ChangeKey, key.Down, s.plugin.modifiers
		if key.Scancode < sdl.Scancode(len(scancodeKeys)) {
			change.Key = scancodeKeys[key.Scancode]
		}
	case sdl.EventMouseMotion:
		motion := event.MouseMotion()
		change.Kind = input.ChangePointerMove
		change.Position = opened.toWindowSpace(motion.X, motion.Y)
		change.PointerDelta = opened.toWindowSpace(motion.XRel, motion.YRel)
	case sdl.EventMouseButtonDown, sdl.EventMouseButtonUp:
		button := event.MouseButton()
		if int(button.Button) >= len(mouseButtonKeys) || mouseButtonKeys[button.Button] == input.KeyUnknown {
			return
		}
		change.Kind, change.Key, change.Pressed, change.Modifiers = input.ChangeKey, mouseButtonKeys[button.Button], button.Down, s.plugin.modifiers
		change.Position = opened.toWindowSpace(button.X, button.Y)
	case sdl.EventMouseWheel:
		wheel := event.MouseWheel()
		change.Kind, change.ScrollLines, change.Modifiers = input.ChangeScroll, true, s.plugin.modifiers
		change.ScrollDelta = platform.Point{X: wheel.X, Y: -wheel.Y}
		change.Position = opened.toWindowSpace(wheel.MouseX, wheel.MouseY)
	case sdl.EventWindowMouseEnter:
		change.Kind = input.ChangePointerEnter
		change.Position = opened.toWindowSpace(sdl.GetMouseState())
	case sdl.EventWindowMouseLeave:
		change.Kind = input.ChangePointerLeave
	default:
		return
	}
	s.plugin.inputChanges = append(s.plugin.inputChanges, change)
}

// modifiers answers the input.Modifiers of SDL's mod.
func modifiers(mod sdl.Keymod) input.Modifiers {
	var modifiers input.Modifiers
	for _, pair := range [...]struct {
		mod      sdl.Keymod
		modifier input.Modifiers
	}{
		{sdl.KmodShift, input.ModifierShift},
		{sdl.KmodCtrl, input.ModifierControl},
		{sdl.KmodAlt, input.ModifierAlt},
		{sdl.KmodGUI, input.ModifierSuper},
		{sdl.KmodCaps, input.ModifierCapsLock},
		{sdl.KmodNum, input.ModifierNumLock},
	} {
		if mod&pair.mod != 0 {
			modifiers |= pair.modifier
		}
	}
	return modifiers
}

// scancodeKeys is the Key of each SDL scancode cog names, by position,
// indexed by the scancode; a scancode between them, or past the last, is
// KeyUnknown. The ISO key left of Enter is KeyBackslash, the US key it
// stands in for.
var scancodeKeys = [...]input.Key{
	sdl.ScancodeA:              input.KeyA,
	sdl.ScancodeB:              input.KeyB,
	sdl.ScancodeC:              input.KeyC,
	sdl.ScancodeD:              input.KeyD,
	sdl.ScancodeE:              input.KeyE,
	sdl.ScancodeF:              input.KeyF,
	sdl.ScancodeG:              input.KeyG,
	sdl.ScancodeH:              input.KeyH,
	sdl.ScancodeI:              input.KeyI,
	sdl.ScancodeJ:              input.KeyJ,
	sdl.ScancodeK:              input.KeyK,
	sdl.ScancodeL:              input.KeyL,
	sdl.ScancodeM:              input.KeyM,
	sdl.ScancodeN:              input.KeyN,
	sdl.ScancodeO:              input.KeyO,
	sdl.ScancodeP:              input.KeyP,
	sdl.ScancodeQ:              input.KeyQ,
	sdl.ScancodeR:              input.KeyR,
	sdl.ScancodeS:              input.KeyS,
	sdl.ScancodeT:              input.KeyT,
	sdl.ScancodeU:              input.KeyU,
	sdl.ScancodeV:              input.KeyV,
	sdl.ScancodeW:              input.KeyW,
	sdl.ScancodeX:              input.KeyX,
	sdl.ScancodeY:              input.KeyY,
	sdl.ScancodeZ:              input.KeyZ,
	sdl.Scancode1:              input.Key1,
	sdl.Scancode2:              input.Key2,
	sdl.Scancode3:              input.Key3,
	sdl.Scancode4:              input.Key4,
	sdl.Scancode5:              input.Key5,
	sdl.Scancode6:              input.Key6,
	sdl.Scancode7:              input.Key7,
	sdl.Scancode8:              input.Key8,
	sdl.Scancode9:              input.Key9,
	sdl.Scancode0:              input.Key0,
	sdl.ScancodeReturn:         input.KeyEnter,
	sdl.ScancodeEscape:         input.KeyEscape,
	sdl.ScancodeBackspace:      input.KeyBackspace,
	sdl.ScancodeTab:            input.KeyTab,
	sdl.ScancodeSpace:          input.KeySpace,
	sdl.ScancodeMinus:          input.KeyMinus,
	sdl.ScancodeEquals:         input.KeyEqual,
	sdl.ScancodeLeftBracket:    input.KeyLeftBracket,
	sdl.ScancodeRightBracket:   input.KeyRightBracket,
	sdl.ScancodeBackslash:      input.KeyBackslash,
	sdl.ScancodeNonUSHash:      input.KeyBackslash,
	sdl.ScancodeSemicolon:      input.KeySemicolon,
	sdl.ScancodeApostrophe:     input.KeyApostrophe,
	sdl.ScancodeGrave:          input.KeyGrave,
	sdl.ScancodeComma:          input.KeyComma,
	sdl.ScancodePeriod:         input.KeyPeriod,
	sdl.ScancodeSlash:          input.KeySlash,
	sdl.ScancodeCapsLock:       input.KeyCapsLock,
	sdl.ScancodeF1:             input.KeyF1,
	sdl.ScancodeF2:             input.KeyF2,
	sdl.ScancodeF3:             input.KeyF3,
	sdl.ScancodeF4:             input.KeyF4,
	sdl.ScancodeF5:             input.KeyF5,
	sdl.ScancodeF6:             input.KeyF6,
	sdl.ScancodeF7:             input.KeyF7,
	sdl.ScancodeF8:             input.KeyF8,
	sdl.ScancodeF9:             input.KeyF9,
	sdl.ScancodeF10:            input.KeyF10,
	sdl.ScancodeF11:            input.KeyF11,
	sdl.ScancodeF12:            input.KeyF12,
	sdl.ScancodePrintScreen:    input.KeyPrintScreen,
	sdl.ScancodeScrollLock:     input.KeyScrollLock,
	sdl.ScancodePause:          input.KeyPause,
	sdl.ScancodeInsert:         input.KeyInsert,
	sdl.ScancodeHome:           input.KeyHome,
	sdl.ScancodePageUp:         input.KeyPageUp,
	sdl.ScancodeDelete:         input.KeyDelete,
	sdl.ScancodeEnd:            input.KeyEnd,
	sdl.ScancodePageDown:       input.KeyPageDown,
	sdl.ScancodeRight:          input.KeyRight,
	sdl.ScancodeLeft:           input.KeyLeft,
	sdl.ScancodeDown:           input.KeyDown,
	sdl.ScancodeUp:             input.KeyUp,
	sdl.ScancodeNumLockClear:   input.KeyNumLock,
	sdl.ScancodeKPDivide:       input.KeyNumpadDivide,
	sdl.ScancodeKPMultiply:     input.KeyNumpadMultiply,
	sdl.ScancodeKPMinus:        input.KeyNumpadSubtract,
	sdl.ScancodeKPPlus:         input.KeyNumpadAdd,
	sdl.ScancodeKPEnter:        input.KeyNumpadEnter,
	sdl.ScancodeKP1:            input.KeyNumpad1,
	sdl.ScancodeKP2:            input.KeyNumpad2,
	sdl.ScancodeKP3:            input.KeyNumpad3,
	sdl.ScancodeKP4:            input.KeyNumpad4,
	sdl.ScancodeKP5:            input.KeyNumpad5,
	sdl.ScancodeKP6:            input.KeyNumpad6,
	sdl.ScancodeKP7:            input.KeyNumpad7,
	sdl.ScancodeKP8:            input.KeyNumpad8,
	sdl.ScancodeKP9:            input.KeyNumpad9,
	sdl.ScancodeKP0:            input.KeyNumpad0,
	sdl.ScancodeKPPeriod:       input.KeyNumpadDecimal,
	sdl.ScancodeNonUSBackslash: input.KeyIntlBackslash,
	sdl.ScancodeApplication:    input.KeyContextMenu,
	sdl.ScancodeKPEquals:       input.KeyNumpadEqual,
	sdl.ScancodeF13:            input.KeyF13,
	sdl.ScancodeF14:            input.KeyF14,
	sdl.ScancodeF15:            input.KeyF15,
	sdl.ScancodeF16:            input.KeyF16,
	sdl.ScancodeF17:            input.KeyF17,
	sdl.ScancodeF18:            input.KeyF18,
	sdl.ScancodeF19:            input.KeyF19,
	sdl.ScancodeF20:            input.KeyF20,
	sdl.ScancodeF21:            input.KeyF21,
	sdl.ScancodeF22:            input.KeyF22,
	sdl.ScancodeF23:            input.KeyF23,
	sdl.ScancodeF24:            input.KeyF24,
	sdl.ScancodeInternational3: input.KeyIntlYen,
	sdl.ScancodeLCtrl:          input.KeyLeftControl,
	sdl.ScancodeLShift:         input.KeyLeftShift,
	sdl.ScancodeLAlt:           input.KeyLeftAlt,
	sdl.ScancodeLGUI:           input.KeyLeftSuper,
	sdl.ScancodeRCtrl:          input.KeyRightControl,
	sdl.ScancodeRShift:         input.KeyRightShift,
	sdl.ScancodeRAlt:           input.KeyRightAlt,
	sdl.ScancodeRGUI:           input.KeyRightSuper,
	sdl.ScancodeACBack:         input.KeyBrowserBack,
}

// mouseButtonKeys is the Key of each SDL mouse button, indexed by SDL's
// button; one past the last, or the zero button, has none.
var mouseButtonKeys = [...]input.Key{
	sdl.ButtonLeft:   input.KeyMouseLeft,
	sdl.ButtonMiddle: input.KeyMouseMiddle,
	sdl.ButtonRight:  input.KeyMouseRight,
	sdl.ButtonX1:     input.KeyMouse4,
	sdl.ButtonX2:     input.KeyMouse5,
}
