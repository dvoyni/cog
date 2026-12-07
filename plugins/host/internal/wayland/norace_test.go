//go:build !race

package wayland_test

// raceEnabled is true when the test binary is built with -race. Allocation
// counts are not meaningful under the detector, whose runtime allocates on
// its own, so the allocation gates check no count there; a plain go test
// checks them.
const raceEnabled = false
