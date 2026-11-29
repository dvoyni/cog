package canvas

import (
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas/font"
)

// TextLayout is a run of text shaped, broken into lines and measured, which
// FontLibrary.Layout answers, in world units from its box's top left, y
// pointing down. Its box is the run's wrap width, or its widest line
// without wrapping, by its lines' height.
type TextLayout struct {
	// layout is the run laid out by the font package, its box, baseline,
	// lines' widths and clusters' positions, its glyphs moved into glyphs.
	layout font.Layout
	// em is the run's em, in world units, which its glyphs' fields are
	// scaled by.
	em float32
	// fontFilter is the filter a run of it reads its glyphs with when it
	// names none, its font's: nearest where a bitmap font measures its
	// language, else linear, as a distance field is read.
	fontFilter Filter
	// glyphs are the layout's glyphs, each with the span its rune is of,
	// line by line, each line's left to right, but for those of no field
	// once laid out for drawing.
	glyphs []placedGlyph
	// spanIcons are the icon each of the run's spans is, nil for a span of
	// text and for a name no icon is registered under, and none for a run
	// of no spans.
	spanIcons []*placedIcon
}

// Size answers the layout's box.
func (l TextLayout) Size() m.Vec2 { return l.layout.Size }

// NarrowestWidth answers how narrow the run can be: the width of its widest
// piece that no line breaks, a word or an icon, with what no break parts from
// it, such as the full stop after it, its trailing spaces left out. It is the
// same at every wrap width, and a run wrapped at it or wider is broken between
// its pieces alone, so a caller sizing the run, such as a layout engine, takes
// it as the run's minimum width. A run of no piece answers zero, which as a
// WrapWidth wraps nothing.
func (l TextLayout) NarrowestWidth() float32 { return l.layout.NarrowestWidth }

// LineCount answers how many lines the layout has: one at least, an empty
// paragraph's line holding nothing.
func (l TextLayout) LineCount() int { return len(l.layout.LineWidths) }

// Baseline answers the first line's baseline, from the box's top.
func (l TextLayout) Baseline() float32 { return l.layout.Baseline }

// LineWidth answers the width of line, counted from zero, its trailing
// spaces left out.
func (l TextLayout) LineWidth(line int) float32 { return l.layout.LineWidths[line] }

// ClusterPosition answers where the grapheme cluster cluster of the run's
// text starts, counted from zero, on its line's baseline: its left edge in
// left-to-right text, its right edge in right-to-left text. One past the
// last cluster answers where the text ends; a hard break's cluster, such as
// a newline's, is where its line ends. A ligature's width is shared evenly
// by the clusters it draws.
func (l TextLayout) ClusterPosition(cluster int) m.Vec2 { return l.layout.ClusterPositions[cluster] }

// findIcon answers the icon glyph is, nil for a glyph of a font.
func (l TextLayout) findIcon(glyph placedGlyph) *placedIcon {
	if glyph.font != nil {
		return nil
	}
	return l.spanIcons[glyph.span]
}

// placedGlyph is one glyph a layout draws: the font of the run's set that
// draws it and its id in that font, the index of its field in the
// FontLibrary's glyph table once laid out for drawing, the index of the
// span of the run's Spans it is of, zero for a run of no spans, and its pen
// on its line's baseline, in world units from the box's top left. An icon
// is a glyph of no font, its span's icon, its pen its bottom left.
type placedGlyph struct {
	font  *font.Loaded
	id    font.GlyphID
	field uint32
	span  uint32
	pen   m.Vec2
}

// placedIcon is an icon a layout places, as it was registered when the
// layout was made: its image and frame, its size in world units, its
// bottom raised above the baseline by offset, in em, and whether it takes
// its span's tint.
type placedIcon struct {
	image  Image
	frame  uint32
	size   m.Vec2
	offset float32
	tinted bool
}
