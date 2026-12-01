package ui

import (
	"fmt"
	"strings"

	"github.com/dvoyni/cog/libs/m"
)

// InspectedSizes are the sizes the passes of layout found for an element, each of its
// whole box unless said otherwise.
type InspectedSizes struct {
	// VisualSize and VisualMinimumSize are the sizes its visual asked for, of the
	// content box and not rounded, zero where there is no visual or it was not asked.
	// Where its height depends on its width, the least is the height it asked for at
	// the width it got, which replaces the other.
	VisualSize        m.Vec2
	VisualMinimumSize m.Vec2
	// TextSize is the size a text field's text asked for, not rounded, of which the field takes
	// the height, zero for any other element. Of one that is Multiline it has no width, as the text
	// wraps at the one the field got.
	TextSize m.Vec2
	// MaskedCharacterCount is how many characters Mask hides of a text field's text.
	MaskedCharacterCount int
	// ContentSize is the size its visual, its text and its children ask for with its padding,
	// whatever was set on it, and ContentMinimumSize the least they let it be.
	ContentSize        m.Vec2
	ContentMinimumSize m.Vec2
	// UnlimitedSize is the size set on it, or else its ratio's or its content's, before
	// a minimum or a maximum held it. ExactSize is that held within them, which its
	// parent was sized with, and MinimumSize the least it sized its parent with.
	UnlimitedSize m.Vec2
	ExactSize     m.Vec2
	MinimumSize   m.Vec2
	// ContainingWidth and ContainingHeight are the lengths it takes shares of, where
	// they were known before layout, so that its shares counted while its parent was
	// sized. HeightBeforeWidths is the height it was to have, where that was known
	// before any width.
	ContainingWidth    m.Maybe[float32]
	ContainingHeight   m.Maybe[float32]
	HeightBeforeWidths m.Maybe[float32]
	// Baseline is how far below its top its first baseline lies, where a horizontal
	// asked for it and it has one.
	Baseline m.Maybe[float32]
	// StartsNewLine is whether it begins a line of its parent's after the first.
	StartsNewLine bool
	// ColumnCount and RowCount are a grid's columns and rows, zero for any other
	// element, and Cell the cell it has in its parent's, where that is a grid.
	ColumnCount int
	RowCount    int
	Cell        m.Maybe[m.Rect]
}

// inspectedSizesFromDeclaredElement answers the sizes the last layout, which reached declared, found
// for it.
func inspectedSizesFromDeclaredElement[I comparable, M, D, T any](declared *declaredElement[I, M, D, T]) InspectedSizes {
	tree := declared.tree
	pixelsPerUnit := tree.scale.pixelsPerUnit
	scaleSize := func(size [2]float32) m.Vec2 {
		return m.Vec2{X: size[axisX] / pixelsPerUnit, Y: size[axisY] / pixelsPerUnit}
	}
	scaleLength := func(found m.Maybe[float32]) m.Maybe[float32] {
		if length, ok := found.Get(); ok {
			return m.Some(length / pixelsPerUnit)
		}
		return found
	}
	sizes := InspectedSizes{
		VisualSize:         m.Vec2{X: declared.visualSize[axisX], Y: declared.visualSize[axisY]},
		VisualMinimumSize:  m.Vec2{X: declared.visualMinimumSize[axisX], Y: declared.visualMinimumSize[axisY]},
		ContentSize:        scaleSize(declared.contentSize),
		ContentMinimumSize: scaleSize(declared.contentMinimumSize),
		UnlimitedSize:      scaleSize(declared.unlimitedSize),
		ExactSize:          scaleSize(declared.exactSize),
		MinimumSize:        scaleSize(declared.minimumSize),
		ContainingWidth:    scaleLength(declared.containingSize[axisX]),
		ContainingHeight:   scaleLength(declared.containingSize[axisY]),
		HeightBeforeWidths: scaleLength(declared.heightBeforeWidths),
		StartsNewLine:      declared.startsNewLine,
	}
	if declared.textField != nil {
		sizes.TextSize = declared.textField.textSize
		if mask := declared.textField.textMask; mask != nil {
			sizes.MaskedCharacterCount = len(mask.characterStarts) - 1
		}
	}
	if declared.baselineFound {
		sizes.Baseline = scaleLength(declared.baseline)
	}
	if declared.layout == LayoutGrid {
		sizes.ColumnCount = declared.gridShape.stripCount[axisX]
		sizes.RowCount = declared.gridShape.stripCount[axisY]
	}
	if parent := declared.parent; parent != nil && parent.layout == LayoutGrid && !declared.ignoresLayout {
		contentBox := parent.scrolledContentBox()
		sizes.Cell = m.Some(tree.scaleToUnits(m.Rect{
			X:      contentBox.X + declared.cellOffset[axisX],
			Y:      contentBox.Y + declared.cellOffset[axisY],
			Width:  declared.cellSize[axisX],
			Height: declared.cellSize[axisY],
		}))
	}
	return sizes
}

// String writes the sizes as text, on one line, without those that are zero or absent
// but for the content's and the exact ones.
func (sizes InspectedSizes) String() string {
	var text strings.Builder
	if sizes.VisualSize != (m.Vec2{}) || sizes.VisualMinimumSize != (m.Vec2{}) {
		fmt.Fprintf(&text, "visual %s, least %s; ", describeSize(sizes.VisualSize), describeSize(sizes.VisualMinimumSize))
	}
	if sizes.TextSize != (m.Vec2{}) {
		fmt.Fprintf(&text, "text %s; ", describeSize(sizes.TextSize))
	}
	if sizes.MaskedCharacterCount > 0 {
		fmt.Fprintf(&text, "%d characters masked; ", sizes.MaskedCharacterCount)
	}
	fmt.Fprintf(&text, "content %s, least %s", describeSize(sizes.ContentSize), describeSize(sizes.ContentMinimumSize))
	fmt.Fprintf(&text, "; exact %s, least %s", describeSize(sizes.ExactSize), describeSize(sizes.MinimumSize))
	if sizes.UnlimitedSize != sizes.ExactSize {
		fmt.Fprintf(&text, ", %s before its limits", describeSize(sizes.UnlimitedSize))
	}
	for _, length := range []struct {
		name  string
		found m.Maybe[float32]
	}{
		{"height before widths", sizes.HeightBeforeWidths},
		{"containing width", sizes.ContainingWidth},
		{"containing height", sizes.ContainingHeight},
		{"baseline", sizes.Baseline},
	} {
		if found, ok := length.found.Get(); ok {
			fmt.Fprintf(&text, "; %s %g", length.name, found)
		}
	}
	if sizes.StartsNewLine {
		text.WriteString("; starts a line")
	}
	if sizes.ColumnCount > 0 {
		fmt.Fprintf(&text, "; columns %d, rows %d", sizes.ColumnCount, sizes.RowCount)
	}
	if cell, ok := sizes.Cell.Get(); ok {
		fmt.Fprintf(&text, "; cell %s", describeRect(cell))
	}
	return text.String()
}
