package canvas

import (
	"fmt"
	"math/rand/v2"
	"os"
	"slices"
	"strings"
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

func TestAClustersStartsFoundWithoutLayingTheTextOutAreItsLayouts(t *testing.T) {
	// Accents, a carriage return and newline, a byte that is no UTF-8, a
	// family joined by zero-width joiners, two flags, a Hangul syllable of its
	// jamo, a Devanagari conjunct, an icon's character and a line separator.
	texts := []string{
		"", "é x́\r\n\xffb", "👨‍👩‍👧!", "🇫🇷🇩🇪", "한x", "क्षि", "a￼́b c",
	}
	library, _, _ := makeLibraryOverFiles(t, &Config{}, fstest.MapFS{})

	var starts []int
	for _, text := range texts {
		layout := library.Layout(Text{String: text, Size: 10})
		// What was in the slice is kept.
		starts = library.AppendClusterStarts(text, append(starts[:0], -1))
		if starts[0] != -1 {
			t.Errorf("finding the clusters of %+q wrote over the slice's first start, %v", text, starts)
		}
		expectOfEachCluster(t, fmt.Sprintf("the clusters of %+q found, then its end, start at", text), layout, layout.ClusterStart, append(starts[1:], len(text))...)
	}
}

func TestFindingWhereAClusterStartsReportsNoCharacter(t *testing.T) {
	// No font of the default set draws the ideograph, which a layout reports.
	library, _, logged := makeLibraryOverFiles(t, &Config{}, fstest.MapFS{})

	starts := library.AppendClusterStarts("a今", nil)

	if !slices.Equal(starts, []int{0, 1}) {
		t.Errorf("the clusters start at %v, want 0 and 1", starts)
	}
	if count := logged.count(); count != 0 {
		t.Errorf("finding the clusters logged %d errors, want none", count)
	}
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

func TestACombiningMarkAfterAnIconIsOfTheIconsCluster(t *testing.T) {
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, makeIconPictures(t))
	writer.RegisterIcon("square", IconDescriptor{Image: ImageFromFile("square.png")})

	layout := library.Layout(Text{Spans: []Span{{Icon: "square"}, {Text: "\u0301a"}}, Size: 10})
	expectOfEachCluster(t, "the icon with its accent, and a, start at", layout, layout.ClusterStart, 0, 5, 6)
}

func TestAClusterLiesOnTheLineItsBreakOrWrapPutsItOn(t *testing.T) {
	library, _, _ := makeLibraryOverFiles(t, &Config{}, fstest.MapFS{})

	broken := library.Layout(Text{String: "ab\nc\n", Size: 10})
	expectOfEachCluster(t, "a hard break's cluster ends its line, on lines", broken, broken.ClusterLine, 0, 0, 0, 1, 1, 2)
	// Three letters fit 20 units, and the space the line wraps at ends it.
	wrapped := library.Layout(Text{String: "ab cd", Size: 10, WrapWidth: 20})
	expectOfEachCluster(t, "wrapped at a space, on lines", wrapped, wrapped.ClusterLine, 0, 0, 0, 1, 1, 1)
}

func TestALineReadsAsItsParagraphsFirstStrongCharacterDoes(t *testing.T) {
	// A wrapped line reads as its paragraph does, though all on it reads the
	// other way.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	arabic := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansarabic.ttf"}})
	for text, want := range map[string][]bool{
		"":            {false},
		"ab":          {false},
		"ب":           {true},
		"12 ب":        {true},
		"ab ب":        {false},
		"ب ab":        {true},
		"ab\nب\n\ncd": {false, true, false, false},
		"ب\n":         {true, false},
	} {
		layout := library.Layout(Text{String: text, Font: arabic, Size: 10})
		var got []bool
		for line := range layout.LineCount() {
			got = append(got, layout.IsLineRightToLeft(line))
		}
		if !slices.Equal(got, want) {
			t.Errorf("the lines of %q read right to left: %v, want %v", text, got, want)
		}
	}
	wrapped := library.Layout(Text{String: "ب abc", Font: arabic, Size: 10, WrapWidth: 20})
	if wrapped.LineCount() != 2 || !wrapped.IsLineRightToLeft(1) {
		t.Errorf("the line of Latin text of an Arabic paragraph, of %d lines, reads left to right", wrapped.LineCount())
	}
}

func TestALineALayoutDoesNotHavePanics(t *testing.T) {
	library, _, _ := makeLibraryOverFiles(t, &Config{}, fstest.MapFS{})
	layout := library.Layout(Text{String: "a\nb", Size: 10})
	for _, line := range []int{-1, 2} {
		func() {
			defer func() {
				if recover() == nil {
					t.Errorf("line %d of 2 does not panic", line)
				}
			}()
			layout.IsLineRightToLeft(line)
		}()
	}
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
		// The Arabic number sign prepends the ideograph after it into one cluster,
		// which the ideograph's word starts within.
		"a word starting within a cluster":        {text: Text{String: "\u0600日 b", Font: japanese}, starts: []int{0, 2}, ends: []int{1, 3}},
		"words starting with connectors":          {text: Text{String: "_foo __init__ foo_bar x._y"}, starts: []int{0, 5, 14, 22, 24}, ends: []int{4, 13, 21, 23, 26}},
		"a word starting with a marked connector": {text: Text{String: "_\u0301a"}, starts: []int{0}, ends: []int{2}},
		"a connector after a word and a mark":     {text: Text{String: "a-_9-_b'c"}, starts: []int{0, 2, 5}, ends: []int{1, 4, 9}},
		"connectors alone":                        {text: Text{String: "_ __ a_ (_)"}, starts: []int{5}, ends: []int{7}},
		// To Unicode a modifier symbol is a letter, which starts no word of
		// canvas's.
		"a connector after a letter of no word": {text: Text{String: "\u02c2a_b _c"}, starts: []int{5}, ends: []int{7}},
		// A circled letter is one to Unicode and a symbol to canvas, so a connector
		// after it starts a word, whatever mark is on it.
		"a connector after a marked symbol": {text: Text{String: "_\u24b6\u0301_x _\u24b6_x"}, starts: []int{2, 7}, ends: []int{4, 9}},
		// To Unicode a narrow no-break space joins what a connector does.
		"narrow no-break spaces around a word":            {text: Text{String: "a «\u202fmot\u202f» b"}, starts: []int{0, 4, 10}, ends: []int{1, 7, 11}},
		"a narrow no-break space starting the run":        {text: Text{String: "\u202fa_b _c"}, starts: []int{1, 5}, ends: []int{4, 7}},
		"narrow no-break spaces before punctuation":       {text: Text{String: "oui\u202f! non\u202f?"}, starts: []int{0, 6}, ends: []int{3, 9}},
		"narrow no-break spaces in a row":                 {text: Text{String: "(\u202f\u202fmot\u202f\u202f)"}, starts: []int{3}, ends: []int{6}},
		"narrow no-break spaces within words":             {text: Text{String: "12\u202f345 10\u202fkg _\u202f_a"}, starts: []int{0, 7, 13}, ends: []int{6, 12, 17}},
		"narrow no-break spaces around connectors":        {text: Text{String: "(\u202f_a_\u202f)"}, starts: []int{2}, ends: []int{5}},
		"narrow no-break spaces among ideographs":         {text: Text{String: "日\u202fmot\u202f日", Font: japanese}, starts: []int{0, 2, 6}, ends: []int{1, 5, 7}},
		"narrow no-break spaces with marks around a word": {text: Text{String: "(\u202f\u0301mot\u202f\u0301) \u202f\uff9ea"}, starts: []int{2, 9}, ends: []int{5, 10}},
		"narrow no-break spaces of no word":               {text: Text{String: "\u202f \u202f\u202f (\u202f_\u202f) \u202f\uff9e"}},
		// Unicode breaks between an ideograph and a connector before it or after.
		"connectors beside ideographs": {text: Text{String: "_日本_文_a", Font: japanese}, starts: []int{1, 2, 4, 5}, ends: []int{2, 3, 5, 7}},
		"spaces alone":                 {text: Text{String: "  "}},
		"the empty run":                {},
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
		point := makePointOnLine(layout, want.line, want.x)
		if cluster := layout.ClusterAt(point); cluster != want.cluster {
			t.Errorf("%s: the cluster at %v is %d, want %d", label, point, cluster, want.cluster)
		}
	}
}

func TestAPointAnswersTheClusterItIsInsideWhicheverHalfOfIt(t *testing.T) {
	// Letters are 6 units wide at an em of 10, and lines wrap after three.
	library, _, _ := makeLibraryOverFiles(t, &Config{}, fstest.MapFS{})
	layout := library.Layout(Text{String: "ab\n\ncdefg\n", Size: 10, WrapWidth: 20})
	for label, want := range map[string]struct {
		x       float32
		line    int
		cluster int
	}{
		"a letter's left half":              {x: 6.1, line: 0, cluster: 1},
		"a letter's right half":             {x: 11.9, line: 0, cluster: 1},
		"before the first letter":           {x: -100, line: 0, cluster: 0},
		"past a line ending in a break":     {x: 100, line: 0, cluster: 1},
		"above the box":                     {x: 1, line: -5, cluster: 0},
		"a line of a break alone":           {x: 100, line: 1, cluster: 3},
		"past a line wrapped within a word": {x: 100, line: 2, cluster: 6},
		"the last line, holding nothing":    {x: 100, line: 4, cluster: 10},
		"below the box":                     {x: 100, line: 9, cluster: 10},
	} {
		point := makePointOnLine(layout, want.line, want.x)
		if cluster := layout.ClusterUnder(point); cluster != want.cluster {
			t.Errorf("%s: the cluster under %v is %d, want %d", label, point, cluster, want.cluster)
		}
	}
	if cluster := library.Layout(Text{String: "\u200bab", Size: 10}).ClusterUnder(m.Vec2{X: -100}); cluster != 1 {
		t.Errorf("the cluster under a point before a zero width space and a is %d, want the letter, 1, which covers something", cluster)
	}
	if cluster := library.Layout(Text{Size: 10}).ClusterUnder(m.Vec2{X: 100}); cluster != 0 {
		t.Errorf("the cluster under a point of the empty run is %d, want its end, 0", cluster)
	}
}

func TestADoublePressSelectsTheWordItIsInsideTheRightHalfOfItsLastLetterIncluded(t *testing.T) {
	// The words are found as the guide's selectWord finds them. Noto Sans
	// Arabic draws each of the Arabic's letters wider than the space before it,
	// so the left half of its last lies nearer the space than its own start.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	japanese := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansjp.ttf"}})
	arabic := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansarabic.ttf"}})
	for _, want := range []struct {
		text  Text
		words []string
	}{
		{text: Text{String: "日本語", Font: japanese, Size: 10}, words: []string{"日", "本", "語"}},
		{text: Text{String: "a _foo can't", Font: arabic, Size: 10}, words: []string{"a", "_foo", "can't"}},
		{text: Text{String: "a «\u202fmot\u202f» b", Size: 10}, words: []string{"a", "mot", "b"}},
		{text: Text{String: "ab سسس ab", Font: arabic, Size: 10}, words: []string{"ab", "سسس", "ab"}},
	} {
		layout := library.Layout(want.text)
		var words []string
		for start := range layout.ClusterCount() {
			if !layout.IsWordStart(start) {
				continue
			}
			end := start + 1
			for !layout.IsWordEnd(end) {
				end++
			}
			word := want.text.String[layout.ClusterStart(start):layout.ClusterStart(end)]
			words = append(words, word)
			for cluster := start; cluster < end; cluster++ {
				bounds := layout.SelectionRects(cluster, cluster+1, nil)[0]
				for _, share := range []float32{0.01, 0.4, 0.6, 0.99} {
					point := m.Vec2{X: bounds.X + share*bounds.Width, Y: 1}
					if pressed := layout.ClusterUnder(point); pressed != cluster {
						t.Errorf("%s: the cluster under a press at %v is %d, want %d, of the word %s", want.text.String, point, pressed, cluster, word)
					}
				}
			}
		}
		if !slices.Equal(words, want.words) {
			t.Errorf("%s: the words are %q, want %q", want.text.String, words, want.words)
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

func TestAPressOnALineWrappedAtASpaceAmongTheOppositeDirectionStaysOnIt(t *testing.T) {
	// "ab ", two Arabic letters spaced, wrapped before the second: the space
	// the line wraps at reads with the Arabic, and is drawn at the line's end
	// all the same.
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

func TestAPointPastALineEndingInTheOppositeDirectionAnswersItsEnd(t *testing.T) {
	// Where such a line ends, the text of the opposite direction it ends in
	// starts. Wrapped at 20, the split run breaks within its Arabic word.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	arabic := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansarabic.ttf"}})
	for label, want := range map[string]struct {
		text    string
		x       float32
		cluster int
	}{
		"left-to-right text ending in Arabic":            {text: "ab مرحبا", x: 100, cluster: 8},
		"a hard break after Arabic":                      {text: "ab مر\ncd", x: 100, cluster: 5},
		"right-to-left text ending in Latin":             {text: "مرحبا ab", x: -100, cluster: 8},
		"right-to-left text ending in a number":          {text: "مرحبا 123", x: -100, cluster: 9},
		"a hard break after Latin in right-to-left text": {text: "مرحبا ab\nمر", x: -100, cluster: 8},
	} {
		layout := library.Layout(Text{String: want.text, Font: arabic, Size: 10})
		if cluster := layout.ClusterAt(m.Vec2{X: want.x, Y: 1}); cluster != want.cluster {
			t.Errorf("%s: the cluster at x %v is %d, want %d", label, want.x, cluster, want.cluster)
		}
	}
	split := library.Layout(Text{String: "abمرحبامرحبا", Font: arabic, Size: 10, WrapWidth: 20})
	next := 0
	for split.ClusterLine(next) == 0 {
		next++
	}
	if cluster := split.ClusterAt(m.Vec2{X: 100, Y: 1}); split.LineCount() < 2 || next < 3 || cluster != next {
		t.Errorf("past a line broken within an Arabic word the cluster is %d, want the next line's first, %d", cluster, next)
	}

	// Just inside its end, the line answers the letter that starts there.
	layout := library.Layout(Text{String: "ab مرحبا", Font: arabic, Size: 10})
	if cluster := layout.ClusterAt(layout.ClusterPosition(3).Sub(m.Vec2{X: 0.5})); cluster != 3 {
		t.Errorf("just left of the Arabic's start the cluster is %d, want its first letter, 3", cluster)
	}
}

func TestPressesOnRandomTextOfBothDirectionsKeepWhatTheQueriesPromise(t *testing.T) {
	// The sizes are uneven, so that places worked out apart differ by rounding.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	set := writer.MakeFontSet(font.SetDescriptor{
		Default:   font.Font{Path: "notosansarabic.ttf"},
		Languages: []font.LanguageFonts{{Languages: []string{"x"}, Fonts: []font.Font{{Path: "notosansarabic.ttf"}, {}, {Path: "notosansjp.ttf"}}}},
	})
	pieces := []string{"a", "fi", "x\u0301", "1", " ", ".", "_", "日", "\n", "\u00ad", "م", "ر", "ب\u064e", "لا", "ס", "\u200f", "\u202b", "\u202c"}
	random := rand.New(rand.NewPCG(1, 2))
	for range 2000 {
		var written strings.Builder
		for range 1 + random.IntN(14) {
			written.WriteString(pieces[random.IntN(len(pieces))])
		}
		text := Text{String: written.String(), Font: set, Language: "x", Size: 5 + 30*random.Float32(), Align: TextAlign(random.IntN(3)), Tracking: 0.1 * float32(random.IntN(3))}
		if random.IntN(2) == 0 {
			text.WrapWidth = text.Size * (0.5 + 6*random.Float32())
		}
		layout := library.Layout(text)
		tolerance := text.Size / 200
		startsAt := func(cluster int, position m.Vec2) bool {
			offset := layout.ClusterPosition(cluster).Sub(position)
			return offset.Y == 0 && offset.Abs().X <= tolerance
		}
		lineEnds := make([]int, layout.LineCount())
		for cluster := range layout.ClusterCount() + 1 {
			line := layout.ClusterLine(cluster)
			lineEnds[line] = cluster
			position := layout.ClusterPosition(cluster)
			point := makePointOnLine(layout, line, position.X)
			if pressed := layout.ClusterAt(point); !startsAt(pressed, position) {
				t.Fatalf("%+v: a press at cluster %d's position %v answers %d, at %v, want it or one there", text, cluster, position, pressed, layout.ClusterPosition(pressed))
			}
			bounds := layout.layout.Clusters[cluster].Bounds
			if bounds.Width < 8*tolerance {
				continue
			}
			// Into the cluster from its start, whichever way it reads.
			inside := point
			inside.X += 0.1 * bounds.Width
			if position.X > bounds.X+bounds.Width/2 {
				inside.X = point.X - 0.1*bounds.Width
			}
			if pressed := layout.ClusterAt(inside); pressed != cluster {
				t.Fatalf("%+v: a press just inside cluster %d, at %v, answers %d", text, cluster, inside, pressed)
			}
		}
		for line, last := range lineEnds {
			want := last
			if layout.layout.Clusters[last].IsWrappedWithoutSpace {
				want++
			}
			pastEnd := makePointOnLine(layout, line, 10000)
			if layout.layout.Clusters[last].IsLineRightToLeft {
				pastEnd.X = -10000
			}
			if pressed := layout.ClusterAt(pastEnd); pressed != want {
				t.Fatalf("%+v: a press past the end of line %d answers %d, want %d", text, line, pressed, want)
			}
			for x := -text.Size; x < layout.Size().X+text.Size; x += text.Size / 4 {
				pressed := layout.ClusterAt(m.Vec2{X: x, Y: pastEnd.Y})
				if layout.ClusterLine(pressed) != line && pressed != want {
					t.Fatalf("%+v: a press at %v on line %d answers cluster %d, of line %d", text, x, line, pressed, layout.ClusterLine(pressed))
				}
				if under := layout.ClusterUnder(m.Vec2{X: x, Y: pastEnd.Y}); layout.ClusterLine(under) != line {
					t.Fatalf("%+v: the cluster under %v on line %d is %d, of line %d", text, x, line, under, layout.ClusterLine(under))
				}
			}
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
		"several spaces":          {text: Text{String: "ab   ", Size: 10}, end: 30},
		"several spaces, tracked": {text: Text{String: "ab   ", Size: 10, Tracking: 0.1}, end: 34},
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

func TestACaretStandsPastEachOfTheSpacesALineWrapsAt(t *testing.T) {
	// The line's width leaves its spaces out, and a press past it still finds
	// each of them, the last taken as the line's end.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	arabic := writer.MakeFontSet(font.SetDescriptor{Default: font.Font{Path: "notosansarabic.ttf"}})
	for label, text := range map[string]Text{
		"left to right":         {String: "ab   cd", Size: 10, WrapWidth: 26},
		"tracked right to left": {String: "مر   مر", Font: arabic, Size: 10, WrapWidth: 26, Tracking: 0.4},
		"tracked":               {String: "ab   cd", Size: 10, WrapWidth: 35, Tracking: 0.4},
		"right to left":         {String: "مر   مر", Font: arabic, Size: 10, WrapWidth: 20},
		"after Arabic":          {String: "مر   ab", Font: arabic, Size: 10, WrapWidth: 20},
		"Latin, right to left":  {String: "بab   cd", Font: arabic, Size: 10, WrapWidth: 32},
		"Arabic, left to right": {String: "aمر   ب", Font: arabic, Size: 10, WrapWidth: 28},
	} {
		layout := library.Layout(text)
		space := slices.Index(layout.clusterByteStarts, strings.IndexByte(text.String, ' '))
		if layout.LineCount() != 2 || layout.ClusterLine(space+3) != 1 {
			t.Errorf("%s: %d lines, the word after the spaces on line %d, want 2 and 1", label, layout.LineCount(), layout.ClusterLine(space+3))
			continue
		}
		rightToLeft := layout.IsLineRightToLeft(0)
		// The space after a letter has half the tracking of the letter before it.
		wantPast := text.Tracking / 2 * text.Size
		for cluster := space; cluster < space+3; cluster++ {
			position := layout.ClusterPosition(cluster)
			past := position.X - layout.LineWidth(0)
			// Text of the opposite direction may start where the first space
			// does, so the press is just inside the space.
			inside := position.Add(m.Vec2{X: 0.5})
			if rightToLeft {
				past = layout.Size().X - layout.LineWidth(0) - position.X
				inside = position.Sub(m.Vec2{X: 0.5})
			}
			expectNear(t, fmt.Sprintf("%s: how far past the line's width space %d starts", label, cluster-space), past, wantPast)
			wantPast += layout.layout.Clusters[cluster].Bounds.Width
			if pressed := layout.ClusterAt(inside); pressed != cluster {
				t.Errorf("%s: a press just inside space %d answers cluster %d, want %d", label, cluster-space, pressed, cluster)
			}
			if under := layout.SelectionRects(cluster, cluster+1, nil); len(under) != 1 || under[0].Y != 0 {
				t.Errorf("%s: space %d is selected by %v, want a rectangle of the first line", label, cluster-space, under)
			}
		}
	}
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

// makePointOnLine answers the point at x across line of layout, halfway down
// it, above or below its box for a line it does not have.
func makePointOnLine(layout TextLayout, line int, x float32) m.Vec2 {
	lineHeight := layout.Size().Y / float32(layout.LineCount())
	return m.Vec2{X: x, Y: (float32(line) + 0.5) * lineHeight}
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
