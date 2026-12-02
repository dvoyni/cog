package font

import (
	"cmp"
	"fmt"
	"image"
	"math"
	"slices"
	"sort"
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
// a line breaking before a piece only where, with it, it would be wider,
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
	// a hard break's where its line ends, past the line's width by the spaces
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
// and objects are of none. A narrow no-break space is of a word only within it,
// never where it starts or ends.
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

// objectBreakCharacter is the character an object is to the segmenter's
// line breaking: a letter, so a line breaks around an object as around a
// letter, never between it and a letter beside it, where Unicode's line
// breaking (UAX #14) breaks around the object replacement character.
const objectBreakCharacter = 'A'

// narrowNoBreakSpace is the narrow no-break space, which Unicode's word breaks
// (UAX #29) take for a connector, as Mongolian writes its suffixes after one,
// and which French writes beside its quotes and before some of its punctuation.
const narrowNoBreakSpace = '\u202f'

// Shaper lays runs of text out and fills glyphs' outlines. It holds
// go-text's shaper and segmenters, a face of each font it
// used, which keep what they read, and the scratch of the run it lays out,
// so it is not safe for concurrent use: each job laying text out takes one
// of its own. The zero Shaper is ready.
type Shaper struct {
	shaper    shaping.HarfbuzzShaper
	splitter  shaping.Segmenter
	paragraph bidi.Paragraph
	segmenter segmenter.Segmenter
	// faces are a face of each font the shaper used, and the font, by its
	// parsed font, which go-text's shaper keeps its own state of by as well,
	// and which each loaded font has of its own.
	faces map[*gotext.Font]fontFace
	// The run being laid out: its input, the line height and baseline of
	// the font measuring its language, its em in world units over its
	// shaping em, the width its lines wrap at and half its tracking, which
	// spaces each side of a letter, both in shaping units, and its language as
	// the shaper takes it, with the layout so far.
	input        Input
	lineHeight   float32
	scale        float32
	maxWidth     fixed.Int26_6
	halfTracking fixed.Int26_6
	language     language.Language
	layout       Layout
	// runes are the run's runes, each object's objectCharacter; breakRunes
	// the same, each object's objectBreakCharacter, which the segmenter
	// breaks lines in; runeObjects the index in the input's Objects of
	// the object each rune is, -1 for none; outputs a paragraph's runs
	// shaped; and graphemeStarts the rune each of the runes' grapheme clusters
	// starts at.
	runes          []rune
	breakRunes     []rune
	runeObjects    []int
	outputs        []shaping.Output
	graphemeStarts []int
	// pieceEnds are the rune each piece of the paragraph being laid out ends
	// before, from one of Unicode's line breaks to the next, of the run's
	// runes as they are found and then of the paragraph's, and
	// glyphClusters the paragraph's glyph clusters, by the rune each starts
	// at, which measure its pieces and its lines; lineEnds are the rune of
	// the paragraph each of its lines ends before.
	pieceEnds     []int
	glyphClusters []glyphCluster
	lineEnds      []int
	// lineRuns are a line's runs in their visual order, left to right, each
	// of its paragraph's shaped runs cut to the glyphs the line holds, and
	// lineClusters its glyph clusters in theirs, trailingClusters those of its
	// trailing spaces.
	lineRuns         []shaping.Output
	lineClusters     []lineCluster
	trailingClusters []lineCluster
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
// line's height. A line goes on a piece at a time while it measures no
// wider than the wrap width, as LineWidths measures it, and a word too long
// for its line breaks between grapheme clusters. The answer's slices are its
// own.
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
		// The widest a line may measure, as extendLine measures it, no wider
		// than the wrap width: the division, truncated,
		// can fall a unit short of the advance a width was measured from.
		s.maxWidth = fixed.Int26_6(limit)
		for float32(s.maxWidth+1)*s.scale <= input.WrapWidth {
			s.maxWidth++
		}
	}
	s.halfTracking = fixed.Int26_6(input.Tracking*shapingEm*64) / 2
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
	s.graphemeStarts = s.appendGraphemeStarts(s.graphemeStarts[:0])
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

// AppendClusterStarts appends to starts the index among runes of the first rune
// of each of their grapheme clusters, the first first, and answers it: the
// Clusters a Layout of runes holding no Object has, but for their end, found
// without laying the runes out, so no font is asked of them. It allocates
// nothing but to grow starts, once the shaper's scratch is as long as the runes.
func (s *Shaper) AppendClusterStarts(runes []rune, starts []int) []int {
	s.segmenter.Init(runes)
	return s.appendGraphemeStarts(starts)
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

// appendGraphemeStarts appends to starts the index of the first rune of each
// grapheme cluster of the runes the segmenter was given, and answers it.
func (s *Shaper) appendGraphemeStarts(starts []int) []int {
	for iterator := s.segmenter.GraphemeIterator(); iterator.Next(); {
		starts = append(starts, iterator.Grapheme().Offset)
	}
	return starts
}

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
	s.findGlyphClusters(end - start)
	s.keepBreakablePieceEnds(start)
	s.layout.NarrowestWidth = max(s.layout.NarrowestWidth, float32(s.measureWidestPiece())*s.scale)
	s.breakLines(start)
	lineStart := 0
	for line, lineEnd := range s.lineEnds {
		s.placeLine(start, lineStart, lineEnd, direction)
		s.lineRightToLeft = append(s.lineRightToLeft, direction == di.DirectionRTL)
		if next := start + lineEnd; line < len(s.lineEnds)-1 && !unicode.IsSpace(s.runes[next-1]) {
			cluster, _ := slices.BinarySearch(s.graphemeStarts, next)
			s.layout.Clusters[cluster-1].IsWrappedWithoutSpace = true
		}
		lineStart = lineEnd
	}
}

// findGlyphClusters finds the glyph clusters of the paragraph being laid out,
// of runeCount runes, shaped.
func (s *Shaper) findGlyphClusters(runeCount int) {
	s.glyphClusters = slices.Grow(s.glyphClusters[:0], runeCount)[:runeCount]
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
}

// keepBreakablePieceEnds makes the pieceEnds of the paragraph being laid out,
// whose runes start at the run's rune start, the paragraph's own, keeping only
// those a line may break at: none within a glyph cluster.
func (s *Shaper) keepBreakablePieceEnds(start int) {
	runeCount := len(s.glyphClusters)
	breakableEnds := s.pieceEnds[:0]
	for _, runEnd := range s.pieceEnds {
		pieceEnd := min(runEnd-start, runeCount)
		if pieceEnd == runeCount || s.glyphClusters[pieceEnd].startsHere {
			breakableEnds = append(breakableEnds, pieceEnd)
		}
	}
	s.pieceEnds = breakableEnds
}

// measureWidestPiece answers the width, in shaping units, of the widest
// piece of the paragraph being laid out, each measured as a line of its own.
func (s *Shaper) measureWidestPiece() fixed.Int26_6 {
	var widestWidth fixed.Int26_6
	pieceStart := 0
	for _, pieceEnd := range s.pieceEnds {
		var measure lineMeasure
		s.extendLine(&measure, pieceStart, pieceEnd)
		widestWidth = max(widestWidth, measure.width)
		pieceStart = pieceEnd
	}
	return widestWidth
}

// extendLine extends measure, of a line of the paragraph being laid out, by
// the glyph clusters starting at its runes from start to end.
func (s *Shaper) extendLine(measure *lineMeasure, start, end int) {
	for index := start; index < end; index++ {
		cluster := s.glyphClusters[index]
		if !cluster.startsHere {
			continue
		}
		if measure.hasCluster {
			measure.advance += 2 * s.halfTracking
		}
		measure.hasCluster = true
		measure.advance += cluster.advance
		if cluster.inked {
			measure.width = measure.advance
		}
	}
}

// breakLines finds the lineEnds of the paragraph being laid out, whose runes
// start at the run's rune start: a line goes on a piece at a time while it
// measures no wider than the wrap width, and a piece too wide for a line of
// its own is broken between grapheme clusters.
func (s *Shaper) breakLines(start int) {
	s.lineEnds = s.lineEnds[:0]
	if s.maxWidth < math.MaxInt32 {
		lineStart := 0
		lineEnd := 0
		var measure lineMeasure
		for _, pieceEnd := range s.pieceEnds {
			lineStart = s.goOnLine(&measure, lineStart, lineEnd, pieceEnd)
			if measure.width > s.maxWidth {
				lineStart = s.breakPiece(&measure, start, lineStart, pieceEnd)
			}
			lineEnd = pieceEnd
		}
	}
	s.lineEnds = append(s.lineEnds, len(s.glyphClusters))
}

// breakPiece breaks the runes of the paragraph being laid out from lineStart
// to pieceEnd, a piece too wide for a line of its own, onto lines of as many
// of its grapheme clusters as measure no wider than the wrap width, one at
// least, and answers where the last of them starts, which a line goes on
// from, measure measuring it. The paragraph's runes start at the run's rune
// start.
func (s *Shaper) breakPiece(measure *lineMeasure, start, lineStart, pieceEnd int) int {
	*measure = lineMeasure{}
	lineEnd := lineStart
	grapheme, _ := slices.BinarySearch(s.graphemeStarts, start+lineStart+1)
	for ; lineEnd < pieceEnd; grapheme++ {
		graphemeEnd := pieceEnd
		if grapheme < len(s.graphemeStarts) {
			graphemeEnd = min(s.graphemeStarts[grapheme]-start, pieceEnd)
		}
		// No line breaks within a glyph cluster.
		if graphemeEnd < pieceEnd && !s.glyphClusters[graphemeEnd].startsHere {
			continue
		}
		lineStart = s.goOnLine(measure, lineStart, lineEnd, graphemeEnd)
		lineEnd = graphemeEnd
	}
	return lineStart
}

// goOnLine goes on with the line of the paragraph being laid out that starts
// at lineStart, measure measuring it up to lineEnd, to end, and answers where
// the line now starts: where it would then measure wider than the wrap width
// and holds anything, it ends at lineEnd first, and measure measures the next.
func (s *Shaper) goOnLine(measure *lineMeasure, lineStart, lineEnd, end int) int {
	s.extendLine(measure, lineEnd, end)
	if measure.width <= s.maxWidth || lineEnd == lineStart {
		return lineStart
	}
	s.lineEnds = append(s.lineEnds, lineEnd)
	*measure = lineMeasure{}
	s.extendLine(measure, lineEnd, end)
	return lineEnd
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

// placeLine places the line of the runes from lineStart to lineEnd of the
// paragraph running in direction whose runes start at the run's rune start,
// the next line, its glyph clusters left to right in their visual order,
// half the tracking on each side of each but at the line's ends, and measures
// it. Its trailing spaces end it in the paragraph's direction, past its width,
// whichever way the text before them reads (UAX #9's rule L1), so the line's
// text ends after them.
func (s *Shaper) placeLine(start, lineStart, lineEnd int, direction di.Direction) {
	s.cutLineRuns(lineStart, lineEnd)
	orderRunsVisually(direction, s.lineRuns)
	trailingStart := lineEnd
	for trailingStart > lineStart && !s.glyphClusters[trailingStart-1].inked {
		trailingStart--
	}
	rightToLeftParagraph := direction == di.DirectionRTL
	s.lineClusters = s.lineClusters[:0]
	s.trailingClusters = s.trailingClusters[:0]
	for _, run := range s.lineRuns {
		runFont := s.faces[run.Face.Font].font
		rightToLeft := run.Direction.Progression() == di.TowardTopLeft
		for glyph := 0; glyph < len(run.Glyphs); {
			glyphEnd := glyph + max(run.Glyphs[glyph].GlyphCount, 1)
			cluster := lineCluster{font: runFont, glyphs: run.Glyphs[glyph:glyphEnd], rightToLeft: rightToLeft}
			if run.Glyphs[glyph].ClusterIndex < trailingStart {
				s.lineClusters = append(s.lineClusters, cluster)
			} else {
				cluster.rightToLeft = rightToLeftParagraph
				s.trailingClusters = append(s.trailingClusters, cluster)
			}
			glyph = glyphEnd
		}
	}
	slices.SortFunc(s.trailingClusters, func(left, right lineCluster) int {
		return cmp.Compare(left.glyphs[0].ClusterIndex, right.glyphs[0].ClusterIndex)
	})
	if rightToLeftParagraph {
		slices.Reverse(s.trailingClusters)
		s.lineClusters = slices.Insert(s.lineClusters, 0, s.trailingClusters...)
	} else {
		s.lineClusters = append(s.lineClusters, s.trailingClusters...)
	}
	var measure lineMeasure
	s.extendLine(&measure, lineStart, lineEnd)
	var x fixed.Int26_6
	endX := measure.advance
	if rightToLeftParagraph {
		x = measure.width - measure.advance
		endX = x
	}
	for index, cluster := range s.lineClusters {
		clusterX := x
		if index > 0 {
			x += s.halfTracking
		}
		for _, glyph := range cluster.glyphs {
			s.placeGlyph(cluster.font, glyph, x, start+glyph.ClusterIndex)
			x += glyph.Advance
		}
		if index < len(s.lineClusters)-1 {
			x += s.halfTracking
		}
		s.placeClusters(cluster.glyphs[0], start, clusterX, x-clusterX, cluster.rightToLeft)
	}
	s.layout.LineWidths = append(s.layout.LineWidths, float32(measure.width)*s.scale)
	s.lineEndX = float32(endX) * s.scale
}

// cutLineRuns finds the lineRuns of the line of the runes from lineStart to
// lineEnd of the paragraph being laid out, in their logical order: each of its
// shaped runs holding any of them, cut to their glyphs.
func (s *Shaper) cutLineRuns(lineStart, lineEnd int) {
	s.lineRuns = s.lineRuns[:0]
	for _, output := range s.outputs {
		if output.Runes.Offset >= lineEnd {
			break
		}
		if output.Runes.Offset+output.Runes.Count <= lineStart {
			continue
		}
		// A run's glyphs follow its runes, backwards where it reads right to
		// left.
		rightToLeft := output.Direction.Progression() == di.TowardTopLeft
		firstRune := lineStart
		endRune := lineEnd
		if rightToLeft {
			firstRune = lineEnd
			endRune = lineStart
		}
		first := findGlyph(output.Glyphs, firstRune, rightToLeft)
		glyphEnd := findGlyph(output.Glyphs, endRune, rightToLeft)
		if first == glyphEnd {
			continue
		}
		output.Glyphs = output.Glyphs[first:glyphEnd]
		s.lineRuns = append(s.lineRuns, output)
	}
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
	// canvas's, such as one starting with a modifier symbol, which a connector
	// goes on with.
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
	// with, as findSkippedWords takes it, so a text of many is not segmented over
	// and over.
	s.wordRunes = append(s.wordRunes[:0], 'A', s.runes[start])
	joined := true
	for index := start + 1; index < end; index++ {
		character := s.runes[index]
		if isConnector(character) && !joined {
			break
		}
		joined = isLetterOrNumber(character) || joined && carriesWord(character)
		s.wordRunes = append(s.wordRunes, character)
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
// cluster it starts in, and its end on the first cluster after it. Narrow
// no-break spaces at either end are left out, each with the marks on it. Where
// nothing else is left, no word is placed: a halfwidth voicing mark, which
// counts as a letter, may be on such a space.
func (s *Shaper) placeWord(start, end int) {
	first, found := slices.BinarySearch(s.graphemeStarts, start)
	if !found {
		first--
	}
	after, _ := slices.BinarySearch(s.graphemeStarts, end)
	for first < after && s.runes[s.graphemeStarts[first]] == narrowNoBreakSpace {
		first++
	}
	for first < after && s.runes[s.graphemeStarts[after-1]] == narrowNoBreakSpace {
		after--
	}
	if first < after {
		s.layout.Clusters[first].IsWordStart = true
		s.layout.Clusters[after].IsWordEnd = true
	}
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

// lineMeasure is a line measured as it is extended a glyph cluster at a time,
// in shaping units: its advance, all its clusters', spaced between them, and
// its width, its advance up to its last inked cluster, its trailing spaces
// left out; hasCluster is whether it holds any.
type lineMeasure struct {
	advance, width fixed.Int26_6
	hasCluster     bool
}

// lineCluster is a glyph cluster of the line being placed: its glyphs, of font,
// and whether it reads right to left.
type lineCluster struct {
	glyphs      []shaping.Glyph
	font        *Loaded
	rightToLeft bool
}

// orderRunsVisually puts runs, a line's runs in their logical order, of a
// paragraph running in direction, in their visual order, left to right: in the
// paragraph's direction, each stretch of runs reading against it reversed, as
// go-text's line wrapper orders them.
func orderRunsVisually(direction di.Direction, runs []shaping.Output) {
	if direction.Progression() == di.TowardTopLeft {
		slices.Reverse(runs)
	}
	for stretchStart := 0; stretchStart < len(runs); {
		stretchEnd := stretchStart
		for stretchEnd < len(runs) && runs[stretchEnd].Direction != direction {
			stretchEnd++
		}
		slices.Reverse(runs[stretchStart:stretchEnd])
		stretchStart = stretchEnd + 1
	}
}

// findGlyph answers the index of the first of glyphs, a run's in their order,
// that is of the rune at character or after it, where the run reads left to
// right, or before it, where it reads right to left: len(glyphs) for none.
func findGlyph(glyphs []shaping.Glyph, character int, rightToLeft bool) int {
	return sort.Search(len(glyphs), func(index int) bool {
		if rightToLeft {
			return glyphs[index].ClusterIndex < character
		}
		return glyphs[index].ClusterIndex >= character
	})
}

// isConnector answers whether character is one of Unicode's connectors, such
// as an underscore, or a narrow no-break space, each of which joins the letters
// and numbers beside it into a word.
func isConnector(character rune) bool {
	return character == narrowNoBreakSpace || unicode.Is(unicode.Pc, character)
}

// carriesWord answers whether a word may run over character into a connector
// after it: a letter, a number, a connector, or a mark or control on one of
// those, which a zero width space is not.
func carriesWord(character rune) bool {
	return isConnector(character) || unicode.In(character, unicode.L, unicode.N, unicode.M, unicode.Cf) && character != '\u200b'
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
