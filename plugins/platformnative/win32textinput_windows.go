//go:build amd64 || arm64

package platformnative

import (
	"math"
	"unicode"
	"unicode/utf16"
	"unicode/utf8"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// The first high surrogate and the first low one, the UTF-16 units that
// carry a character past the Basic Multilingual Plane, a high one first.
const (
	highSurrogateFirst = 0xD800
	lowSurrogateFirst  = 0xDC00
)

// textInput is a window's text input: whether it is on, as a text field is
// edited there, and where the field lies, area in window space with its
// cursor's offset, if the input source was told.
type textInput struct {
	on     bool
	area   platform.Rect
	cursor int
	placed bool
}

// place has the input method of handle's window compose over the field,
// converted to client pixels at scale, the window's as last reported, and
// show its candidates beside it, unless the input source was not told where
// the field lies: the rect is grown to whole pixels, so that it covers the
// field.
func (text *textInput) place(handle win32.Window, scale float32) {
	if !text.placed {
		return
	}
	perPoint := float64(scale)
	win32.PlaceInputMethod(handle, win32.InputMethodPlace{
		Area: win32.Rectangle{
			Left:   int32(math.Floor(float64(text.area.X) * perPoint)),
			Top:    int32(math.Floor(float64(text.area.Y) * perPoint)),
			Right:  int32(math.Ceil(float64(text.area.X+text.area.Width) * perPoint)),
			Bottom: int32(math.Ceil(float64(text.area.Y+text.area.Height) * perPoint)),
		},
		CursorX: int32(math.Round((float64(text.area.X) + float64(text.cursor)) * perPoint)),
	})
}

// reportCharacter has the next AppendChanges report the character of
// received, a WM_CHAR or a WM_UNICHAR, as text where its window's text input
// is on, as SDL reports it: a WM_CHAR's high surrogate is kept until the
// next WM_CHAR, and dropped with it unless that is its low one, and a
// character that is no Unicode scalar value, as a stray surrogate, or a
// control character, as Backspace and Enter type, is dropped. A WM_CHAR
// received while the text input is off forgets a high surrogate kept.
func (state *nativeState) reportCharacter(received receivedMessage) {
	keyboard := &state.keyboard
	index := state.find(received.window)
	if index < 0 || !state.windows[index].textInput.on {
		keyboard.highSurrogate = 0
		return
	}
	char := rune(received.wParam)
	if received.message == win32.MessageCharacter {
		char = rune(uint16(received.wParam))
		high := keyboard.highSurrogate
		keyboard.highSurrogate = 0
		switch {
		case char >= highSurrogateFirst && char < lowSurrogateFirst:
			keyboard.highSurrogate = char
			return
		case high != 0:
			if !utf16.IsSurrogate(char) {
				return
			}
			char = utf16.DecodeRune(high, char)
		}
	}
	if !utf8.ValidRune(char) || unicode.IsControl(char) {
		return
	}
	state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeText, Window: received.window, Char: char})
}
