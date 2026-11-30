package canvas

import (
	"os"
	"strings"
	"sync"
	"testing"
	"testing/fstest"

	"github.com/dvoyni/cog/plugins/canvas/font"
)

func TestASpanInALanguageOfItsOwnIsDrawnByThatLanguagesFontsOnLinesTheRunsMeasure(t *testing.T) {
	// The set's default font is JetBrains Mono, and ja's Noto Sans JP, whose
	// i is narrower: iii in a span in ja is as wide as in a run in ja,
	// between two i of the run's English, and the line is JetBrains Mono's.
	library, writer, _ := makeLibraryOverFiles(t, &Config{Language: "en"}, os.DirFS("testdata/fonts"))
	set := writer.MakeFontSet(font.SetDescriptor{Languages: []font.LanguageFonts{{Languages: []string{"ja"}, Fonts: []font.Font{{Path: "notosansjp.ttf"}}}}})
	japanese := library.Layout(Text{String: "iii", Font: set, Size: 10, Language: "ja"}).LineWidth(0)
	if japanese == 3*builtInAdvance*10 {
		t.Fatal("Noto Sans JP's iii is as wide as JetBrains Mono's, so the widths tell no font from the other")
	}

	layout := library.Layout(Text{Spans: []Span{{Text: "i"}, {Text: "iii", Language: "ja"}, {Text: "i"}}, Font: set, Size: 10})

	expectLineWidths(t, "i, iii in ja and i", layout, 2*builtInAdvance*10+japanese)
	expectNear(t, "the line's height, the run's language's", layout.Size().Y, library.Metrics(set, 10, "en").LineHeight)
}

func TestRunsAlikeButForASpansLanguageAreLaidOutApart(t *testing.T) {
	// iii in a span of the run's language, then in one in ja, which Noto
	// Sans JP draws narrower: two layouts, the second shared with markup
	// reading as that span.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	set := writer.MakeFontSet(font.SetDescriptor{Languages: []font.LanguageFonts{{Languages: []string{"ja"}, Fonts: []font.Font{{Path: "notosansjp.ttf"}}}}})
	own := Text{Spans: []Span{{Text: "iii"}}, Font: set, Size: 10}
	spanned := Text{Spans: []Span{{Text: "iii", Language: "ja"}}, Font: set, Size: 10}

	inItsOwn := library.Layout(own).LineWidth(0)
	japanese := library.Layout(spanned).LineWidth(0)
	library.Layout(Text{String: `\l:ja{iii}`, Markup: true, Font: set, Size: 10})
	library.Layout(spanned)

	expectNear(t, "the span of the run's language", inItsOwn, 3*builtInAdvance*10)
	if japanese == inItsOwn {
		t.Errorf("the span in ja is %v wide, as the span of the run's language is, want Noto Sans JP's width", japanese)
	}
	if count := len(library.layouts.layouts); count != 2 {
		t.Errorf("the runs are laid out as %d layouts, want 2: one a language of the span", count)
	}
}

func TestASpansLanguageIsKeptApartFromTheScratchTheNextRunIsEncodedInto(t *testing.T) {
	// One shaper lays out i in a span in ja, which Noto Sans JP draws narrower,
	// then in one in ko, which JetBrains Mono draws, the second's language
	// written where the first's was. What the set keeps of both is moved as it
	// grows, by the letters after, and the languages must still be told apart.
	library, writer, _ := makeLibraryOverFiles(t, &Config{}, os.DirFS("testdata/fonts"))
	shaper := new(textShaper)
	library.shapers = sync.Pool{New: func() any { return shaper }}
	set := writer.MakeFontSet(font.SetDescriptor{Languages: []font.LanguageFonts{{Languages: []string{"ja"}, Fonts: []font.Font{{Path: "notosansjp.ttf"}}}}})
	japanese := library.Layout(Text{Spans: []Span{{Text: "i", Language: "ja"}}, Font: set, Size: 10}).LineWidth(0)
	if japanese == builtInAdvance*10 {
		t.Fatal("Noto Sans JP's i is as wide as JetBrains Mono's, so the widths tell no font from the other")
	}
	library.Layout(Text{Spans: []Span{{Text: "i", Language: "ko"}}, Font: set, Size: 10})
	library.Layout(Text{String: "abcdefghjklmnopqrstuvwxyz", Font: set, Size: 10})

	expectLineWidths(t, "i in ko", library.Layout(Text{String: "i", Font: set, Size: 10, Language: "ko"}), builtInAdvance*10)
	expectLineWidths(t, "i in ja", library.Layout(Text{String: "i", Font: set, Size: 10, Language: "ja"}), japanese)
}

func TestACharacterNoFontHasInASpansLanguageIsReportedInThatLanguage(t *testing.T) {
	library, _, logged := makeLibraryOverFiles(t, &Config{Language: "en"}, fstest.MapFS{})

	library.Layout(Text{Spans: []Span{{Text: "a "}, {Text: "한", Language: "ko"}}, Size: 10})

	if count := logged.countKind(ReportKindCharacterMissing); count != 1 {
		t.Fatalf("%d characters missing reported, want the Hangul once", count)
	}
	if report := logged.errors[0].Error(); !strings.Contains(report, `in language "ko"`) {
		t.Errorf("the report is %q, want it to name the span's language, ko", report)
	}
}

func TestMalformedLanguageMarkupIsLaidOutAsWrittenReportedOncePerString(t *testing.T) {
	library, _, logged := makeLibraryOverFiles(t, &Config{}, fstest.MapFS{})

	for _, markup := range []string{`\l:{a}`, `\l:ja{a`} {
		written := library.Layout(Text{String: markup, Markup: true, Size: 10})
		library.Layout(Text{String: markup, Markup: true, Size: 20})
		expectLineWidths(t, markup+" as written", written, float32(len(markup))*builtInAdvance*10)
	}

	if count := logged.countKind(ReportKindMarkupMalformed); count != 2 {
		t.Errorf("%d markups that do not parse reported, want each of 2 strings once", count)
	}
}
