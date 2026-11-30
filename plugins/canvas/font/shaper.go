package font

import (
	"cmp"
	"fmt"
	"image"
	"math"
	"slices"
	"unicode"

	"github.com/dvoyni/cog/libs/m"
	"github.com/go-text/typesetting/bidi"
	"github.com/go-text/typesetting/di"
	gotext "github.com/go-text/typesetting/font"
	"github.com/go-text/typesetting/font/opentype"
	"github.com/go-text/typesetting/language"
	"github.com/go-text/typesetting/segmenter"
	"github.com/go-text/typesetting/shaping"
	"golang.org/x/image/math/fixed"
	"golang.org/x/image/vector"
)

// GlyphID is a glyph's index in its font.
type GlyphID uint32

// Align is how a layout's lines align in its box. A paragraph's start and
// end follow its direction: a right-to-left paragraph starts at the right.
type Align uint8

const (
	// AlignStart aligns each line to its paragraph's start.
	AlignStart Align = iota
	// AlignCenter centres each line.
	AlignCenter
	// AlignEnd aligns each line to its paragraph's end.
	AlignEnd
)

// Input is a run of text to lay out, in world units: its Runes, drawn in
// Set's fonts for Language at an em of Em, its lines wrapped at WrapWidth,
// zero meaning no wrapping, their height LineHeight times the line height
// of the font measuring Language, zero meaning 1, its letters spaced by
// Tracking, in em, half on each side of a letter and none at a line's ends,
// and its lines aligned by Align. A run wrapped at the width it measures
// without wrapping keeps its lines; a wrapped one, wrapped again at its
// widest line, may break differently.
type Input struct {
	Set   *Set
	Runes []rune
	// Objects are the runes laid out as icons, each among Runes and laid
	// out once, or LayOut panics.
	Objects    []Object
	Language   string
	Em         float32
	WrapWidth  float32
	LineHeight float32
	Tracking   float32
	Align      Align
	// RuneLanguages, when given, are the language of each of Runes, an empty
	// one meaning Language, as long as Runes or LayOut panics: a rune is
	// drawn by its own language's fonts and shaped in it. Lines are measured
	// by the font measuring Language, whatever the runes' languages are.
	// Runes of two languages are shaped apart, so no kern or ligature forms
	// between them.
	RuneLanguages []string
}

// Object is the rune at index Rune of an Input's Runes laid out as an
// icon, whatever rune it holds: a box Width wide, in world units, which a
// line breaks around as around a letter, its glyph's pen raised by Raise,
// in world units. A zero Width lays it out as the default font's missing
// glyph instead.
type Object struct {
	Rune         int
	Width, Raise float32
}

// Layout is a run laid out, in world units from its box's top left, y
// pointing down: its box's Size, its input's wrap width or its widest line
// without wrapping, by its lines' height; its first line's Baseline from
// the box's top; each line's width in LineWidths, its trailing spaces left
// out; where each grapheme cluster of its runes starts in
// ClusterPositions, then where the runes end; its Glyphs, line by line,
// each line's left to right; and its MissingRunes.
type Layout struct {
	Size     m.Vec2
	Baseline float32
	// LineWidths has a line at least: an empty paragraph's line holds
	// nothing.
	LineWidths []float32
	// NarrowestWidth is the width of the widest piece of the runes that no
	// line breaks, from one of Unicode's line breaks to the next, a word or
	// an object with what no break parts from it, as laid out alone, its
	// trailing spaces left out. It is the same at every wrap width, and runes
	// wrapped at it or wider are broken between their pieces alone.
	NarrowestWidth float32
	// ClusterPositions are each on its line's baseline: a cluster's left
	// edge in left-to-right text and its right edge in right-to-left text,
	// a hard break's where its line ends, past the line's width by the space
	// it ends in. A ligature's width is shared evenly by the clusters it
	// draws.
	ClusterPositions []m.Vec2
	// Clusters are what else is known of each place in ClusterPositions: each
	// grapheme cluster of the runes, then the runes' end.
	Clusters []Cluster
	Glyphs   []Glyph
	// MissingRunes are the index among the input's runes of each rune no
	// font of the set has, in order, nil when every font needed was found:
	// each is drawn as the default font's missing glyph. Neither objects nor
	// the controls, separators, spaces and default-ignorable runes that take
	// the font of the runes beside them are ever among them.
	MissingRunes []int
}

// Glyph is one glyph a layout draws: its font, of the input's set, and its
// ID in it, the index among the input's runes of the first rune of the
// cluster it was shaped of, and its Pen on its line's baseline. An object
// of a non-zero width is a glyph of a nil Font, its Pen its box's bottom
// left.
type Glyph struct {
	Font *Loaded
	ID   GlyphID
	Rune int
	Pen  m.Vec2
}

// Cluster is a grapheme cluster a layout places, or the end of its runes: the
// index among the input's runes of its first Rune, the number of runes for
// their end; the Line it lies on, counted from zero; its Bounds, the
// rectangle it covers there, its share of its glyphs' advances by the line's
// height, of no width for a hard break's and the end; whether a word starts
// with it, or ends where it starts; whether the next line starts right after it
// with no space between, as within a word or between ideographs; and whether
// its line's paragraph reads right to left. A word is one of Unicode's (UAX
// #29) that starts with a letter or a number, or with a connector, such as an
// underscore, that a letter or a number follows, so spaces, other punctuation
// and objects are of none.
type Cluster struct {
	Rune                  int
	Line                  int
	Bounds                m.Rect
	IsWordStart           bool
	IsWordEnd             bool
	IsWrappedWithoutSpace bool
	IsLineRightToLeft     bool
}

// Coverage is a glyph's outline filled: its Bounds about its pen on the
// baseline, in em, y pointing down, and its Width and Height in texels,
// with its Texels, a byte each, row by row, how much of each texel the
// glyph covers. A glyph of no outline, such as a space's, has no Texels.
type Coverage struct {
	Bounds        m.Rect
	Width, Height int
	Texels        []byte
}

// shapingEm is the em, in go-text's units, every run is shaped at, then
// scaled to its own: go-text measures in 26.6 fixed point, which a run's
// own em in world units, however small, would round coarsely.
const shapingEm = 1024

// widestWrap is the wrap width, in shaping units, 16,384 em, past which a
// run is not wrapped.
const widestWrap = 1 << 30

// objectCharacter is the character an object is shaped as, the object
// replacement character, which the default font draws: the shaper gives it
// the object's width, and an object of no width the default font's missing
// glyph.
const objectCharacter = '￼'

// objectBreakCharacter is the character an object is to the line wrapper:
// a letter, so a line breaks around an object as around a letter, never
// between it and a letter beside it, where Unicode's line breaking (UAX
// #14) breaks around the object replacement character.
const objectBreakCharacter = 'A'

// Shaper lays runs of text out and fills glyphs' outlines. It holds
// go-text's shaper, segmenters and line wrapper, a face of each font it
// used, which keep what they read, and the scratch of the run it lays out,
// so it is not safe for concurrent use: each job laying text out takes one
// of its own. The zero Shaper is ready.
type Shaper struct {
	shaper    shaping.HarfbuzzShaper
	splitter  shaping.Segmenter
	wrapper   shaping.LineWrapper
	paragraph bidi.Paragraph
	segmenter segmenter.Segmenter
	// faces are a face of each font the shaper used, and the font, by its
	// parsed font, which go-text's shaper keeps its own state of by as well,
	// and which each loaded font has of its own.
	faces map[*gotext.Font]fontFace
	// The run being laid out: its input, the line height and baseline of
	// the font measuring its language, its em in world units over its
	// shaping em, the width its lines wrap at and its tracking, both in
	// shaping units, and its language as the shaper takes it, with the
	// layout so far.
	input      Input
	lineHeight float32
	scale      float32
	maxWidth   fixed.Int26_6
	tracking   fixed.Int26_6
	language   language.Language
	layout     Layout
	// runes are the run's runes, each object's objectCharacter; breakRunes
	// the same, each object's objectBreakCharacter, which the segmenter and
	// the line wrapper read; runeObjects the index in the input's Objects of
	// the object each rune is, -1 for none; outputs a paragraph's runs
	// shaped, and oneLineOutputs a copy of them, tried on one line; and
	// graphemeStarts the rune each of the runes' grapheme clusters starts at.
	runes          []rune
	breakRunes     []rune
	runeObjects    []int
	outputs        []shaping.Output
	oneLineOutputs []shaping.Output
	graphemeStarts []int
	// pieceEnds are the rune each piece of the paragraph being laid out ends
	// before, from one of Unicode's line breaks to the next, and
	// glyphClusters the paragraph's glyph clusters, by the rune each starts
	// at, which measure its pieces.
	pieceEnds     []int
	glyphClusters []glyphCluster
	// runOfVisualIndex is a line's runs in their visual order, left to
	// right, by their index in the line.
	runOfVisualIndex []int
	// nextRuneToResolve is the index of the rune after the last one
	// ResolveFace found the font of: go-text's segmenter asks of the runes
	// in their order, so the next it asks of is there or after.
	nextRuneToResolve int
	// lineRightToLeft is whether each line's paragraph reads right to left,
	// and lineOfGlyph the line each glyph lies on, which aligns the glyphs,
	// as each cluster's line aligns its position, once the box's width is
	// known, by each line's lineOffsets.
	lineRightToLeft []bool
	lineOfGlyph     []int
	lineOffsets     []float32
	// lineEndX is where the last line placed ends, in its paragraph's
	// direction, before alignment.
	lineEndX float32
	// wordSegmenter segments again what lies between two words of segmenter's,
	// and wordRunes are the runes it reads a word starting with a connector
	// from.
	wordSegmenter segmenter.Segmenter
	wordRunes     []rune
}

// LayOut answers input laid out: its runes shaped in their language, each
// drawn by the first of its language's fonts in the set that has it, else
// by the default font's, a rune none has by the default font's missing
// glyph, broken into lines on Unicode's line breaks (UAX #14), each
// paragraph between hard breaks in the direction of its first strong
// character (UAX #9), and measured by the font measuring the language,
// whichever fonts draw its runes, so a fallback glyph never changes a
// line's height. A word too long for its line breaks between grapheme
// clusters. The answer's slices are its own.
func (s *Shaper) LayOut(input Input) Layout {
	if len(input.RuneLanguages) != 0 && len(input.RuneLanguages) != len(input.Runes) {
		panic(fmt.Sprintf("font: Input.RuneLanguages holds %d languages for the input's %d runes, want one a rune", len(input.RuneLanguages), len(input.Runes)))
	}
	s.input = input
	metrics := input.Set.LanguageFont(input.Language).Metrics(input.Em)
	s.scale = input.Em / (shapingEm * 64)
	s.lineHeight = metrics.LineHeight * cmp.Or(input.LineHeight, 1)
	s.maxWidth = math.MaxInt32
	// A wrap width past widestWrap wraps nothing: no run is as wide, and
	// its shaping units would overflow.
	if limit := input.WrapWidth / s.scale; input.WrapWidth > 0 && limit < widestWrap {
		// The widest advance a line may have and measure, as placeLine
		// measures it, no wider than the wrap width: the division, truncated,
		// can fall a unit short of the advance a width was measured from.
		s.maxWidth = fixed.Int26_6(limit)
		for float32(s.maxWidth+1)*s.scale <= input.WrapWidth {
			s.maxWidth++
		}
	}
	s.tracking = fixed.Int26_6(input.Tracking * shapingEm * 64)
	s.language = language.NewLanguage(input.Language)
	s.layout = Layout{Baseline: (s.lineHeight-metrics.Ascent-metrics.Descent)/2 + metrics.Ascent, Glyphs: make([]Glyph, 0, len(input.Runes))}
	s.runes = append(s.runes[:0], input.Runes...)
	s.breakRunes = append(s.breakRunes[:0], input.Runes...)
	s.runeObjects = slices.Grow(s.runeObjects[:0], len(input.Runes))[:len(input.Runes)]
	for index := range s.runeObjects {
		s.runeObjects[index] = -1
	}
	for index, object := range input.Objects {
		if object.Rune < 0 || object.Rune >= len(input.Runes) {
			panic(fmt.Sprintf("font: Input.Objects[%d] lays out rune %d, which is not among the input's %d runes", index, object.Rune, len(input.Runes)))
		}
		if s.runeObjects[object.Rune] >= 0 {
			panic(fmt.Sprintf("font: Input.Objects[%d] lays out rune %d, which Input.Objects[%d] lays out already", index, object.Rune, s.runeObjects[object.Rune]))
		}
		s.runes[object.Rune] = objectCharacter
		s.breakRunes[object.Rune] = objectBreakCharacter
		s.runeObjects[object.Rune] = index
	}
	s.segmenter.Init(s.breakRunes)
	s.graphemeStarts = s.graphemeStarts[:0]
	for iterator := s.segmenter.GraphemeIterator(); iterator.Next(); {
		s.graphemeStarts = append(s.graphemeStarts, iterator.Grapheme().Offset)
	}
	// One more position than clusters: where the runes end.
	s.layout.ClusterPositions = make([]m.Vec2, len(s.graphemeStarts)+1)
	s.layout.Clusters = make([]Cluster, len(s.graphemeStarts)+1)
	for cluster, start := range s.graphemeStarts {
		s.layout.Clusters[cluster].Rune = start
	}
	s.layout.Clusters[len(s.graphemeStarts)].Rune = len(s.runes)
	s.lineRightToLeft = s.lineRightToLeft[:0]
	s.lineOfGlyph = s.lineOfGlyph[:0]
	// A paragraph ends at each mandatory break of Unicode's line breaking
	// (UAX #14), a newline among them, and is laid out on lines of its own,
	// in a direction of its own; empty runes, or runes ending in a break,
	// end in an empty paragraph.
	paragraphStart := 0
	endsInBreak := true
	s.pieceEnds = s.pieceEnds[:0]
	for iterator := s.segmenter.LineIterator(); iterator.Next(); {
		line := iterator.Line()
		end := line.Offset + len(line.Text)
		s.pieceEnds = append(s.pieceEnds, end)
		if line.IsMandatoryBreak {
			endsInBreak = s.layOutParagraph(paragraphStart, end)
			paragraphStart = end
			s.pieceEnds = s.pieceEnds[:0]
		}
	}
	if endsInBreak {
		s.layOutParagraph(len(s.runes), len(s.runes))
	}
	s.placeLineEnd(len(s.graphemeStarts))
	s.findWords()
	s.alignLines()
	layout := s.layout
	s.layout = Layout{}
	s.input = Input{}
	return layout
}

// Rasterize answers glyph id of glyphFont filled anti-aliased, at its
// variations, at em texels to the em, over the whole texels its outline's
// bounds span and padding more on every side. A glyph only a bitmap or
// colour layers draw answers its plain outline where it has one, and no
// Texels where it has none.
func (s *Shaper) Rasterize(glyphFont *Loaded, id GlyphID, em, padding int) Coverage {
	face := s.findFace(glyphFont)
	var coverage Coverage
	outline, hasOutline := face.GlyphDataOutline(gotext.GID(id))
	if !hasOutline || len(outline.Segments) == 0 {
		return coverage
	}
	// The outline's bounds, in texels, y pointing down.
	scale := float32(em) / float32(face.Upem())
	outlineMinimum := m.Vec2{X: math.MaxFloat32, Y: math.MaxFloat32}
	outlineMaximum := m.Vec2{X: -math.MaxFloat32, Y: -math.MaxFloat32}
	for index := range outline.Segments {
		for _, point := range outline.Segments[index].ArgsSlice() {
			placed := m.Vec2{X: point.X * scale, Y: -point.Y * scale}
			outlineMinimum = m.Vec2{X: min(outlineMinimum.X, placed.X), Y: min(outlineMinimum.Y, placed.Y)}
			outlineMaximum = m.Vec2{X: max(outlineMaximum.X, placed.X), Y: max(outlineMaximum.Y, placed.Y)}
		}
	}
	left := int(math.Floor(float64(outlineMinimum.X))) - padding
	top := int(math.Floor(float64(outlineMinimum.Y))) - padding
	coverage.Width = int(math.Ceil(float64(outlineMaximum.X))) + padding - left
	coverage.Height = int(math.Ceil(float64(outlineMaximum.Y))) + padding - top
	rasterizer := vector.NewRasterizer(coverage.Width, coverage.Height)
	// place answers point, of the outline, in the coverage's texels.
	place := func(point opentype.SegmentPoint) (float32, float32) {
		return point.X*scale - float32(left), -point.Y*scale - float32(top)
	}
	for index, segment := range outline.Segments {
		switch segment.Op {
		case opentype.SegmentOpMoveTo:
			if index > 0 {
				rasterizer.ClosePath()
			}
			rasterizer.MoveTo(place(segment.Args[0]))
		case opentype.SegmentOpLineTo:
			rasterizer.LineTo(place(segment.Args[0]))
		case opentype.SegmentOpQuadTo:
			controlX, controlY := place(segment.Args[0])
			toX, toY := place(segment.Args[1])
			rasterizer.QuadTo(controlX, controlY, toX, toY)
		case opentype.SegmentOpCubeTo:
			firstX, firstY := place(segment.Args[0])
			secondX, secondY := place(segment.Args[1])
			toX, toY := place(segment.Args[2])
			rasterizer.CubeTo(firstX, firstY, secondX, secondY, toX, toY)
		}
	}
	rasterizer.ClosePath()
	filled := image.NewAlpha(image.Rect(0, 0, coverage.Width, coverage.Height))
	rasterizer.Draw(filled, filled.Bounds(), image.Opaque, image.Point{})
	texelsPerEm := float32(em)
	coverage.Bounds = m.Rect{X: float32(left) / texelsPerEm, Y: float32(top) / texelsPerEm, Width: float32(coverage.Width) / texelsPerEm, Height: float32(coverage.Height) / texelsPerEm}
	coverage.Texels = filled.Pix
	return coverage
}

// ClearFaces lets go of every face the shaper made, and its scratch, so
// the fonts of a set no longer used can go; a run laid out after makes its
// faces anew.
func (s *Shaper) ClearFaces() { *s = Shaper{} }

// findFace answers the shaper's face of textFont, made at its variations
// the first time.
func (s *Shaper) findFace(textFont *Loaded) *gotext.Face {
	shapedFace, cached := s.faces[textFont.parsed]
	if !cached {
		shapedFace = fontFace{face: gotext.NewFace(textFont.parsed), font: textFont}
		shapedFace.face.SetCoords(textFont.coordinates)
		if s.faces == nil {
			s.faces = map[*gotext.Font]fontFace{}
		}
		s.faces[textFont.parsed] = shapedFace
	}
	return shapedFace.face
}

// layOutParagraph lays out the paragraph of the run's runes from start to
// end onto the layout's next lines, and answers whether it ends in a hard
// break, whose clusters are placed where its last line ends.
func (s *Shaper) layOutParagraph(start, end int) bool {
	content := end
	for content > start && isHardBreak(s.runes[content-1]) {
		content--
	}
	if content == start {
		s.layout.LineWidths = append(s.layout.LineWidths, 0)
		s.lineRightToLeft = append(s.lineRightToLeft, false)
		s.lineEndX = 0
	} else {
		s.layOutContent(start, content)
	}
	breakCluster, _ := slices.BinarySearch(s.graphemeStarts, content)
	for ; breakCluster < len(s.graphemeStarts) && s.graphemeStarts[breakCluster] < end; breakCluster++ {
		s.placeLineEnd(breakCluster)
	}
	return content < end
}

// layOutContent shapes and wraps the paragraph's runes from start to end,
// none of them a hard break, onto the layout's next lines.
func (s *Shaper) layOutContent(start, end int) {
	runes := s.runes[start:end]
	// go-text's segmenter takes a paragraph's direction rather than finding
	// it, so its bidi pass runs once here, to find it.
	runs := s.paragraph.Segment(runes, bidi.Neutral)
	level := runs.Run(0).Level
	for index := range runs.NumRuns() {
		level = min(level, runs.Run(index).Level)
	}
	direction := di.DirectionLTR
	if level%2 == 1 {
		direction = di.DirectionRTL
	}
	// The segmenter splits the paragraph into runs of one face, each the
	// face of the font drawing its characters, as ResolveFace answers.
	input := shaping.Input{Text: runes, RunEnd: len(runes), Direction: direction, Size: fixed.I(shapingEm), Language: s.language}
	s.outputs = s.outputs[:0]
	s.nextRuneToResolve = start
	for _, run := range s.splitter.Split(input, (*faceResolver)(s)) {
		// The segmenter splits by no rune's language, so each of its runs is
		// shaped in pieces of one language each.
		for pieceStart := run.RunStart; pieceStart < run.RunEnd; {
			runeLanguage := s.findRuneLanguage(start + pieceStart)
			piece := run
			piece.RunStart = pieceStart
			piece.RunEnd = pieceStart + 1
			for piece.RunEnd < run.RunEnd && s.findRuneLanguage(start+piece.RunEnd) == runeLanguage {
				piece.RunEnd++
			}
			if runeLanguage != s.input.Language {
				piece.Language = resolveLanguage(runeLanguage, piece.Script)
			}
			output := s.shaper.Shape(piece)
			s.sizeObjects(&output, start)
			s.outputs = append(s.outputs, output)
			pieceStart = piece.RunEnd
		}
	}
	// Measured before AddSpacing, which would space a piece's ends too.
	widestPieceWidth := s.measureWidestPiece(start, end)
	s.layout.NarrowestWidth = max(s.layout.NarrowestWidth, float32(widestPieceWidth)*s.scale)
	if s.tracking != 0 {
		shaping.AddSpacing(s.outputs, runes, 0, s.tracking)
	}
	config := shaping.WrapConfig{Direction: direction}
	// No piece is wider than the width, so the wrapper is told never to break
	// within one: it counts against the width what is no part of a word, such
	// as every trailing space but the last or half a letter spacing, and
	// would split a word that fits.
	if widestPieceWidth <= s.maxWidth {
		config.BreakPolicy = shaping.Never
	}
	if s.maxWidth < math.MaxInt32 && s.tryPlaceOnOneLine(config, start, end) {
		return
	}
	s.wrapper.Prepare(config, s.breakRunes[start:end], shaping.NewSliceIterator(s.outputs))
	for done := false; !done; {
		var line shaping.WrappedLine
		line, done = s.wrapper.WrapNextLineF(s.maxWidth)
		if line.Line != nil {
			s.placeLine(line, start, direction)
			s.lineRightToLeft = append(s.lineRightToLeft, direction == di.DirectionRTL)
			// The next line starts at the paragraph's rune NextLine.
			if next := start + line.NextLine; !done && !unicode.IsSpace(s.runes[next-1]) {
				cluster, _ := slices.BinarySearch(s.graphemeStarts, next)
				s.layout.Clusters[cluster-1].IsWrappedWithoutSpace = true
			}
		}
	}
}

// measureWidestPiece answers the width, in shaping units, of the widest
// piece of the paragraph of the run's runes from start to end, shaped and its
// letters not yet spaced: each measured as a line of its own, its trailing
// spaces left out and its letters spaced between them.
func (s *Shaper) measureWidestPiece(start, end int) fixed.Int26_6 {
	s.glyphClusters = slices.Grow(s.glyphClusters[:0], end-start)[:end-start]
	clear(s.glyphClusters)
	for _, output := range s.outputs {
		for _, glyph := range output.Glyphs {
			cluster := &s.glyphClusters[glyph.ClusterIndex]
			cluster.startsHere = true
			cluster.advance += glyph.Advance
			// go-text takes a glyph of no ink for a space.
			cluster.inked = cluster.inked || glyph.Width != 0
		}
	}
	// Half a letter spacing from each of two letters, as go-text halves it.
	spacing := s.tracking / 2 * 2
	var widestWidth fixed.Int26_6
	pieceStart := 0
	for _, runEnd := range s.pieceEnds {
		pieceEnd := min(runEnd-start, len(s.glyphClusters))
		// No line breaks within a glyph cluster.
		if pieceEnd < len(s.glyphClusters) && !s.glyphClusters[pieceEnd].startsHere {
			continue
		}
		var advance, width fixed.Int26_6
		for index := pieceStart; index < pieceEnd; index++ {
			cluster := s.glyphClusters[index]
			if !cluster.startsHere {
				continue
			}
			if index > pieceStart {
				advance += spacing
			}
			advance += cluster.advance
			if cluster.inked {
				width = advance
			}
		}
		widestWidth = max(widestWidth, width)
		pieceStart = pieceEnd
	}
	return widestWidth
}

// tryPlaceOnOneLine places the paragraph of the run's runes from start to
// end, shaped, on one line when the line it makes without wrapping is no
// wider than the wrap width, and answers whether it did. go-text's wrapper
// counts against a width what its finished line leaves out, such as half a
// letter spacing in right-to-left text, or a space where directions mix, so
// it would break a paragraph that fits.
func (s *Shaper) tryPlaceOnOneLine(config shaping.WrapConfig, start, end int) bool {
	// A finished line is its glyphs' advances less, at most, one blank glyph's,
	// and half a letter spacing from each glyph a line could start at, which
	// go-text takes at each place it could break right-to-left text: a
	// paragraph wider than that is not tried.
	var advances, widestBlank fixed.Int26_6
	for _, output := range s.outputs {
		for _, glyph := range output.Glyphs {
			advances += glyph.Advance - max(s.tracking/2, 0)
			if glyph.Width == 0 {
				widestBlank = max(widestBlank, glyph.Advance)
			}
		}
	}
	if advances-widestBlank > s.maxWidth {
		return false
	}
	// The wrapper trims advances in the glyphs it is given, so it is given
	// copies: a paragraph that does not fit is wrapped as shaped.
	s.oneLineOutputs = append(s.oneLineOutputs[:0], s.outputs...)
	for index := range s.oneLineOutputs {
		s.oneLineOutputs[index].Glyphs = slices.Clone(s.oneLineOutputs[index].Glyphs)
	}
	s.wrapper.Prepare(config, s.breakRunes[start:end], shaping.NewSliceIterator(s.oneLineOutputs))
	line, done := s.wrapper.WrapNextLineF(math.MaxInt32)
	if !done || line.Line == nil {
		return false
	}
	var width fixed.Int26_6
	for _, run := range line.Line {
		for _, glyph := range run.Glyphs {
			width += glyph.Advance
		}
	}
	if width > s.maxWidth {
		return false
	}
	s.placeLine(line, start, config.Direction)
	s.lineRightToLeft = append(s.lineRightToLeft, config.Direction == di.DirectionRTL)
	return true
}

// sizeObjects gives each glyph of output, shaped of a paragraph whose runes
// start at the run's rune start, that is an object its width as its
// advance and content and its raise as its offset, which points up, and
// each that is an object of no width the default font's missing glyph,
// whose face shaped it.
func (s *Shaper) sizeObjects(output *shaping.Output, start int) {
	sized := false
	for index := range output.Glyphs {
		glyph := &output.Glyphs[index]
		objectIndex := s.runeObjects[start+glyph.ClusterIndex]
		if objectIndex < 0 {
			continue
		}
		object := s.input.Objects[objectIndex]
		var advance fixed.Int26_6
		if object.Width > 0 {
			advance = fixed.Int26_6(object.Width / s.scale)
		} else {
			glyph.GlyphID = 0
			advance = output.FromFontUnit(output.Face.HorizontalAdvance(0))
		}
		// A glyph of no width ending a run is taken for a space.
		glyph.Advance = advance
		glyph.XAdvance = advance
		glyph.Width = advance
		glyph.XOffset = 0
		glyph.YOffset = fixed.Int26_6(object.Raise / s.scale)
		sized = true
	}
	if sized {
		output.RecalculateAll()
	}
}

// placeLine places wrapped, the next line of the paragraph running in
// direction whose runes start at the run's rune start, its runs left to right
// in their visual order, with each of its glyphs, and measures it. The
// wrapper takes the advance of the space ending a line from its glyph, the
// rightmost, or the leftmost of a right-to-left paragraph: it is given back,
// so the line's text ends after the space, which hangs past the line's width.
func (s *Shaper) placeLine(wrapped shaping.WrappedLine, start int, direction di.Direction) {
	line := wrapped.Line
	s.runOfVisualIndex = slices.Grow(s.runOfVisualIndex[:0], len(line))[:len(line)]
	for index, run := range line {
		s.runOfVisualIndex[run.VisualIndex] = index
	}
	trimmed := wrapped.TrimmedTrailingWhitespace
	rightToLeftParagraph := direction == di.DirectionRTL
	var x fixed.Int26_6
	if trimmed != 0 {
		if rightToLeftParagraph {
			line[s.runOfVisualIndex[0]].Glyphs[0].Advance += trimmed
			x = -trimmed
		} else {
			glyphs := line[s.runOfVisualIndex[len(line)-1]].Glyphs
			glyphs[len(glyphs)-1].Advance += trimmed
		}
	}
	for _, runIndex := range s.runOfVisualIndex {
		run := line[runIndex]
		rightToLeft := run.Direction.Progression() == di.TowardTopLeft
		runFont := s.faces[run.Face.Font].font
		for glyph := 0; glyph < len(run.Glyphs); {
			cluster := run.Glyphs[glyph]
			glyphCount := max(cluster.GlyphCount, 1)
			var advance fixed.Int26_6
			for _, clusterGlyph := range run.Glyphs[glyph : glyph+glyphCount] {
				s.placeGlyph(runFont, clusterGlyph, x+advance, start+clusterGlyph.ClusterIndex)
				advance += clusterGlyph.Advance
			}
			s.placeClusters(cluster, start, x, advance, rightToLeft)
			x += advance
			glyph += glyphCount
		}
	}
	width := x - trimmed
	endX := x
	if rightToLeftParagraph {
		width = x
		endX = -trimmed
	}
	s.layout.LineWidths = append(s.layout.LineWidths, float32(width)*s.scale)
	s.lineEndX = float32(endX) * s.scale
}

// placeGlyph places glyph, of glyphFont, shaped of the cluster starting at
// the run's rune character, on the line being placed, its pen at x, in
// shaping units, moved by its offsets, which point up as go-text's do: an
// object of a width is of no font.
func (s *Shaper) placeGlyph(glyphFont *Loaded, glyph shaping.Glyph, x fixed.Int26_6, character int) {
	line := len(s.layout.LineWidths)
	pen := m.Vec2{X: float32(x+glyph.XOffset) * s.scale, Y: s.layout.Baseline + float32(line)*s.lineHeight - float32(glyph.YOffset)*s.scale}
	placed := Glyph{Font: glyphFont, ID: GlyphID(glyph.GlyphID), Rune: character, Pen: pen}
	if objectIndex := s.runeObjects[character]; objectIndex >= 0 && s.input.Objects[objectIndex].Width > 0 {
		placed.Font = nil
		placed.ID = 0
	}
	s.layout.Glyphs = append(s.layout.Glyphs, placed)
	s.lineOfGlyph = append(s.lineOfGlyph, line)
}

// placeClusters places, on the line being placed, the grapheme clusters
// starting in the runes of cluster, a glyph cluster of a paragraph whose
// runes start at the run's rune start, drawn at x, sharing its advance
// evenly, from its right when rightToLeft. A glyph cluster starting none,
// drawn in another font within a grapheme, is covered by that grapheme.
func (s *Shaper) placeClusters(cluster shaping.Glyph, start int, x, advance fixed.Int26_6, rightToLeft bool) {
	line := len(s.layout.LineWidths)
	first, _ := slices.BinarySearch(s.graphemeStarts, start+cluster.ClusterIndex)
	end, _ := slices.BinarySearch(s.graphemeStarts, start+cluster.ClusterIndex+cluster.RuneCount)
	left := float32(x) * s.scale
	width := float32(advance) * s.scale
	if first == end && first > 0 {
		s.widenClusterBounds(first-1, left, width)
	}
	for grapheme := first; grapheme < end; grapheme++ {
		share := width / float32(end-first)
		offset := width * float32(grapheme-first) / float32(end-first)
		shareLeft := left + offset
		if rightToLeft {
			offset = width - offset
			shareLeft = left + offset - share
		}
		s.layout.ClusterPositions[grapheme] = m.Vec2{X: left + offset, Y: s.layout.Baseline + float32(line)*s.lineHeight}
		s.widenClusterBounds(grapheme, shareLeft, share)
	}
}

// widenClusterBounds widens the bounds of the cluster at index, on the line
// being placed, to cover width from left.
func (s *Shaper) widenClusterBounds(index int, left, width float32) {
	line := len(s.layout.LineWidths)
	cluster := &s.layout.Clusters[index]
	// Bounds not yet placed have no height.
	if cluster.Bounds.Height != 0 {
		right := max(left+width, cluster.Bounds.X+cluster.Bounds.Width)
		left = min(left, cluster.Bounds.X)
		width = right - left
	}
	cluster.Line = line
	cluster.Bounds = m.Rect{X: left, Y: float32(line) * s.lineHeight, Width: width, Height: s.lineHeight}
}

// placeLineEnd places cluster, a hard break's or the runes' end, where the
// layout's last line ends.
func (s *Shaper) placeLineEnd(cluster int) {
	line := len(s.layout.LineWidths) - 1
	position := m.Vec2{X: s.lineEndX, Y: s.layout.Baseline + float32(line)*s.lineHeight}
	s.layout.ClusterPositions[cluster] = position
	s.layout.Clusters[cluster].Line = line
	s.layout.Clusters[cluster].Bounds = m.Rect{X: position.X, Y: float32(line) * s.lineHeight, Height: s.lineHeight}
}

// alignLines sizes the layout's box, the input's wrap width or its widest
// line, by its lines' height, moves each cluster position and each glyph by
// its line's alignment in it, and gives each cluster its line's direction.
func (s *Shaper) alignLines() {
	width := s.input.WrapWidth
	if width <= 0 {
		width = slices.Max(s.layout.LineWidths)
	}
	s.layout.Size = m.Vec2{X: width, Y: float32(len(s.layout.LineWidths)) * s.lineHeight}
	s.lineOffsets = s.lineOffsets[:0]
	for line, lineWidth := range s.layout.LineWidths {
		room := width - lineWidth
		var offset float32
		switch {
		case s.input.Align == AlignCenter:
			offset = room / 2
		case (s.input.Align == AlignEnd) != s.lineRightToLeft[line]:
			offset = room
		}
		s.lineOffsets = append(s.lineOffsets, offset)
	}
	for index, cluster := range s.layout.Clusters {
		offset := s.lineOffsets[cluster.Line]
		s.layout.ClusterPositions[index].X += offset
		s.layout.Clusters[index].Bounds.X += offset
		s.layout.Clusters[index].IsLineRightToLeft = s.lineRightToLeft[cluster.Line]
	}
	for glyph, line := range s.lineOfGlyph {
		s.layout.Glyphs[glyph].Pen.X += s.lineOffsets[line]
	}
}

// findRuneLanguage answers the language of the run's rune at index: its own,
// else the run's.
func (s *Shaper) findRuneLanguage(index int) string {
	if index < len(s.input.RuneLanguages) {
		return cmp.Or(s.input.RuneLanguages[index], s.input.Language)
	}
	return s.input.Language
}

// findWords finds the words of the runes, each placed on its clusters.
// go-text's iterator skips a word starting where the one it answered ends, as
// an ideograph after an ideograph does, and one starting with a connector, so
// what lies between two of its words is searched for those: it answers no word
// boundaries they could be read from.
func (s *Shaper) findWords() {
	// Lines break around an object as around a letter, which to a word it is
	// not, so the segmenter is given the runes, whatever it read for them.
	if len(s.input.Objects) > 0 {
		s.segmenter.Init(s.runes)
	}
	previousEnd := 0
	for words := s.segmenter.WordIterator(); words.Next(); {
		word := words.Word()
		s.findSkippedWords(previousEnd, word.Offset)
		previousEnd = word.Offset + len(word.Text)
		s.placeWord(word.Offset, previousEnd)
	}
	s.findSkippedWords(previousEnd, len(s.runes))
}

// findSkippedWords finds the words go-text's iterator skipped among the runes
// from start to end, what lies between two of its words: the one they begin
// with, if any, and each that starts with a connector. A space or any other
// punctuation mark begins none, as most of what lies between words does, and
// the iterator skips no word the whole runes begin with.
func (s *Shaper) findSkippedWords(start, end int) {
	if start > 0 && start < end && !unicode.IsSpace(s.runes[start]) && !unicode.IsPunct(s.runes[start]) {
		s.wordSegmenter.Init(s.runes[start:end])
		if words := s.wordSegmenter.WordIterator(); words.Next() && words.Word().Offset == 0 {
			wordEnd := start + len(words.Word().Text)
			s.placeWord(start, wordEnd)
			start = wordEnd
		}
	}
	// Whether the runes before are of one of Unicode's words that is none of
	// canvas's, such as one starting with a narrow no-break space, which a
	// connector goes on with.
	joined := false
	for start < end {
		character := s.runes[start]
		if isConnector(character) && !joined {
			start = s.findConnectorWord(start, end)
			continue
		}
		joined = isLetterOrNumber(character) || joined && carriesWord(character)
		start++
	}
}

// findConnectorWord places the word that starts with the connector at the rune
// start, ending at end at most, and answers where it ends: a run of connectors
// no letter or number follows is no word, and ends all the same.
func (s *Shaper) findConnectorWord(start, end int) int {
	// A letter before a connector joins it and changes nothing after it, so
	// with one put before it, go-text's iterator answers its word after the
	// letter. The runes are segmented up to the next connector a word may start
	// with, so a text of many is not segmented over and over.
	s.wordRunes = append(s.wordRunes[:0], 'A', s.runes[start])
	for index := start + 1; index < end; index++ {
		if isConnector(s.runes[index]) && !carriesWord(s.runes[index-1]) {
			break
		}
		s.wordRunes = append(s.wordRunes, s.runes[index])
	}
	s.wordSegmenter.Init(s.wordRunes)
	words := s.wordSegmenter.WordIterator()
	words.Next()
	word := words.Word().Text[1:]
	wordEnd := start + len(word)
	if slices.ContainsFunc(word, isLetterOrNumber) {
		s.placeWord(start, wordEnd)
	}
	return wordEnd
}

// placeWord places the word of the runes from start to end: its start on the
// cluster it starts in, and its end on the first cluster after it.
func (s *Shaper) placeWord(start, end int) {
	first, found := slices.BinarySearch(s.graphemeStarts, start)
	if !found {
		first--
	}
	after, _ := slices.BinarySearch(s.graphemeStarts, end)
	s.layout.Clusters[first].IsWordStart = true
	s.layout.Clusters[after].IsWordEnd = true
}

// fontFace is a face the shaper made of a font, and the font.
type fontFace struct {
	face *gotext.Face
	font *Loaded
}

// glyphCluster is, for one rune of a paragraph, the glyph cluster starting at
// it: startsHere is false where none does, inked whether any of its glyphs has
// ink, and advance is theirs, in shaping units.
type glyphCluster struct {
	startsHere, inked bool
	advance           fixed.Int26_6
}

// isConnector answers whether character is one of Unicode's connectors, such
// as an underscore, which joins the letters and numbers beside it into a word.
func isConnector(character rune) bool { return unicode.Is(unicode.Pc, character) }

// carriesWord answers whether a word may run over character into a connector
// after it: a letter, a number, a connector, a narrow no-break space, which
// Unicode takes for one, or a mark or control on one of those, which a zero
// width space is not.
func carriesWord(character rune) bool {
	return unicode.In(character, unicode.L, unicode.N, unicode.Pc, unicode.M, unicode.Cf) && character != '\u200b' || character == '\u202f'
}

// isLetterOrNumber answers whether character is a letter or a number.
func isLetterOrNumber(character rune) bool {
	return unicode.IsLetter(character) || unicode.IsNumber(character)
}

// isHardBreak answers whether character forces a line break by Unicode's
// line breaking (UAX #14): a line feed, a carriage return, a next line, a
// line or paragraph separator, a line tabulation or a form feed.
func isHardBreak(character rune) bool {
	switch character {
	case '\n', '\r', '\u0085', ' ', ' ', '\v', '\f':
		return true
	}
	return false
}

// resolveLanguage answers the language a run of script written in tag is
// shaped in, as go-text's segmenter resolves the one language it is given:
// a language not written in script is shaped as one that is, and one
// go-text does not know as it is.
func resolveLanguage(tag string, script language.Script) language.Language {
	canonicalLanguage := language.NewLanguage(tag)
	languageID, found := language.NewLangID(canonicalLanguage)
	if !found {
		return canonicalLanguage
	}
	if scriptLanguage := language.ScriptToLang[script]; scriptLanguage != 0 && !languageID.UseScript(script) {
		return scriptLanguage.Language()
	}
	return languageID.Language()
}
