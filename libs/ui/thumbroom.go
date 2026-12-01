package ui

import "github.com/dvoyni/cog/libs/m"

// thumbRoom is the room a scrollbar's thumb moves in along its axis, in the units of the screen.
type thumbRoom struct {
	// start is where it starts, length how long it is, and thumbLength how long the thumb is.
	start       float32
	length      float32
	thumbLength float32
	// furthest is how far the area scrolls as the thumb goes from its start to its end.
	furthest float32
}

// findThumbOffset answers how far into the room the thumb starts with the area at position, within
// its content.
func (room thumbRoom) findThumbOffset(position float32) float32 {
	return (room.length - room.thumbLength) * (position / room.furthest)
}

// findPosition answers where the area is with the thumb starting at thumbStart, or as near to that as
// it can, and whether the thumb has anywhere to go.
func (room thumbRoom) findPosition(thumbStart float32) (float32, bool) {
	freeLength := room.length - room.thumbLength
	if freeLength <= 0 {
		return 0, false
	}
	return m.Clamp01((thumbStart-room.start)/freeLength) * room.furthest, true
}
