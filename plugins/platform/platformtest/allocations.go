package platformtest

import (
	"errors"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// gatedPaths are the paths the allocation gates measure: each gate's name,
// its benchmark's, and the Gate it is.
var gatedPaths = []struct {
	name, benchmark string
	gate            Gate
}{
	{"TheIdlePumpAllocatesNothing", "IdlePump", GateIdlePump},
	{"APumpThroughABurstOfInputAllocatesNothing", "PumpThroughABurstOfInput", GateInputBurst},
}

// allocationGates are the suite's allocation gates: each fails where a pump
// on its path allocates at all, once warm.
var allocationGates = func() []suiteTest {
	var gates []suiteTest
	for _, path := range gatedPaths {
		gates = append(gates, suiteTest{path.name, func(t *testing.T, driver Driver) { gate(t, driver, path.gate) }})
	}
	return gates
}()

// gateWarmPumpCount is how many pumps a gate runs before it measures, for
// the kernel's, platform's, input's and the plugin's storage to grow.
const gateWarmPumpCount = 8

// gateMeasuredPumpCount is how many pumps a gate measures, besides
// AllocsPerRun's own warm-up pump: its count a pump is rounded down, so
// fewer allocations than this over them all, made by the runtime or the
// test framework meanwhile, count none.
const gateMeasuredPumpCount = 100

// burstEventCount is how many events of input's a burst the driver makes
// all of publishes: one for each event made, but the two moves, which input
// coalesces into one.
const burstEventCount = 11

// errStalled is what a gate's cycle answers when its pump took over 5s.
var errStalled = errors.New("a pump did not finish in 5s")

// Benchmark runs a benchmark of each allocation gate's path against the
// plugin driver gives, each a sub-benchmark of b named for the path, which
// reports ns/op and allocs/op a pump. The test package's TestMain calls
// RunMain, and Benchmark fails b otherwise:
//
//	func BenchmarkPlatformSuite(b *testing.B) { platformtest.Benchmark(b, &driver{}) }
func Benchmark(b *testing.B, driver Driver) {
	if mainThreadWork == nil {
		b.Fatal("platformtest: Benchmark called without RunMain: the test package's TestMain calls platformtest.RunMain")
	}
	for _, path := range gatedPaths {
		b.Run(path.benchmark, func(b *testing.B) {
			b.ReportAllocs()
			h, cycle := prepareGate(b, driver, path.gate)
			var err error
			RunOnMainThread(func() {
				for err == nil && b.Loop() {
					_, err = cycle()
				}
			})
			h.finishGate(err)
		})
	}
}

// gate measures how many times a pump on gate's path allocates once warm,
// failing the test unless none, and skips where the driver says the plugin
// cannot yet meet it. Under the race detector, whose runtime allocates on
// its own, it pumps and checks no count. A burst the driver makes part of,
// leaving out what it cannot make, is measured as made: each pump publishes
// as many events of input's as the first did.
func gate(t *testing.T, driver Driver, gate Gate) {
	h, cycle := prepareGate(t, driver, gate)
	var allocations float64
	var err error
	complete := true
	var firstEvents int
	RunOnMainThread(func() {
		measured := func() {
			if err == nil {
				var made bool
				made, err = cycle()
				complete = complete && made
			}
		}
		measured()
		firstEvents = h.readCounted()
		for range gateWarmPumpCount - 1 {
			measured()
		}
		allocations = testing.AllocsPerRun(gateMeasuredPumpCount, measured)
	})
	counted := h.finishGate(err)
	events := burstEvents(gate)
	if !complete {
		t.Logf("the driver cannot make all of the burst: what it made published %d events of input's", firstEvents)
		events = firstEvents
		if events == 0 {
			t.Error("the part of the burst the driver made published no event of input's")
		}
	}
	if want := (gateWarmPumpCount + gateMeasuredPumpCount + 1) * events; counted != want {
		t.Errorf("the pumps published %d events of input's, want %d", counted, want)
	}
	if !raceEnabled && allocations != 0 {
		t.Errorf("a pump allocated %v times once warm, want none", allocations)
	}
}

// burstEvents answers how many events of input's a pump on gate's path
// publishes where the driver makes all of it.
func burstEvents(gate Gate) int {
	if gate == GateInputBurst {
		return burstEventCount
	}
	return 0
}

// prepareGate spawns a harness of driver's plugin, skipping where the
// driver says it cannot yet meet gate, opens a window with a text field
// edited in it, and answers the harness, counting input's events, and
// cycle, which runs a pump on gate's path from the main thread, allocating
// nothing of its own, and answers whether the driver made all of what it
// was asked, and the error a make of the driver's answered, or errStalled.
func prepareGate(tb testing.TB, driver Driver, gate Gate) (h *harness, cycle func() (bool, error)) {
	tb.Helper()
	h = newHarness(tb, driver)
	h.spawn(nil)
	h.call(func() error { return driver.MeetsGate(gate) })
	window := h.openWindow(testWindow)
	h.editTextFields(func(fields input.WriteEditedTextFields) { fields.SetEdited(window, true) })
	h.takeInput()
	h.setCounting(true)
	return h, func() (bool, error) {
		complete := true
		if gate == GateInputBurst {
			var err error
			if complete, err = makeBurst(driver, window); err != nil {
				return false, err
			}
		}
		if !h.pumpHere() {
			return false, errStalled
		}
		return complete, nil
	}
}

// finishGate stops the harness counting, and answers how many events of
// input's it counted, once it has failed the test on errStalled and skipped
// or failed it on another error, as check does.
func (h *harness) finishGate(err error) int {
	h.t.Helper()
	counted := h.setCounting(false)
	if errors.Is(err, errStalled) {
		h.t.Fatal(err)
	}
	h.check(err)
	return counted
}

// setCounting has the recorders count input's events, from none, or record
// them again, and answers how many they counted.
func (h *harness) setCounting(counting bool) int {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	counted := h.inputCounted
	h.counting, h.inputCounted = counting, 0
	return counted
}

// makeBurst makes a burst of what a player does in window between two pumps,
// published as burstEventCount events of input's: Shift held over F2, the
// pointer entering, moving twice, clicking and scrolling, and leaving, and
// text committed. F2 types nothing on any system, where a letter would type
// its character beside the text where the driver's key reaches the system's
// keymap, as on X11 and Wayland. It leaves out each make the driver answers
// Unsupported for, as a phone's touch makes no hover and no wheel, and
// answers whether it left out none, and the first other error a make
// answers.
func makeBurst(driver Driver, window platform.Window) (bool, error) {
	complete := true
	for _, err := range [...]error{
		driver.Key(window, input.KeyLeftShift, input.ModifierShift, true, false),
		driver.Key(window, input.KeyF2, input.ModifierShift, true, false),
		driver.Key(window, input.KeyF2, input.ModifierShift, false, false),
		driver.Key(window, input.KeyLeftShift, 0, false, false),
		driver.Cross(window, true),
		driver.Motion(window, platform.Point{X: 10, Y: 20}, platform.Point{X: 1, Y: 1}),
		driver.Motion(window, platform.Point{X: 12, Y: 23}, platform.Point{X: 2, Y: 3}),
		driver.Button(window, input.KeyMouseLeft, true, platform.Point{X: 12, Y: 23}),
		driver.Button(window, input.KeyMouseLeft, false, platform.Point{X: 12, Y: 23}),
		driver.Wheel(window, platform.Point{Y: 1}, platform.Point{X: 12, Y: 23}),
		driver.Cross(window, false),
		driver.Text(window, "é"),
	} {
		if _, isUnsupported := err.(*unsupported); isUnsupported {
			complete = false
		} else if err != nil {
			return false, err
		}
	}
	return complete, nil
}
