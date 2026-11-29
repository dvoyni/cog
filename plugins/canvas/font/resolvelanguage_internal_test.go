package font

import (
	"testing"

	"github.com/go-text/typesetting/di"
	gotext "github.com/go-text/typesetting/font"
	"github.com/go-text/typesetting/language"
	"github.com/go-text/typesetting/shaping"
)

func TestARunesLanguageIsResolvedForAScriptAsGoTextResolvesARuns(t *testing.T) {
	// go-text resolves the one language its segmenter is given for each
	// run's script, which resolveLanguage does for a rune's own: over
	// languages it knows and one it does not, each in text of a script it is
	// written in and of others.
	faces := oneFaceFontmap{face: gotext.NewFace(findBuiltInFont())}
	var segmenter shaping.Segmenter
	for _, tag := range []string{"en", "ja", "zh-Hans", "ar", "tr", "fr-BE", "unheard"} {
		for _, text := range []string{"a", "ب", "今", "あ", "한", "!"} {
			input := shaping.Input{Text: []rune(text), RunEnd: 1, Direction: di.DirectionLTR, Language: language.NewLanguage(tag)}
			run := segmenter.Split(input, faces)[0]
			if got := resolveLanguage(tag, run.Script); got != run.Language {
				t.Errorf("%s of %q is resolved as %q, want %q, as go-text resolves it", tag, text, got, run.Language)
			}
		}
	}
}

// oneFaceFontmap draws every rune with one face.
type oneFaceFontmap struct{ face *gotext.Face }

// ResolveFace answers the fontmap's face.
func (m oneFaceFontmap) ResolveFace(rune) *gotext.Face { return m.face }
