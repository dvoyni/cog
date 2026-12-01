package ui

import (
	"sort"
	"strings"
	"unicode/utf8"
)

// textMask is how a text shows with each of its characters as one rune.
type textMask struct {
	text string
	mask rune
	// shown is the text as it shows.
	shown string
	// characterStarts are where the characters of text start, and at last its length.
	characterStarts []int
	// isUsed is whether the tree came across a field that shows it since its last LayOut ended.
	isUsed bool
}

// newTextMask answers how text, whose characters start at characterStarts, shows masked by mask.
func newTextMask(text string, mask rune, characterStarts []int) *textMask {
	return &textMask{
		text:            text,
		mask:            mask,
		shown:           strings.Repeat(string(mask), len(characterStarts)),
		characterStarts: append(characterStarts, len(text)),
	}
}

// show answers text, whose mask it is, as it shows: as it is for none.
func (mask *textMask) show(text string) string {
	if mask == nil {
		return text
	}
	return mask.shown
}

// findShownOffset answers where the character that offset lies in starts in the text as it shows.
func (mask *textMask) findShownOffset(offset int) int {
	if mask == nil {
		return offset
	}
	character := sort.SearchInts(mask.characterStarts, offset+1) - 1
	return character * utf8.RuneLen(mask.mask)
}

// findOffset answers where the character that starts at shownOffset in the text as it shows starts.
func (mask *textMask) findOffset(shownOffset int) int {
	if mask == nil {
		return shownOffset
	}
	return mask.characterStarts[shownOffset/utf8.RuneLen(mask.mask)]
}
