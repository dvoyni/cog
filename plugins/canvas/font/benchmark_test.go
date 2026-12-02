package font_test

import (
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/canvas/font"
)

// BenchmarkLayOut lays out text new to the shaper, as a label is the first
// time it is drawn: a label on one line, and paragraphs wrapped onto many.
func BenchmarkLayOut(b *testing.B) {
	set := loadDefaultFont(b, "notosansarabic.ttf")
	for _, run := range []struct {
		name, text string
		wrapWidth  float32
	}{
		{name: "label", text: "Start the game"},
		{name: "wrapped paragraph", text: strings.Repeat("The quick brown fox jumps over the lazy dog. ", 10), wrapWidth: 200},
		{name: "wrapped paragraph of both directions", text: strings.Repeat("مرحبا بالعالم abc نص 123 ", 10), wrapWidth: 200},
	} {
		b.Run(run.name, func(b *testing.B) {
			var shaper font.Shaper
			input := font.Input{Set: set, Runes: []rune(run.text), Em: 10, WrapWidth: run.wrapWidth}
			b.ReportAllocs()
			for b.Loop() {
				shaper.LayOut(input)
			}
		})
	}
}
