package canvas

import (
	"os"
	"slices"
	"testing"
	"testing/fstest"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas/font"
)

func TestARunsClustersAreItsGraphemesEachStartingAtItsByteOfTheText(t *testing.T) {
	// é is two bytes, x and its combining accent one cluster of three, a
	// carriage return and newline one cluster of two, and the byte that is no
	// UTF-8 a cluster of one.
	library, _, _ := makeLibraryOverFiles(t, &Config{}, fstest.MapFS{})
	layout := library.Layout(Text{String: "é x́\r\n\xffb", Size: 10})

	expectOfEachCluster(t, "é, a space, x and its accent, a break, a bad byte and b start at", layout, layout.ClusterStart, 0, 2, 3, 6, 8, 9, 10)
	empty := library.Layout(Text{Size: 10})
	expectOfEachCluster(t, "the empty run starts at", empty, empty.ClusterStart, 0)
}

func TestTheClustersOfSpansAreOfTheirTextsEndToEndAnIconTheObjectCharacter(t *testing.T) {
	// The icon is U+FFFC, three bytes, whatever its span's Text holds.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, makeIconPictures(t))
	writer.RegisterIcon("square", IconDescriptor{Image: ImageFromFile("square.png")})

	spans := library.Layout(Text{Spans: []Span{{Text: "é"}, {Icon: "square", Text: "unread"}, {Text: "ab"}}, Size: 10})
	expectOfEachCluster(t, "é, the icon, a and b start at", spans, spans.ClusterStart, 0, 2, 5, 6, 7)
	markup := library.Layout(Text{String: `\c:#f00{é}\i:square ab`, Markup: true, Size: 10})
	expectOfEachCluster(t, "the markup read, é, the icon, a space, a and b, start at", markup, markup.ClusterStart, 0, 2, 5, 6, 7, 8)
}

func TestAClusterLiesOnTheLineItsBreakOrWrapPutsItOn(t *testing.T) {
	library, _, _ := makeLibraryOverFiles(t, &Config{}, fstest.MapFS{})

	broken := library.Layout(Text{String: "ab\nc\n", Size: 10})
	expectOfEachCluster(t, "a hard break's cluster ends its line, on lines", broken, broken.ClusterLine, 0, 0, 0, 1, 1, 2)
	// Three letters fit 20 units, and the space the line wraps at ends it.
	wrapped := library.Layout(Text{String: "ab cd", Size: 10, WrapWidth: 20})
	expectOfEachCluster(t, "wrapped at a space, on lines", wrapped, wrapped.ClusterLine, 0, 0, 0, 1, 1, 1)
}

func TestAWordStartsAndEndsWhereUnicodeBreaksIt(t *testing.T) {
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	japanese := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansjp.ttf"}})
	for label, want := range map[string]struct {
		text   Text
		starts []int
		ends   []int
	}{
		"punctuation and spaces are of no word": {text: Text{String: "can't stop, 3.14"}, starts: []int{0, 6, 12}, ends: []int{5, 10, 16}},
		// An ideograph is a word of its own, so each word starts where the one
		// before it ends.
		"ideographs":                 {text: Text{String: "日本語文 章", Font: japanese}, starts: []int{0, 1, 2, 3, 5}, ends: []int{1, 2, 3, 4, 6}},
		"words around a hard break":  {text: Text{String: "ab\r\ncd"}, starts: []int{0, 3}, ends: []int{2, 5}},
		"a word of a combining mark": {text: Text{String: "x́y z"}, starts: []int{0, 3}, ends: []int{2, 4}},
		"spaces alone":               {text: Text{String: "  "}},
		"the empty run":              {},
	} {
		layout := library.Layout(want.text)
		var starts, ends []int
		for cluster := range layout.ClusterCount() + 1 {
			if layout.IsWordStart(cluster) {
				starts = append(starts, cluster)
			}
			if layout.IsWordEnd(cluster) {
				ends = append(ends, cluster)
			}
		}
		if !slices.Equal(starts, want.starts) || !slices.Equal(ends, want.ends) {
			t.Errorf("%s: words start at clusters %v and end at %v, want %v and %v", label, starts, ends, want.starts, want.ends)
		}
	}
}

func TestAnIconIsOfNoWord(t *testing.T) {
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, makeIconPictures(t))
	writer.RegisterIcon("square", IconDescriptor{Image: ImageFromFile("square.png")})

	layout := library.Layout(Text{Spans: []Span{{Text: "ab"}, {Icon: "square"}, {Text: "cd"}}, Size: 10})
	if !layout.IsWordEnd(2) || layout.IsWordStart(2) || !layout.IsWordStart(3) {
		t.Errorf("around the icon, a word ends at its start %v, starts at its start %v and starts after it %v, want an end, no start and a start", layout.IsWordEnd(2), layout.IsWordStart(2), layout.IsWordStart(3))
	}
}

func TestAPointAnswersTheClusterOfItsLineStartingNearestIt(t *testing.T) {
	// Letters are 6 units wide at an em of 10. "ab cd" wrapped at 20 breaks at
	// its space, and "abcde" within its word, after three letters.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	japanese := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansjp.ttf"}})
	hardBreak := Text{String: "ab\ncd", Size: 10}
	wrapped := Text{String: "ab cd", Size: 10, WrapWidth: 20}
	split := Text{String: "abcde", Size: 10, WrapWidth: 20}
	ideographs := Text{String: "日本語日本語", Font: japanese, Size: 10, WrapWidth: 40}
	for label, want := range map[string]struct {
		text    Text
		x       float32
		line    int
		cluster int
	}{
		"before the first letter":                {text: hardBreak, x: -100, line: 0, cluster: 0},
		"a letter's left half":                   {text: hardBreak, x: 8.9, line: 0, cluster: 1},
		"a letter's right half":                  {text: hardBreak, x: 9.1, line: 0, cluster: 2},
		"past a line ending in a break":          {text: hardBreak, x: 100, line: 0, cluster: 2},
		"above the box":                          {text: hardBreak, x: 100, line: -5, cluster: 2},
		"past the last line":                     {text: hardBreak, x: 100, line: 1, cluster: 5},
		"below the box":                          {text: hardBreak, x: 0, line: 7, cluster: 3},
		"past a line wrapped at a space":         {text: wrapped, x: 100, line: 0, cluster: 2},
		"past a line wrapped within a word":      {text: split, x: 100, line: 0, cluster: 3},
		"a letter's left half before a split":    {text: split, x: 13, line: 0, cluster: 2},
		"past a line wrapped between ideographs": {text: ideographs, x: 100, line: 0, cluster: 4},
		"the empty run":                          {x: 100, line: 0, cluster: 0},
	} {
		layout := library.Layout(want.text)
		lineHeight := layout.Size().Y / float32(layout.LineCount())
		point := m.Vec2{X: want.x, Y: (float32(want.line) + 0.5) * lineHeight}
		if cluster := layout.ClusterAt(point); cluster != want.cluster {
			t.Errorf("%s: the cluster at %v is %d, want %d", label, point, cluster, want.cluster)
		}
	}
}

func TestAPointAtAClustersPositionAnswersItInRightToLeftAndMixedText(t *testing.T) {
	// "ab ", two Arabic letters spaced and " cd": the first letter's right
	// edge, where it starts, is the left edge of the space after the Arabic.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	arabic := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansarabic.ttf"}})
	mixed := library.Layout(Text{String: "ab ب ب cd", Font: arabic, Size: 10})
	rightToLeft := library.Layout(Text{String: "ب ب", Font: arabic, Size: 10})

	for label, layout := range map[string]TextLayout{"mixed text": mixed, "right-to-left text": rightToLeft} {
		for cluster := range layout.ClusterCount() + 1 {
			position := layout.ClusterPosition(cluster)
			if got := layout.ClusterPosition(layout.ClusterAt(position)); got != position {
				t.Errorf("%s: the cluster at cluster %d's position %v is at %v, want there", label, cluster, position, got)
			}
		}
	}
	shared := mixed.ClusterPosition(3)
	expectNear(t, "the space after the Arabic starts where its first letter does", mixed.ClusterPosition(6).X, shared.X)
	if left, right := mixed.ClusterAt(shared.Sub(m.Vec2{X: 0.1})), mixed.ClusterAt(shared.Add(m.Vec2{X: 0.1})); left != 3 || right != 6 {
		t.Errorf("either side of where both start answers clusters %d and %d, want the letter, 3, and the space, 6", left, right)
	}
	if start, end := rightToLeft.ClusterAt(m.Vec2{X: 100, Y: shared.Y}), rightToLeft.ClusterAt(m.Vec2{X: -100, Y: shared.Y}); start != 0 || end != 3 {
		t.Errorf("right and left of right-to-left text answers clusters %d and %d, want its start, 0, and its end, 3", start, end)
	}
}

func TestAPressOnALineWrappedAtASpaceStaysOnItWhereverTheSpaceIsDrawn(t *testing.T) {
	// "ab ", two Arabic letters spaced, wrapped before the second: the space
	// the line wraps at is drawn among the Arabic, left of the first letter,
	// not at the line's end.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	arabic := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansarabic.ttf"}})
	layout := library.Layout(Text{String: "ab ب ب", Font: arabic, Size: 10, WrapWidth: 30})
	if layout.LineCount() != 2 {
		t.Fatalf("the run lays out on %d lines, want 2", layout.LineCount())
	}

	for x := float32(-5); x < 35; x += 0.5 {
		if cluster := layout.ClusterAt(m.Vec2{X: x, Y: 1}); layout.ClusterLine(cluster) != 0 {
			t.Errorf("a press at %v on the first line answers cluster %d, of line %d, want one of the first line", x, cluster, layout.ClusterLine(cluster))
		}
	}
}

func TestASpaceALineEndsInTakesItsAdvancePastTheLinesWidth(t *testing.T) {
	// The line's width leaves the space out, and the text still ends after it,
	// so a caret moves as the space is typed.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	arabic := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansarabic.ttf"}})

	for label, want := range map[string]struct {
		text Text
		end  float32
	}{
		"a space ending the text": {text: Text{String: "ab ", Size: 10}, end: 18},
		"a space ending a line":   {text: Text{String: "ab \n", Size: 10}, end: 0},
		"a space alone":           {text: Text{String: " ", Size: 10}, end: 6},
		"a space aligned past":    {text: Text{String: "ab ", Size: 10, WrapWidth: 100, Align: TextAlignEnd}, end: 106},
	} {
		layout := library.Layout(want.text)
		expectNear(t, label+": the text's end", layout.ClusterPosition(layout.ClusterCount()).X, want.end)
	}
	broken := library.Layout(Text{String: "ab \ncd", Size: 10})
	expectNear(t, "the break after a space", broken.ClusterPosition(3).X, 18)
	expectLineWidths(t, "the lines' widths leave the space out", broken, 12, 12)

	alone := library.Layout(Text{String: "ب", Font: arabic, Size: 10})
	spaced := library.Layout(Text{String: "ب ", Font: arabic, Size: 10})
	if !(spaced.ClusterPosition(2).X < 0) {
		t.Errorf("right-to-left text ending in a space ends at %v, want left of its box", spaced.ClusterPosition(2).X)
	}
	expectNear(t, "the space starts at the left of the letter", spaced.ClusterPosition(1).X, spaced.LineWidth(0)-alone.LineWidth(0))
}

func TestASelectionIsOneRectForEachStretchOfALineItsClustersCover(t *testing.T) {
	// Letters are 6 units wide at an em of 10. "ab cd" wrapped at 20 breaks at
	// its space, which the first line's width leaves out and its selection
	// covers.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	japanese := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansjp.ttf"}})
	hardBreak := library.Layout(Text{String: "ab\ncd\n\ne", Size: 10})
	wrapped := library.Layout(Text{String: "ab cd", Size: 10, WrapWidth: 20})
	// Noto Sans JP draws "ffi" as one glyph.
	ligature := library.Layout(Text{String: "ffi", Font: japanese, Size: 10})
	height := hardBreak.Size().Y / 4
	third := ligature.LineWidth(0) / 3

	expectRects(t, "within a line", hardBreak.SelectionRects(0, 2, nil), m.Rect{Width: 12, Height: height})
	expectRects(t, "across breaks and an empty line, a break covering nothing", hardBreak.SelectionRects(1, 8, nil),
		m.Rect{X: 6, Width: 6, Height: height}, m.Rect{Y: height, Width: 12, Height: height}, m.Rect{Y: 3 * height, Width: 6, Height: height})
	expectRects(t, "across a wrap", wrapped.SelectionRects(1, 4, nil), m.Rect{X: 6, Width: 12, Height: height}, m.Rect{Y: height, Width: 6, Height: height})
	expectRects(t, "a letter of a ligature", ligature.SelectionRects(1, 2, nil), m.Rect{X: third, Width: third, Height: ligature.Size().Y})
	expectRects(t, "nothing", hardBreak.SelectionRects(1, 1, nil))
	expectRects(t, "appended to the caller's", hardBreak.SelectionRects(1, 2, []m.Rect{{Width: 1}}), m.Rect{Width: 1}, m.Rect{X: 6, Width: 6, Height: height})
}

func TestASelectionOfRightToLeftAndMixedTextCoversItsClustersWhereTheyAreDrawn(t *testing.T) {
	// "ab ", two Arabic letters spaced and " cd", drawn with the Arabic's
	// first letter at its right: from b to that letter is two stretches, and
	// from b to the Arabic's second letter one.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	arabic := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansarabic.ttf"}})
	mixed := library.Layout(Text{String: "ab ب ب cd", Font: arabic, Size: 10})
	rightToLeft := library.Layout(Text{String: "ب ب", Font: arabic, Size: 10})
	height := mixed.Size().Y
	at := func(cluster int) float32 { return mixed.ClusterPosition(cluster).X }
	letter := at(3) - at(4)

	expectRects(t, "two stretches", mixed.SelectionRects(1, 4, nil),
		m.Rect{X: at(1), Width: at(5) - letter - at(1), Height: height}, m.Rect{X: at(4), Width: letter, Height: height})
	expectRects(t, "one stretch", mixed.SelectionRects(1, 6, nil), m.Rect{X: at(1), Width: at(3) - at(1), Height: height})
	expectRects(t, "right-to-left text", rightToLeft.SelectionRects(0, 3, nil), m.Rect{Width: rightToLeft.LineWidth(0), Height: rightToLeft.Size().Y})
	first := rightToLeft.SelectionRects(0, 1, nil)
	expectRects(t, "its first letter, at the right", first,
		m.Rect{X: rightToLeft.ClusterPosition(1).X, Width: rightToLeft.LineWidth(0) - rightToLeft.ClusterPosition(1).X, Height: rightToLeft.Size().Y})
}

func TestAClusterDrawnInTwoFontsIsCoveredByBoth(t *testing.T) {
	// The Arabic number sign prepends the a after it into one cluster, and the
	// two are drawn in two fonts, since JetBrains Mono has no number sign.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	set := writer.MakeFontSet(font.SetDescriptor{
		Default:   font.Font{Path: "notosansarabic.ttf"},
		Languages: []font.LanguageFonts{{Languages: []string{"x"}, Fonts: []font.Font{{}}}},
	})
	layout := library.Layout(Text{String: "\u0600a", Font: set, Size: 10, Language: "x"})

	if layout.ClusterCount() != 1 {
		t.Fatalf("the number sign and a are %d clusters, want 1", layout.ClusterCount())
	}
	if !(layout.LineWidth(0) > builtInAdvance*10) {
		t.Fatalf("the number sign and a are %v wide, want wider than a alone", layout.LineWidth(0))
	}
	expectRects(t, "the cluster", layout.SelectionRects(0, 1, nil), m.Rect{Width: layout.LineWidth(0), Height: layout.Size().Y})
}

func TestASelectionOfClustersARunDoesNotHavePanics(t *testing.T) {
	library, _, _ := makeLibraryOverFiles(t, &Config{}, fstest.MapFS{})
	layout := library.Layout(Text{String: "ab", Size: 10})
	for label, clusters := range map[string][2]int{"before the first": {-1, 1}, "past the end": {0, 3}, "from past to": {2, 1}} {
		func() {
			defer func() {
				if recover() == nil {
					t.Errorf("a selection %s answered without a panic, want one", label)
				}
			}()
			layout.SelectionRects(clusters[0], clusters[1], nil)
		}()
	}
}

// expectRects fails t unless got is want, each within a thousandth of a world
// unit.
func expectRects(t *testing.T, label string, got []m.Rect, want ...m.Rect) {
	t.Helper()
	if !slices.EqualFunc(got, want, nearRect) {
		t.Errorf("%s: the rects are %v, want %v", label, got, want)
	}
}

// expectOfEachCluster fails t unless query, of a cluster of layout, answers
// want for its clusters and then its text's end.
func expectOfEachCluster(t *testing.T, label string, layout TextLayout, query func(int) int, want ...int) {
	t.Helper()
	var got []int
	for cluster := range layout.ClusterCount() + 1 {
		got = append(got, query(cluster))
	}
	if !slices.Equal(got, want) {
		t.Errorf("%s: of each cluster %v, want %v", label, got, want)
	}
}
