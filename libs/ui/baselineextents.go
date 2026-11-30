package ui

// baselineExtents is how far the children of a line that sit on one baseline
// reach from it, zero where none sits on one.
type baselineExtents struct {
	// ascent is how far above it they reach, descent how far below it, and
	// minimumDescent how far below it they reach at their minimums.
	ascent, descent, minimumDescent float32
	// isShared is whether any sits on it.
	isShared bool
}
