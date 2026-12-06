package platformtest

import "testing"

// Run runs every test of the suite against the plugin driver gives, each a
// subtest of t named for what it checks, one at a time, each in a kernel of
// its own: the window tests, the input tests and the allocation gates. The test package's TestMain calls RunMain, and Run fails t
// otherwise.
func Run(t *testing.T, driver Driver) {
	if mainThreadWork == nil {
		t.Fatal("platformtest: Run called without RunMain: the test package's TestMain calls platformtest.RunMain")
	}
	for _, tests := range [][]suiteTest{windowTests, inputTests, allocationGates} {
		for _, test := range tests {
			t.Run(test.name, func(t *testing.T) { test.run(t, driver) })
		}
	}
}

// suiteTest is one test of the suite: its name, and run, which runs it
// against driver's plugin.
type suiteTest struct {
	name string
	run  func(t *testing.T, driver Driver)
}
