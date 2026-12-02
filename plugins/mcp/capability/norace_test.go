//go:build !race

package capability_test

// raceEnabled is true when the test binary is built with -race. Allocation
// counts are not meaningful under the detector, whose runtime allocates on
// its own, so the allocation gate runs for the detector to watch and checks
// no count; the count is checked in a plain go test.
const raceEnabled = false
