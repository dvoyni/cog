package platformtest

import "testing"

// Run runs every test of the suite against the plugin driver gives, each a
// subtest of t named for what it checks, one at a time, each in a kernel of
// its own: the window tests, the input tests and the allocation gates. A
// test a StagedDriver says is unbuilt skips, saying why. The test package's
// TestMain calls RunMain, and Run fails t otherwise.
func Run(t *testing.T, driver Driver) {
	if mainThreadWork == nil {
		t.Fatal("platformtest: Run called without RunMain: the test package's TestMain calls platformtest.RunMain")
	}
	for _, tests := range [][]suiteTest{windowTests, inputTests, allocationGates} {
		for _, test := range tests {
			t.Run(test.name, func(t *testing.T) {
				skipUnbuilt(t, driver, test.name)
				test.run(t, driver)
			})
		}
	}
}

// suiteTest is one test of the suite: its name, and run, which runs it
// against driver's plugin.
type suiteTest struct {
	name string
	run  func(t *testing.T, driver Driver)
}

// StagedDriver is a Driver whose plugin is built in stages, a system's
// behaviours one after another: it tells the tests of the suite whose
// behaviours the plugin has yet to build, which would fail before they call
// a method of the driver's that could answer Unsupported, as a test of a
// window's resize does.
type StagedDriver interface {
	Driver
	// Unbuilt answers why the test of the suite named test, as Run names its
	// subtest, is skipped where the plugin has yet to build what it checks
	// on this system, saying what builds it, and "" otherwise.
	Unbuilt(test string) string
}

// skipUnbuilt skips the test named name where driver is a StagedDriver
// saying it is unbuilt.
func skipUnbuilt(t *testing.T, driver Driver, name string) {
	if staged, ok := driver.(StagedDriver); ok {
		if reason := staged.Unbuilt(name); reason != "" {
			t.Skipf("the plugin has yet to build what the test checks: %s", reason)
		}
	}
}
