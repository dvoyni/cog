package ui

import "math"

// roundingTolerance is how far from a whole number arithmetic may leave a
// length that still counts as that number.
const roundingTolerance = 0.001

// roundUp makes a length the author set whole, rounding it up.
func roundUp(length float32) float32 {
	return float32(math.Ceil(float64(length) - roundingTolerance))
}

// roundDown makes a length whole, rounding it down.
func roundDown(length float32) float32 {
	return float32(math.Floor(float64(length) + roundingTolerance))
}
