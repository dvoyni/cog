package font_test

import (
	"os"
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/canvas/font"
)

func TestARuneOfALanguageOfItsOwnIsDrawnByThatLanguagesFontAndShapedInIt(t *testing.T) {
	// The set serves ja with Noto Sans JP, and every other language with its
	// default font, JetBrains Mono, whose i in Turkish is a glyph of its
	// own. Of three i, in a run in English, the second is in ja and the third
	// in tr.
	set := loadSetServingJapanese(t)
	var shaper font.Shaper
	english := shaper.LayOut(font.Input{Set: set, Runes: []rune("i"), Language: "en", Em: 10}).Glyphs[0]
	turkish := shaper.LayOut(font.Input{Set: set, Runes: []rune("i"), Language: "tr", Em: 10}).Glyphs[0]
	if english.ID == turkish.ID {
		t.Fatalf("JetBrains Mono draws i in tr as it does in en, glyph %d, want a glyph of its own", english.ID)
	}

	layout := shaper.LayOut(font.Input{Set: set, Runes: []rune("iii"), RuneLanguages: []string{"", "ja", "tr"}, Language: "en", Em: 10})

	if len(layout.Glyphs) != 3 {
		t.Fatalf("iii is drawn by %+v, want three glyphs", layout.Glyphs)
	}
	for index, want := range []font.Glyph{english, {Font: set.LanguageFont("ja")}, turkish} {
		got := layout.Glyphs[index]
		if got.Font != want.Font || want.ID != 0 && got.ID != want.ID {
			t.Errorf("i %d is glyph %d of the font %+v, want glyph %d of %+v", index, got.ID, got.Font.Font(), want.ID, want.Font.Font())
		}
	}
	expectNear(t, "the line's height, the run's language's", layout.Size.Y, set.LanguageFont("en").Metrics(10).LineHeight)
}

func TestACharacterMissingInItsRunesLanguageAloneIsMissing(t *testing.T) {
	// 今 is in Noto Sans JP, which serves ja, and not in JetBrains Mono: of
	// two in a run in ja, the second is in en, whose fonts lack it.
	set := loadSetServingJapanese(t)
	var shaper font.Shaper
	layout := shaper.LayOut(font.Input{Set: set, Runes: []rune("今今"), RuneLanguages: []string{"", "en"}, Language: "ja", Em: 10})

	if !slices.Equal(layout.MissingRunes, []int{1}) {
		t.Errorf("the runes missing are %v, want the second alone", layout.MissingRunes)
	}
}

func TestRunesOfALanguageOfTheirOwnAreJoinedAndOrderedAsTheirRunIs(t *testing.T) {
	// A line of both directions, with Arabic, which its fonts shape alike
	// whether asked for it or not, given to a word, to a number's middle
	// digit and to two letters within a word, none kerned to what is beside
	// them: each glyph, still joined to its neighbours, and each cluster lie
	// where they do in the run of one language, wrapped or not.
	set := loadDefaultFont(t, "notosansarabic.ttf")
	runes := []rune("abc مرحبا 123 بالعالم")
	languages := make([]string, len(runes))
	for _, index := range []int{4, 5, 6, 7, 8, 11, 15, 16} {
		languages[index] = "ar"
	}
	var shaper font.Shaper
	for _, wrapWidth := range []float32{0, 60} {
		input := font.Input{Set: set, Runes: runes, Em: 10, WrapWidth: wrapWidth}
		whole := shaper.LayOut(input)
		input.RuneLanguages = languages
		cut := shaper.LayOut(input)

		expectWidths(t, "the lines", cut.LineWidths, whole.LineWidths...)
		if !slices.Equal(cut.Glyphs, whole.Glyphs) {
			t.Errorf("wrapped at %v, the glyphs are %+v, want %+v", wrapWidth, cut.Glyphs, whole.Glyphs)
		}
		if !slices.EqualFunc(cut.ClusterPositions, whole.ClusterPositions, isNearVec2) {
			t.Errorf("wrapped at %v, the clusters are at %v, want %v", wrapWidth, cut.ClusterPositions, whole.ClusterPositions)
		}
	}
}

func TestRuneLanguagesOfAnotherLengthThanTheRunesPanic(t *testing.T) {
	set := loadDefaultFont(t, "")
	var shaper font.Shaper
	defer func() {
		if recover() == nil {
			t.Error("a language for one rune of two laid out without a panic, want one")
		}
	}()
	shaper.LayOut(font.Input{Set: set, Runes: []rune("ab"), RuneLanguages: []string{"ja"}, Em: 10})
}

// loadSetServingJapanese loads a set whose default font is JetBrains Mono,
// Noto Sans JP serving ja.
func loadSetServingJapanese(t *testing.T) *font.Set {
	t.Helper()
	set, failures := font.Load(os.DirFS("../testdata/fonts"), font.SetDescriptor{
		Languages: []font.LanguageFonts{{Languages: []string{"ja"}, Fonts: []font.Font{{Path: "notosansjp.ttf"}}}},
	})
	if len(failures) != 0 {
		t.Fatal(failures)
	}
	return set
}
