package ui

import (
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// scrollGlide is a scroll area's easing to where it is headed along an axis, or its coast.
type scrollGlide[I comparable] struct {
	id   I
	axis axis
	// destination is where it ends, in the units of the area's screen, past an end of the
	// content for a coast that is to stop there, and timeLeft how long until it does.
	destination float32
	timeLeft    time.Duration
	// isPlayers is whether the player set it off, not the game.
	isPlayers bool
	// isCoast is whether it is a coast.
	isCoast bool
}

// step answers where the glide, not yet at its end, gets to from position in timePassed. It
// slows down evenly: what is left of its way goes by the square of what is left of its time.
func (glide *scrollGlide[I]) step(position float32, timePassed time.Duration) float32 {
	timeLeft := max(glide.timeLeft-timePassed, 0)
	share := float32(timeLeft) / float32(glide.timeLeft)
	glide.timeLeft = timeLeft
	return m.Lerp(glide.destination, position, share*share)
}
