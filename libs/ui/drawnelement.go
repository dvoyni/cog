package ui

import "github.com/dvoyni/cog/libs/m"

// DrawnElement is an element being drawn, as Tree.Draw tells its caller and a Visual
// of it. Its rectangles are in the screen's units. M is what visuals measure with, and
// T the material elements are painted by.
type DrawnElement[M, T any] struct {
	// Box is the element's whole rectangle, which a background covers.
	Box m.Rect
	// ContentBox is Box inside the padding, where a label's text or an image's
	// picture goes. In an element that scrolls it is as large as the content, and moved as
	// far as that is.
	ContentBox m.Rect
	// Layer is the one LayOut found the element on, and Clip what it is cut to,
	// where it is, as Tree.Clip says.
	Layer int32
	Clip  m.Maybe[m.Rect]
	// ContentClip is what cuts what is drawn in ContentBox, beside Clip, in an element that
	// has more content than shows: Box, which what is drawn on Box itself needs no cutting
	// to. It is for the visual to cut by, and has an area.
	ContentClip m.Maybe[m.Rect]
	// VisualStates are the states the element is in, by which the params it is drawn
	// with were chosen.
	VisualStates VisualStateFlags
	// Measurer is what Tree.Draw was given to measure with, valid until it returns.
	Measurer M
	// MeasuredWidth is the width HeightForWidth and Baseline were told, or would have
	// been: ContentBox's, up to a thousandth of a pixel over it. What wraps draws at
	// it, so that the lines drawn are those measured. In an element that scrolls along X
	// it is the visual's own width, or, where that is wider, what shows of ContentBox,
	// whatever more the children make of it.
	MeasuredWidth float32
	// Material is what pictures and fills are painted by, and TextMaterial text: each
	// the one Element.Material or Element.TextMaterial set on the element, or else on
	// the nearest around it, the zero T where none did.
	Material     T
	TextMaterial T
	// DrawOrder is where the element comes among all those LayOut reached in the order
	// they are drawn, as Tree.DrawOrder answers and Inspect writes down.
	DrawOrder int
}

// makePart answers element as a part of it, over box alone, is drawn.
func (element DrawnElement[M, T]) makePart(box m.Rect) DrawnElement[M, T] {
	element.Box = box
	element.ContentBox = box
	element.MeasuredWidth = box.Width
	return element
}
