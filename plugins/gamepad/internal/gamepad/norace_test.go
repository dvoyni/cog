// Added for cog: this file is not the vendored code's.

//go:build !race

package gamepad_test

// raceEnabled is true when the test binary is built with -race. Allocation
// counts are not meaningful under the detector, whose runtime allocates on
// its own, so a test that counts allocations leaves its count unchecked under
// it; the counts are checked in a plain go test.
const raceEnabled = false
