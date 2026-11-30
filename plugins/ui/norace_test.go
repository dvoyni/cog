//go:build !race

package ui_test

// raceEnabled is whether the test binary is built with -race, under which the
// runtime allocates on its own, so the allocation gate checks no count there.
const raceEnabled = false
