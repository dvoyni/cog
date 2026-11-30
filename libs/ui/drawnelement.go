package ui

import "github.com/dvoyni/cog/libs/m"

// DrawnElement is an element being drawn, as Tree.Draw tells its caller and a Visual
// of it. Its rectangles are in the screen's units. T is the material elements are
// painted by.
type DrawnElement[T any] struct {
	// Box is the element's whole rectangle, which a background covers.
	Box m.Rect
	// ContentBox is Box inside the padding, where a label's text or an image's
	// picture goes.
	ContentBox m.Rect
	// Layer is the one LayOut found the element on, and Clip what it is cut to,
	// where it is, as Tree.Clip says.
	Layer int32
	Clip  m.Maybe[m.Rect]
	// VisualStates are the states the element is in, by which the params it is drawn
	// with were chosen.
	VisualStates VisualStateFlags
}
