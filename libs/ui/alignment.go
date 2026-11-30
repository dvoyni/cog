package ui

import "fmt"

// Alignment is where children sit in the room their parent has to spare along an
// axis, and how that room is spread among them. A parent sets it on each axis
// with ChildrenAlignmentX and ChildrenAlignmentY, and a child's AlignX and
// AlignY override it across the parent's main axis. A parent with no main axis,
// as an overlay and a grid have none, aligns along both axes as across one, a
// grid each child in its cell. So does the screen for its roots, and every
// parent for a child that ignores layout. An edge or a pivot that places an
// element along an axis does so instead.
//
// What has no room to spare lies at the start. An element that ignores layout is
// the exception: it is centred or put at the end of its parent even where it is
// the larger of the two.
type Alignment uint8

const (
	// AlignStart puts children at the left or the top. It is the default.
	AlignStart Alignment = iota
	// AlignCenter puts them in the middle, the room before them rounded down.
	AlignCenter
	// AlignEnd puts them at the right or the bottom.
	AlignEnd
	// AlignStretch fills the room. Along the main axis it gives each child with
	// no size set there a stretch weight of 1, unless the child has one of its
	// own, so they split the spare room equally. Across it, a child fills the
	// room, unless its author set its size there. What a size or a maximum
	// keeps from filling lies at the start.
	AlignStretch
	// AlignSpaceBetween puts the spare room between the children of a line, the
	// first at its start and the last at its end. Across the main axis it is
	// AlignStretch.
	AlignSpaceBetween
	// AlignSpaceAround puts equal room around each child of a line, so half as
	// much lies before the first and after the last as between two. Across the
	// main axis it is AlignCenter.
	AlignSpaceAround
	// AlignBaseline sits a horizontal's children on one baseline along Y, and
	// centres a child that has none. A child's baseline is its visual's, or else
	// a vertical's first child's, taken to lie at its top, or a horizontal's
	// own: the one its children share, and where none sits on one, its first
	// child's. The horizontal grows to hold those that sit on it, and they shrink
	// into what room it has below their tops. A child StretchY makes fill it does
	// not sit on it, nor does one whose height is HeightRel's share, which is
	// centred. A child that ignores layout neither sits on it nor gives one.
	// Elsewhere it is AlignCenter. A wrapping horizontal has a baseline in each
	// line, and its own is the first line's.
	AlignBaseline

	// AlignTop, AlignMiddle and AlignBottom are the names for the Y axis.
	AlignTop    = AlignStart
	AlignMiddle = AlignCenter
	AlignBottom = AlignEnd

	// AlignLeft and AlignRight are the names for the X axis.
	AlignLeft  = AlignStart
	AlignRight = AlignEnd
)

// describe answers the name of the alignment's constant.
func (alignment Alignment) describe() string {
	return [...]string{
		AlignStart:        "AlignStart",
		AlignCenter:       "AlignCenter",
		AlignEnd:          "AlignEnd",
		AlignStretch:      "AlignStretch",
		AlignSpaceBetween: "AlignSpaceBetween",
		AlignSpaceAround:  "AlignSpaceAround",
		AlignBaseline:     "AlignBaseline",
	}[alignment]
}

// requireKnown panics for a value that is none of the constants.
func (alignment Alignment) requireKnown() {
	if alignment > AlignBaseline {
		panic(fmt.Sprintf("ui: alignment %d is none of the Alignment constants", alignment))
	}
}

// spreadRoom answers, for childCount children of a line with freeRoom to spare
// along it, the room before the first and what is put between one child and the
// next, beside their gap. An element lies across as a line of one does, its
// freeRoom below zero where it ignores layout and is larger than its room.
func (alignment Alignment) spreadRoom(
	freeRoom float32, childCount int,
) (leadingRoom, roomBetween float64) {
	room := float64(freeRoom)
	switch alignment {
	case AlignCenter, AlignBaseline:
		return room / 2, 0
	case AlignEnd:
		return room, 0
	case AlignSpaceBetween:
		if childCount > 1 {
			return 0, room / float64(childCount-1)
		}
	case AlignSpaceAround:
		roomBetween = room / float64(childCount)
		return roomBetween / 2, roomBetween
	}
	return 0, 0
}
