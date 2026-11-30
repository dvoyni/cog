package ui

import "fmt"

// CursorShape is what the pointer looks like over an element, which Element.Cursor sets
// and Interface.SettleVisualStates answers.
type CursorShape uint8

const (
	// CursorShapeDefault is the arrow.
	CursorShapeDefault CursorShape = iota
	// CursorShapePointer is the hand over something clickable.
	CursorShapePointer
	// CursorShapeText is the I-beam over text.
	CursorShapeText
	// CursorShapeCrosshair is the fine cross for picking a point.
	CursorShapeCrosshair
	// CursorShapeMove is the four arrows over something movable.
	CursorShapeMove
	// CursorShapeResizeNorthSouth and the three after it are the two arrows over
	// something that is resized their way.
	CursorShapeResizeNorthSouth
	CursorShapeResizeEastWest
	CursorShapeResizeNorthwestSoutheast
	CursorShapeResizeNortheastSouthwest
	// CursorShapeNotAllowed is the sign over something that takes nothing.
	CursorShapeNotAllowed
	// CursorShapeWait is the sign that what is under it is busy.
	CursorShapeWait
)

// WindowCursorShape is the shape the elements give a window's pointer. W is what the caller
// names a window by.
type WindowCursorShape[W comparable] struct {
	Window W
	Shape  CursorShape
}

// describe answers the name of the shape's constant.
func (shape CursorShape) describe() string {
	return [...]string{
		CursorShapeDefault:                  "CursorShapeDefault",
		CursorShapePointer:                  "CursorShapePointer",
		CursorShapeText:                     "CursorShapeText",
		CursorShapeCrosshair:                "CursorShapeCrosshair",
		CursorShapeMove:                     "CursorShapeMove",
		CursorShapeResizeNorthSouth:         "CursorShapeResizeNorthSouth",
		CursorShapeResizeEastWest:           "CursorShapeResizeEastWest",
		CursorShapeResizeNorthwestSoutheast: "CursorShapeResizeNorthwestSoutheast",
		CursorShapeResizeNortheastSouthwest: "CursorShapeResizeNortheastSouthwest",
		CursorShapeNotAllowed:               "CursorShapeNotAllowed",
		CursorShapeWait:                     "CursorShapeWait",
	}[shape]
}

// requireKnown panics for a value that is none of the constants.
func (shape CursorShape) requireKnown() {
	if shape > CursorShapeWait {
		panic(fmt.Sprintf("ui: cursor shape %d is none of the CursorShape constants", shape))
	}
}
