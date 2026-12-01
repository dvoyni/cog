package canvas

import (
	"cmp"
	"fmt"
	"math"
	"slices"
	"sort"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas/font"
)

// tolerancesPerEm is how many tolerances a layout's em holds: places and edges
// of it worked out apart, which meet, differ by rounding, by less than one.
const tolerancesPerEm = 256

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
	// clusterByteStarts are the byte of the run's text each of its clusters
	// starts at, then the text's length.
	clusterByteStarts []int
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

// IsLineRightToLeft answers whether the paragraph of line, counted from zero,
// reads right to left, as its first strong character does, whichever way the
// text on the line itself reads. An empty paragraph reads left to right. It
// panics for a line the layout does not have.
func (l TextLayout) IsLineRightToLeft(line int) bool {
	if line < 0 || line >= l.LineCount() {
		panic(fmt.Sprintf("canvas: TextLayout.IsLineRightToLeft of line %d, want 0 <= line < LineCount(), %d", line, l.LineCount()))
	}
	// A line has a cluster at least, a hard break's or the text's end, and the
	// clusters lie line by line.
	first := sort.Search(len(l.layout.Clusters), func(cluster int) bool { return l.layout.Clusters[cluster].Line >= line })
	return l.layout.Clusters[first].IsLineRightToLeft
}

// ClusterPosition answers where the grapheme cluster cluster of the run's
// text starts, counted from zero, on its line's baseline: its left edge in
// left-to-right text, its right edge in right-to-left text. One past the
// last cluster answers where the text ends; a hard break's cluster, such as
// a newline's, is where its line ends. A ligature's width is shared evenly
// by the clusters it draws. The spaces a line ends in, which LineWidth leaves
// out, still take their advances, past that width, so the text ends after them
// and a caret moves as each is typed.
func (l TextLayout) ClusterPosition(cluster int) m.Vec2 { return l.layout.ClusterPositions[cluster] }

// ClusterCount answers how many grapheme clusters the run's text has, what a
// reader takes as its characters: a letter with its accents is one, as are a
// carriage return and newline, and an icon, which a combining mark after it
// joins as it would a letter. Its clusters are counted from zero, and every
// query of a cluster takes ClusterCount too, one past the last, for the text's
// end.
func (l TextLayout) ClusterCount() int { return len(l.clusterByteStarts) - 1 }

// ClusterStart answers the byte of the run's text that cluster starts at,
// and the text's length for one past the last. The run's text is its String;
// for a run of Spans, or of markup that parses, it is the spans' texts end
// to end, each icon the three bytes of U+FFFC, the object replacement
// character.
func (l TextLayout) ClusterStart(cluster int) int { return l.clusterByteStarts[cluster] }

// ClusterAt answers the cluster nearest point, in the layout's box: on the
// line point lies on, the first line above the box and the last below it, the
// cluster whose ClusterPosition is nearest point across, a hard break's
// cluster and one past the last among them. That is where a caret goes, such
// as one a press puts, which need not be the cluster point is inside,
// ClusterUnder's. Where clusters of both directions start at one place, it
// answers the one on point's side of it. Past the end of a line, which a
// right-to-left paragraph's has at its left, it answers the line's last place,
// whichever way the text the line ends in reads: its hard break, one past the
// last cluster, or the space it wraps at. A line wrapped within a word or
// between ideographs has no space to stand before, so past its end it answers
// the next line's first cluster, and a selection reaching there takes the
// line's last.
func (l TextLayout) ClusterAt(point m.Vec2) int {
	line := l.findLine(point)
	tolerance := l.em / tolerancesPerEm
	nearest := l.ClusterCount()
	nearestDistance := float32(math.MaxFloat32)
	lastPlace := nearest
	distancePastEnd := float32(math.MaxFloat32)
	for index, cluster := range l.layout.Clusters {
		if cluster.Line != line {
			continue
		}
		lastPlace = index
		right := cluster.Bounds.X + cluster.Bounds.Width
		distancePast := point.X - right
		if cluster.IsLineRightToLeft {
			distancePast = cluster.Bounds.X - point.X
		}
		distancePastEnd = min(distancePastEnd, distancePast)
		start := l.layout.ClusterPositions[index].X
		distance := max(start-point.X, point.X-start)
		isOnItsSide := point.X >= cluster.Bounds.X && point.X < right
		if distance < nearestDistance-tolerance || distance <= nearestDistance+tolerance && isOnItsSide {
			nearest = index
			nearestDistance = distance
		}
		if !cluster.IsWrappedWithoutSpace {
			continue
		}
		// This cluster's other side, across its bounds from where it starts,
		// is the next line's first cluster's.
		lastPlace = index + 1
		end := cluster.Bounds.X + right - start
		if endDistance := max(end-point.X, point.X-end); endDistance < nearestDistance-tolerance {
			nearest = lastPlace
			nearestDistance = endDistance
		}
	}
	if distancePastEnd > tolerance {
		return lastPlace
	}
	return nearest
}

// ClusterUnder answers the cluster point lies on, in the layout's box, such as
// one a double press selects the word of: on the line ClusterAt reads, the
// cluster point is inside, whichever half of it, or past the line's ends the
// one nearest point across. A line whose clusters cover nothing, such as a hard
// break's alone, answers its first, ClusterCount for the text's last.
func (l TextLayout) ClusterUnder(point m.Vec2) int {
	line := l.findLine(point)
	nearest := l.ClusterCount()
	nearestDistance := float32(math.Inf(1))
	for index, cluster := range l.layout.Clusters {
		if cluster.Line != line {
			continue
		}
		// One that covers nothing is farther than any that does.
		distance := float32(math.MaxFloat32)
		if cluster.Bounds.Width > 0 {
			distance = max(cluster.Bounds.X-point.X, point.X-cluster.Bounds.X-cluster.Bounds.Width, 0)
		}
		if distance < nearestDistance {
			nearest = index
			nearestDistance = distance
		}
	}
	return nearest
}

// ClusterLine answers the line cluster lies on, counted from zero.
func (l TextLayout) ClusterLine(cluster int) int { return l.layout.Clusters[cluster].Line }

// IsWordStart answers whether a word starts with cluster. A word is one of
// Unicode's (UAX #29) that starts with a letter or a number, or with a
// connector, such as an underscore, that a letter or a number follows, so
// spaces, other punctuation and icons are of none, and each ideograph is a
// word. A narrow no-break space, which Unicode takes for a connector, is of a
// word only within it, as in 12 345 written with one, never where it starts or
// ends.
func (l TextLayout) IsWordStart(cluster int) bool { return l.layout.Clusters[cluster].IsWordStart }

// IsWordEnd answers whether a word ends where cluster starts, the cluster
// before it the word's last: a word runs from a cluster IsWordStart answers
// true for up to, and not including, the next IsWordEnd does.
func (l TextLayout) IsWordEnd(cluster int) bool { return l.layout.Clusters[cluster].IsWordEnd }

// SelectionRects appends to rects the rectangles covering the clusters from
// from up to, and not including, to, in world units from the box's top left,
// and answers them: each a stretch of one line they cover, its height the
// line's, line by line and each line's left to right, so right-to-left text
// among left-to-right may take several on a line. A hard break covers
// nothing. It panics unless 0 <= from <= to <= ClusterCount(). It allocates
// only when rects has no room for the stretches as it finds them, which where
// directions mix may be more than it answers, since those that meet are joined
// once all are found.
func (l TextLayout) SelectionRects(from, to int, rects []m.Rect) []m.Rect {
	if from < 0 || to < from || to > l.ClusterCount() {
		panic(fmt.Sprintf("canvas: TextLayout.SelectionRects from cluster %d to %d, want 0 <= from <= to <= ClusterCount(), %d", from, to, l.ClusterCount()))
	}
	tolerance := l.em / tolerancesPerEm
	first := len(rects)
	for _, cluster := range l.layout.Clusters[from:to] {
		if cluster.Bounds.Width > 0 {
			rects = appendOrJoinRect(rects, first, cluster.Bounds, tolerance)
		}
	}
	// Where directions mix, clusters in order are not drawn in order, so
	// stretches that meet may have been appended apart: sorted, they are
	// joined in place.
	slices.SortFunc(rects[first:], func(left, right m.Rect) int {
		return cmp.Or(cmp.Compare(left.Y, right.Y), cmp.Compare(left.X, right.X))
	})
	joined := rects[:first]
	for _, rect := range rects[first:] {
		joined = appendOrJoinRect(joined, first, rect, tolerance)
	}
	return joined
}

// findLine answers the line point, in the layout's box, lies on: the first
// above the box, the last below it.
func (l TextLayout) findLine(point m.Vec2) int {
	lineCount := l.LineCount()
	return min(max(int(point.Y*float32(lineCount)/l.layout.Size.Y), 0), lineCount-1)
}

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

// appendOrJoinRect appends rect, a stretch of a line, to rects, and answers
// them: where it meets the last of those from first on, on one line, within
// tolerance, that one is widened over it instead of rect being appended.
func appendOrJoinRect(rects []m.Rect, first int, rect m.Rect, tolerance float32) []m.Rect {
	if len(rects) > first {
		last := &rects[len(rects)-1]
		if last.Y == rect.Y && rect.X <= last.X+last.Width+tolerance && last.X <= rect.X+rect.Width+tolerance {
			right := max(last.X+last.Width, rect.X+rect.Width)
			last.X = min(last.X, rect.X)
			last.Width = right - last.X
			return rects
		}
	}
	return append(rects, rect)
}
