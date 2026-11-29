//go:build !race

package ui_test

// raceEnabled is true when the test binary is built with -race, whose runtime
// allocates on its own, so the allocation gate checks no count there.
const raceEnabled = false
