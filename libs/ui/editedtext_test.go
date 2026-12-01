package ui_test

import (
	"testing"
	"unicode"

	"github.com/dvoyni/cog/libs/ui"
)

// newSetUpTypist answers a typist editing a field with ID 1 of text, set up by set, at (0, 0), 100
// units by 20, with the caret at the end.
func newSetUpTypist(t *testing.T, text string, set func(field element) element) *typist {
	typist := newTypist(t, map[gameID]string{1: text}, func(tree *tree, texts map[gameID]string) []element {
		return []element{set(declareField(tree, 1, texts[1]))}
	})
	typist.press(ui.ButtonLeft, 5, 5)
	typist.expectStep("start 1")
	return typist
}

// limitTo answers what limits a field to a count of characters.
func limitTo(characterCount int) func(field element) element {
	return func(field element) element { return field.MaxLength(characterCount) }
}

func TestAFieldTakesNoMoreCharactersThanItsMaxLength(t *testing.T) {
	typist := newSetUpTypist(t, "a", limitTo(3))
	typist.typeText("bcd")
	typist.expectStep("edit 1 ab", "edit 1 abc")
	// An accent is of the character before it.
	typist.typeText(accent + "x")
	typist.expectStep("edit 1 abc" + accent)
	typist.tapKeys(keyBackspace)
	typist.typeText("é")
	typist.expectStep("edit 1 ab", "edit 1 abé")
}

func TestWhatIsSelectedMakesRoomForWhatTakesItsPlace(t *testing.T) {
	typist := newSetUpTypist(t, "abc", limitTo(3))
	typist.tapKeysWithShift(keyLeft, keyLeft)
	typist.typeText("xyz")
	typist.expectStep("edit 1 ax", "edit 1 axy")
}

// What is selected stays where nothing takes its place.
func TestATextLongerThanItsMaxLengthTakesNothing(t *testing.T) {
	typist := newSetUpTypist(t, "abcd", limitTo(2))
	typist.typeText("x")
	typist.tapKeysWithShift(keyLeft)
	typist.typeText("x")
	typist.expectStep()
	typist.expectSelection("typed over", 3, 3, 4)
	typist.tapKeysWithShift(keyLeft, keyLeft)
	typist.typeText("x")
	typist.expectStep("edit 1 ax")
}

func TestAFieldOfNoLengthTakesNothing(t *testing.T) {
	typist := newSetUpTypist(t, "", limitTo(0))
	typist.typeText("x" + accent)
	typist.expectStep()
	typist.expectEditing(1)
}

func TestAFieldLeavesOutTheRunesItDoesNotAllow(t *testing.T) {
	typist := newSetUpTypist(t, "1", func(field element) element { return field.AllowRunes(unicode.IsDigit) })
	typist.typeText("a2-3")
	typist.expectStep("edit 1 12", "edit 1 123")
	typist.tapKeysWithShift(keyLeft)
	typist.typeText("x")
	typist.expectStep()
	typist.expectSelection("typed over", 2, 2, 3)
	// What is declared is not asked of.
	typist.texts[1] = "a"
	typist.layOut()
	typist.tapKeys(keyBackspace)
	typist.expectStep("edit 1 ")
}

// What is inserted at once is cut at a character, whatever is behind the caret.
func TestTextInsertedIsCutToWhatTheFieldTakes(t *testing.T) {
	cases := map[string]struct {
		text     string
		from, to int
		length   int
		inserted string
		want     string
	}{
		"all of it":             {"ad", 1, 1, 4, "bc", "abcd"},
		"a part":                {"ad", 1, 1, 3, "bc", "abd"},
		"a part over some":      {"axyd", 1, 3, 3, "bc", "abd"},
		"none":                  {"ad", 1, 1, 2, "bc", ""},
		"whole characters":      {"", 0, 0, 2, "e" + accent + "e" + accent + "e" + accent, "e" + accent + "e" + accent},
		"an accent":             {"ab", 2, 2, 2, accent + "c", "ab" + accent},
		"an accent on too much": {"abc", 3, 3, 2, accent, ""},
		"breaks and controls":   {"", 0, 0, 3, "a\n\tb\u2028\x00c\r\nd", "abc"},
		"nothing":               {"ab", 0, 2, 5, "", ""},
		"nothing typable":       {"ab", 0, 2, 5, "\n", ""},
		"what is not UTF-8":     {"", 0, 0, 5, "a\xffb", "a\ufffdb"},
	}
	for name, test := range cases {
		t.Run(name, func(t *testing.T) {
			typist := newSetUpTypist(t, test.text, limitTo(test.length))
			typist.ask(func(tree *tree) {
				tree.SetSelection(1, test.from, test.to)
				tree.InsertText(1, test.inserted)
			})
			var want []string
			if test.want != "" {
				want = []string{"edit 1 " + test.want}
			}
			typist.expectStep(want...)
		})
	}
}
