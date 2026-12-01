//go:build !race

package storefront_test

// raceEnabled is true when the test binary is built with -race. Allocation
// counts are not meaningful under the detector, whose runtime allocates on
// its own, so the allocation gate runs its jobs for the detector to watch and
// checks no count; the counts are checked in a plain go test.
const raceEnabled = false
