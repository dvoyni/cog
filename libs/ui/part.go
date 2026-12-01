package ui

// Part is a part of one of the library's own widgets, which is a target beside the element it is
// a part of, under that element's ID.
type Part uint8

const (
	// PartNone is the element itself, and no part of it.
	PartNone Part = iota
	// PartScrollbarXTrack and PartScrollbarXThumb are those of the scrollbar ScrollbarX gives a
	// scroll area, and PartScrollbarYTrack and PartScrollbarYThumb those of ScrollbarY's.
	PartScrollbarXTrack
	PartScrollbarXThumb
	PartScrollbarYTrack
	PartScrollbarYThumb
)

// The parts of a scrollbar, indexed by the axis it scrolls along.
var (
	trackParts = [2]Part{axisX: PartScrollbarXTrack, axisY: PartScrollbarYTrack}
	thumbParts = [2]Part{axisX: PartScrollbarXThumb, axisY: PartScrollbarYThumb}
)

// isThumb is whether the part is a scrollbar's thumb.
func (part Part) isThumb() bool { return part == PartScrollbarXThumb || part == PartScrollbarYThumb }

// isTrack is whether the part is a scrollbar's track.
func (part Part) isTrack() bool { return part == PartScrollbarXTrack || part == PartScrollbarYTrack }

// axis answers the axis along which the scrollbar that the part, which is none of PartNone, is of
// scrolls.
func (part Part) axis() axis {
	if part == PartScrollbarXTrack || part == PartScrollbarXThumb {
		return axisX
	}
	return axisY
}

// describe answers the name of a part, as an inspection writes it.
func (part Part) describe() string {
	return [...]string{
		PartNone:            "",
		PartScrollbarXTrack: "scrollbar x track",
		PartScrollbarXThumb: "scrollbar x thumb",
		PartScrollbarYTrack: "scrollbar y track",
		PartScrollbarYThumb: "scrollbar y thumb",
	}[part]
}
