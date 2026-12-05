package gogpu

import (
	"slices"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/gogpu/gpucontext"
)

// inputSource is the plugin's input.KeyboardMouseSocket: it reports the
// input and the focus changes the window system's windows report to it, and
// labels the keys as gogpu's App does. input calls it on the main thread
// alone.
type inputSource struct {
	// plugin holds what the next AppendChanges reports.
	plugin *Plugin
}

// AppendChanges appends to changes the input and focus changes the windows
// reported since its last call, in the order they happened, and answers it.
func (s inputSource) AppendChanges(changes []input.Change) []input.Change {
	changes = append(changes, s.plugin.inputChanges...)
	s.plugin.inputChanges = s.plugin.inputChanges[:0]
	s.plugin.pumpedInputChangeCount = 0
	s.plugin.inputCollected = true
	return changes
}

// Label answers the character the current layout prints on key, unshifted,
// as gogpu's App labels the key of the same name, or 0: for a key gogpu does
// not name, and before the adapter's request or after the instance's
// release.
func (s inputSource) Label(key input.Key) rune {
	gogpuKey := slices.Index(keyboardKeys[:], key)
	if s.plugin.app == nil || gogpuKey < 0 {
		return 0
	}
	return s.plugin.app.KeyLabel(gpucontext.Key(gogpuKey))
}

// SetEdited does nothing: the windows keep the system's own text input, on
// whether a text field is edited or not.
func (inputSource) SetEdited(platform.Window, bool) {}

// SetEditedArea does nothing: the system places its input method's
// candidates where it does without one.
func (inputSource) SetEditedArea(platform.Window, platform.Rect, int) {}

// reportPointer reports event in window from the next AppendChanges, a
// finger's or a stylus's as reportTouch does. A mouse's cancel, and a button
// no Key names, report nothing.
func (s inputSource) reportPointer(window platform.Window, event gpucontext.PointerEvent) {
	change := input.Change{Window: window, Position: platform.Point{X: float32(event.X), Y: float32(event.Y)}}
	if event.PointerType == gpucontext.PointerTypeTouch || event.PointerType == gpucontext.PointerTypePen {
		s.reportTouch(change, event)
		return
	}
	switch event.Type {
	case gpucontext.PointerMove:
		change.Kind = input.ChangePointerMove
		change.PointerDelta = platform.Point{X: float32(event.DeltaX), Y: float32(event.DeltaY)}
	case gpucontext.PointerEnter:
		change.Kind = input.ChangePointerEnter
	case gpucontext.PointerLeave:
		change.Kind = input.ChangePointerLeave
	case gpucontext.PointerDown, gpucontext.PointerUp:
		if event.Button < 0 || int(event.Button) >= len(mouseButtonKeys) {
			return
		}
		change.Kind = input.ChangeKey
		change.Key = mouseButtonKeys[event.Button]
		change.Pressed = event.Type == gpucontext.PointerDown
		change.Modifiers = input.Modifiers(event.Modifiers)
	default:
		return
	}
	s.plugin.inputChanges = append(s.plugin.inputChanges, change)
}

// reportTouch reports event, a finger's or a stylus's, from the next
// AppendChanges as touch, change naming its window and position, when it is
// the primary pointer's, the one down
// first while no other was: its down as the pointer's enter and
// KeyMouseLeft's press, its moves, its up as the release and a leave, and its
// cancel as the leave alone, from which input makes up the release. Any other
// pointer's events report nothing, so one still down as the primary lifts
// drives nothing until a new touch.
func (s inputSource) reportTouch(change input.Change, event gpucontext.PointerEvent) {
	if !event.IsPrimary {
		return
	}
	change.PointerKind = input.PointerKindTouch
	press := change
	press.Kind = input.ChangeKey
	press.Key = input.KeyMouseLeft
	press.Modifiers = input.Modifiers(event.Modifiers)
	switch event.Type {
	case gpucontext.PointerDown:
		change.Kind = input.ChangePointerEnter
		press.Pressed = true
		s.plugin.inputChanges = append(s.plugin.inputChanges, change, press)
	case gpucontext.PointerMove:
		change.Kind = input.ChangePointerMove
		s.plugin.inputChanges = append(s.plugin.inputChanges, change)
	case gpucontext.PointerUp, gpucontext.PointerCancel:
		if event.Type == gpucontext.PointerUp {
			s.plugin.inputChanges = append(s.plugin.inputChanges, press)
		}
		change.Kind = input.ChangePointerLeave
		s.plugin.inputChanges = append(s.plugin.inputChanges, change)
	}
}

// reportKey reports from the next AppendChanges key pressed in window, or
// released when pressed is false, with modifiers. input tells a press that
// repeats.
func (s inputSource) reportKey(window platform.Window, key gpucontext.Key, modifiers gpucontext.Modifiers, pressed bool) {
	change := input.Change{Kind: input.ChangeKey, Window: window, Pressed: pressed, Modifiers: input.Modifiers(modifiers)}
	if int(key) < len(keyboardKeys) {
		change.Key = keyboardKeys[key]
	}
	s.plugin.inputChanges = append(s.plugin.inputChanges, change)
}

// reportFocus reports window's gain of the focus, or its loss when focused is
// false, from the next Pump, for platform's window state, and from the next
// AppendChanges, in order with the keys.
func (s inputSource) reportFocus(window platform.Window, focused bool) {
	s.plugin.changes = append(s.plugin.changes, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: window, Focused: focused})
	s.plugin.inputChanges = append(s.plugin.inputChanges, input.Change{Kind: input.ChangeFocus, Window: window, Focused: focused})
}

// reportLayoutChanged reports from the next AppendChanges that the keyboard
// layout changed, so input asks for the new labels.
func (s inputSource) reportLayoutChanged() {
	s.plugin.inputChanges = append(s.plugin.inputChanges, input.Change{Kind: input.ChangeLayout})
}

// reportScroll reports event's scroll over window from the next
// AppendChanges, in lines where gogpu counts lines and in points otherwise, with
// the pointer's position and the modifiers it carries.
func (s inputSource) reportScroll(window platform.Window, event gpucontext.ScrollEvent) {
	s.plugin.inputChanges = append(s.plugin.inputChanges, input.Change{
		Kind:        input.ChangeScroll,
		Window:      window,
		ScrollDelta: platform.Point{X: float32(event.DeltaX), Y: float32(event.DeltaY)},
		ScrollLines: event.DeltaMode == gpucontext.ScrollDeltaLine,
		Position:    platform.Point{X: float32(event.X), Y: float32(event.Y)},
		Modifiers:   input.Modifiers(event.Modifiers),
	})
}

// reportText reports each character of text typed in window from the next
// AppendChanges, in order.
func (s inputSource) reportText(window platform.Window, text string) {
	for _, character := range text {
		s.plugin.inputChanges = append(s.plugin.inputChanges, input.Change{Kind: input.ChangeText, Window: window, Char: character})
	}
}

// keyboardKeys is the Key of each gogpu key cog names, indexed by gogpu's
// key; a key between them, or past the last, is KeyUnknown.
var keyboardKeys = [...]input.Key{
	gpucontext.KeyA:              input.KeyA,
	gpucontext.KeyB:              input.KeyB,
	gpucontext.KeyC:              input.KeyC,
	gpucontext.KeyD:              input.KeyD,
	gpucontext.KeyE:              input.KeyE,
	gpucontext.KeyF:              input.KeyF,
	gpucontext.KeyG:              input.KeyG,
	gpucontext.KeyH:              input.KeyH,
	gpucontext.KeyI:              input.KeyI,
	gpucontext.KeyJ:              input.KeyJ,
	gpucontext.KeyK:              input.KeyK,
	gpucontext.KeyL:              input.KeyL,
	gpucontext.KeyM:              input.KeyM,
	gpucontext.KeyN:              input.KeyN,
	gpucontext.KeyO:              input.KeyO,
	gpucontext.KeyP:              input.KeyP,
	gpucontext.KeyQ:              input.KeyQ,
	gpucontext.KeyR:              input.KeyR,
	gpucontext.KeyS:              input.KeyS,
	gpucontext.KeyT:              input.KeyT,
	gpucontext.KeyU:              input.KeyU,
	gpucontext.KeyV:              input.KeyV,
	gpucontext.KeyW:              input.KeyW,
	gpucontext.KeyX:              input.KeyX,
	gpucontext.KeyY:              input.KeyY,
	gpucontext.KeyZ:              input.KeyZ,
	gpucontext.Key0:              input.Key0,
	gpucontext.Key1:              input.Key1,
	gpucontext.Key2:              input.Key2,
	gpucontext.Key3:              input.Key3,
	gpucontext.Key4:              input.Key4,
	gpucontext.Key5:              input.Key5,
	gpucontext.Key6:              input.Key6,
	gpucontext.Key7:              input.Key7,
	gpucontext.Key8:              input.Key8,
	gpucontext.Key9:              input.Key9,
	gpucontext.KeyF1:             input.KeyF1,
	gpucontext.KeyF2:             input.KeyF2,
	gpucontext.KeyF3:             input.KeyF3,
	gpucontext.KeyF4:             input.KeyF4,
	gpucontext.KeyF5:             input.KeyF5,
	gpucontext.KeyF6:             input.KeyF6,
	gpucontext.KeyF7:             input.KeyF7,
	gpucontext.KeyF8:             input.KeyF8,
	gpucontext.KeyF9:             input.KeyF9,
	gpucontext.KeyF10:            input.KeyF10,
	gpucontext.KeyF11:            input.KeyF11,
	gpucontext.KeyF12:            input.KeyF12,
	gpucontext.KeyF13:            input.KeyF13,
	gpucontext.KeyF14:            input.KeyF14,
	gpucontext.KeyF15:            input.KeyF15,
	gpucontext.KeyF16:            input.KeyF16,
	gpucontext.KeyF17:            input.KeyF17,
	gpucontext.KeyF18:            input.KeyF18,
	gpucontext.KeyF19:            input.KeyF19,
	gpucontext.KeyF20:            input.KeyF20,
	gpucontext.KeyF21:            input.KeyF21,
	gpucontext.KeyF22:            input.KeyF22,
	gpucontext.KeyF23:            input.KeyF23,
	gpucontext.KeyF24:            input.KeyF24,
	gpucontext.KeyEscape:         input.KeyEscape,
	gpucontext.KeyTab:            input.KeyTab,
	gpucontext.KeyBackspace:      input.KeyBackspace,
	gpucontext.KeyEnter:          input.KeyEnter,
	gpucontext.KeySpace:          input.KeySpace,
	gpucontext.KeyInsert:         input.KeyInsert,
	gpucontext.KeyDelete:         input.KeyDelete,
	gpucontext.KeyHome:           input.KeyHome,
	gpucontext.KeyEnd:            input.KeyEnd,
	gpucontext.KeyPageUp:         input.KeyPageUp,
	gpucontext.KeyPageDown:       input.KeyPageDown,
	gpucontext.KeyLeft:           input.KeyLeft,
	gpucontext.KeyRight:          input.KeyRight,
	gpucontext.KeyUp:             input.KeyUp,
	gpucontext.KeyDown:           input.KeyDown,
	gpucontext.KeyLeftShift:      input.KeyLeftShift,
	gpucontext.KeyRightShift:     input.KeyRightShift,
	gpucontext.KeyLeftControl:    input.KeyLeftControl,
	gpucontext.KeyRightControl:   input.KeyRightControl,
	gpucontext.KeyLeftAlt:        input.KeyLeftAlt,
	gpucontext.KeyRightAlt:       input.KeyRightAlt,
	gpucontext.KeyLeftSuper:      input.KeyLeftSuper,
	gpucontext.KeyRightSuper:     input.KeyRightSuper,
	gpucontext.KeyMinus:          input.KeyMinus,
	gpucontext.KeyEqual:          input.KeyEqual,
	gpucontext.KeyLeftBracket:    input.KeyLeftBracket,
	gpucontext.KeyRightBracket:   input.KeyRightBracket,
	gpucontext.KeyBackslash:      input.KeyBackslash,
	gpucontext.KeySemicolon:      input.KeySemicolon,
	gpucontext.KeyApostrophe:     input.KeyApostrophe,
	gpucontext.KeyGrave:          input.KeyGrave,
	gpucontext.KeyComma:          input.KeyComma,
	gpucontext.KeyPeriod:         input.KeyPeriod,
	gpucontext.KeySlash:          input.KeySlash,
	gpucontext.KeyIntlBackslash:  input.KeyIntlBackslash,
	gpucontext.KeyIntlYen:        input.KeyIntlYen,
	gpucontext.KeyNumpad0:        input.KeyNumpad0,
	gpucontext.KeyNumpad1:        input.KeyNumpad1,
	gpucontext.KeyNumpad2:        input.KeyNumpad2,
	gpucontext.KeyNumpad3:        input.KeyNumpad3,
	gpucontext.KeyNumpad4:        input.KeyNumpad4,
	gpucontext.KeyNumpad5:        input.KeyNumpad5,
	gpucontext.KeyNumpad6:        input.KeyNumpad6,
	gpucontext.KeyNumpad7:        input.KeyNumpad7,
	gpucontext.KeyNumpad8:        input.KeyNumpad8,
	gpucontext.KeyNumpad9:        input.KeyNumpad9,
	gpucontext.KeyNumpadDecimal:  input.KeyNumpadDecimal,
	gpucontext.KeyNumpadDivide:   input.KeyNumpadDivide,
	gpucontext.KeyNumpadMultiply: input.KeyNumpadMultiply,
	gpucontext.KeyNumpadSubtract: input.KeyNumpadSubtract,
	gpucontext.KeyNumpadAdd:      input.KeyNumpadAdd,
	gpucontext.KeyNumpadEnter:    input.KeyNumpadEnter,
	gpucontext.KeyNumpadEqual:    input.KeyNumpadEqual,
	gpucontext.KeyCapsLock:       input.KeyCapsLock,
	gpucontext.KeyScrollLock:     input.KeyScrollLock,
	gpucontext.KeyNumLock:        input.KeyNumLock,
	gpucontext.KeyPrintScreen:    input.KeyPrintScreen,
	gpucontext.KeyPause:          input.KeyPause,
	gpucontext.KeyContextMenu:    input.KeyContextMenu,
	gpucontext.KeyBrowserBack:    input.KeyBrowserBack,
}

// mouseButtonKeys is the Key of each gogpu button, indexed by gogpu's button;
// one past the last, the pen's eraser, or below the first, no button, has
// none.
var mouseButtonKeys = [...]input.Key{
	gpucontext.ButtonLeft:   input.KeyMouseLeft,
	gpucontext.ButtonMiddle: input.KeyMouseMiddle,
	gpucontext.ButtonRight:  input.KeyMouseRight,
	gpucontext.ButtonX1:     input.KeyMouse4,
	gpucontext.ButtonX2:     input.KeyMouse5,
}
