package rendertest

import (
	"errors"
	"maps"
	"os"
	"runtime"
	"slices"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/gfx/recording"
	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// FrameInterval is the clock time Step advances by, to one beat of the render
// track: what each beat's Delta stands for.
const FrameInterval = time.Second / 60

// workerCount is how many workers the harness's kernel runs.
const workerCount = 2

// Timeout is how long the harness waits for the kernel before failing the
// test, and how long a test built on it waits for what its frames deliver:
// 5 seconds, ten times as long under the race detector, which slows the
// kernel's jobs and the software adapter's rasterizing as much.
const Timeout = 5 * time.Second * raceSlowdown

// Harness runs render in a real kernel on a fake GPU, for render's tests and
// those of the plugins that draw with it. Spawn spawns, through a
// kernel.Supervisor, platform on platform/headless's windows and on-screen
// keyboard, metronome with a render track, and any AddTrack declared, on a
// metronome.ManualClock, gfx on its recording adapter, the gfx/recording
// plugin, render, and the test's own plugins after render; Step draws one
// beat. The fake GPU is a frame behind: it finishes the work submitted in one
// beat when the next Step begins, so a frame's GPULatency reads FrameInterval
// and a readback lands a beat after its submit. A test's shaders are real
// WGSL, which the harness preprocesses through libs/wgsl/preprocessor and the
// recording adapter reflects through libs/wgsl/reflection, as wgpunative does.
//
// It is strict: the test fails on every error the kernel logged, checked after
// each Step and when the test ends, unless it is a render.Report of a kind the
// test named with ExpectReport, or an error a match given ExpectError answers
// true of.
type Harness struct {
	t          testing.TB
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	clock      *metronome.ManualClock
	// tracks are what Spawn declares on metronome: the render track, then
	// those AddTrack added.
	tracks []metronome.Track
	// instance is the recording plugin's, nil until the spawn's Init hands
	// it over, and on the software adapter; instanceUses are what useInstance
	// was given before then, each run on it once handed over.
	instance     *recording.Instance
	instanceUses []func(instance *recording.Instance)
	// windows and keyboard are the headless plugin's, which it hands the
	// harness as Spawn spawns it; nil on the software adapter.
	windows  *headless.Windows
	keyboard *headless.OnScreenKeyboard
	// tickMainThread is the supervisor's TickMainThread, made a func once,
	// so a tick allocates nothing.
	tickMainThread func()
	// advanceRequests is what Step sends on for advanceClock to advance the
	// clock by FrameInterval, and checkAdvanced takes what advanceClock
	// sends once it has, so a Step allocates nothing.
	advanceRequests chan struct{}
	checkAdvanced   func() bool
	// recordingDisabled is set by RecordNothing, for takeInstance to have
	// gfx's recording adapter keep no call, and Step read no frames back.
	recordingDisabled bool
	// recovered is signalled once each device recovery's
	// render.RecoveredEvent handlers have run, which LoseDevice waits for.
	recovered *kernel.Signal
	// timestampsEnabled is set by EnableTimestamps, for Spawn to have gfx
	// require them and takeInstance give them to the recording instance.
	timestampsEnabled bool
	// softwareAdapter is set by UseSoftwareAdapter, for Spawn to list
	// host and wgpunative, on wgpu-native's software adapter, in
	// place of the recording plugin and the headless windows.
	softwareAdapter bool
	// mainThread is RunMain's, which UseSoftwareAdapter takes for the
	// harness to run the kernel's main thread on the process's; nil without
	// RunMain, or on the recording adapter, where the test's goroutine runs
	// it.
	mainThread chan func()
	// expectedReports are the kinds ExpectReport named; only the test's
	// goroutine reads and writes them.
	expectedReports []render.ReportKind
	// errorMatches are the matches ExpectError was given; only the test's
	// goroutine reads and writes them.
	errorMatches []func(error) bool
	// opened is the window OpenWindow's open job opened, and surfaceMade the
	// job making its surface, each set by the jobs OpenWindow waits for.
	opened      platform.Window
	surfaceMade kernel.JobHandle
	// submittedIndex is the newest submission the GPU was given, and
	// finishedIndex the newest it has finished: what was submitted when the
	// last Step began.
	submittedIndex atomic.Uint64
	finishedIndex  atomic.Uint64
	// frameNotes are what each Step saw of the frames it drew, by the index
	// of each frame recorded; only the test's goroutine reads and writes
	// them.
	frameNotes []frameNote
	// mutex guards logged, the errors logged and not yet checked; reports,
	// every render.Report logged; beat, the beat of the last FrameEvent
	// published; and answeredBindings, the bindings each module's
	// reflection answered, for Frames to name a bind group's parameters.
	mutex            sync.Mutex
	logged           []error
	reports          []render.Report
	beat             metronome.Beat
	answeredBindings map[gfx.ShaderModule][]gfx.ShaderBinding
}

// NewHarness answers a harness whose kernel is not yet spawned. When the test
// ends, it terminates the supervisor, waits for every kernel to be
// destroyed, and checks the errors logged.
func NewHarness(t testing.TB) *Harness {
	t.Helper()
	h := &Harness{
		t:                t,
		clock:            metronome.NewManualClock(),
		tracks:           []metronome.Track{metronome.NewTrack[gfx.RenderEvent]("render", metronome.Variable())},
		recovered:        kernel.NewSignal(),
		answeredBindings: map[gfx.ShaderModule][]gfx.ShaderBinding{},
	}
	h.supervisor = kernel.NewSupervisor(logHandler{harness: h})
	h.tickMainThread = h.supervisor.TickMainThread
	h.advanceRequests = make(chan struct{})
	advances := make(chan struct{}, 1)
	h.checkAdvanced = makeReceiveCheck(advances)
	go h.advanceClock(advances)
	t.Cleanup(h.checkLogged)
	t.Cleanup(h.quit)
	return h
}

// Spawn spawns platform, metronome with a variable track named render and
// those AddTrack added, gfx, platform/headless and the gfx/recording plugin
// but on the software adapter, render with config, the harness's own plugin,
// and plugins, in that order, so the test's plugins are listed after render.
// It fails the test when the spawn fails.
func (h *Harness) Spawn(config *render.Config, plugins ...kernel.Plugin) {
	h.t.Helper()
	configs := map[kernel.PluginName]any{
		render.PluginName:    config,
		metronome.PluginName: &metronome.Config{Clock: h.clock, Tracks: h.tracks},
		recording.PluginName: &recording.Config{TakeInstance: h.takeInstance},
		headless.PluginName: &headless.Config{
			TakeWindows:          func(windows *headless.Windows) { h.windows = windows },
			TakeOnScreenKeyboard: func(keyboard *headless.OnScreenKeyboard) { h.keyboard = keyboard },
		},
	}
	// Metal has no software adapter, so on macOS the harness draws on
	// Metal's own.
	gfxConfig := &gfx.Config{ForceFallbackAdapter: h.softwareAdapter && runtime.GOOS != "darwin"}
	if h.timestampsEnabled {
		gfxConfig.RequiredFeatures = gfx.FeatureFlagTimestampQuery
	}
	configs[gfx.PluginName] = gfxConfig
	renderStack := []kernel.Plugin{platform.NewPlugin(), metronome.NewPlugin(), gfx.NewPlugin()}
	if h.softwareAdapter {
		if h.mainThread == nil {
			// host makes every window call on the kernel's main
			// thread: its start and stop, in Spawn and the quit, and the
			// pinned jobs, which the harness ticks, each on this goroutine
			// without RunMain.
			runtime.LockOSThread()
		}
		renderStack = append(renderStack, input.NewPlugin(), host.NewPlugin(), wgpunative.NewPlugin())
	} else {
		renderStack = append(renderStack, headless.NewPlugin(), recording.NewPlugin())
	}
	renderStack = append(renderStack, render.NewPlugin(), harnessPlugin{harness: h})
	var id kernel.KernelID
	var err error
	h.runOnMainThread(func() {
		id, err = h.supervisor.Spawn(configs, workerCount, append(renderStack, plugins...)...)
	})
	if err != nil {
		h.t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
}

// Step draws one beat: it has the GPU finish the work submitted so far,
// advances the clock by FrameInterval, and returns once the beat has
// finished, its frame presented and every job of its publication done. It
// notes the beat and the reports of the frame it drew, for Frames, and then
// checks the errors logged.
func (h *Harness) Step() {
	h.t.Helper()
	h.finishedIndex.Store(h.submittedIndex.Load())
	h.mutex.Lock()
	firstReport := len(h.reports)
	h.mutex.Unlock()
	h.advanceRequests <- struct{}{}
	h.tickUntil("the beat", h.checkAdvanced)
	h.mutex.Lock()
	note := frameNote{beat: h.beat, reports: slices.Clone(h.reports[firstReport:])}
	h.mutex.Unlock()
	if !h.softwareAdapter && !h.recordingDisabled {
		for range len(h.instance.Recording().Frames()) - len(h.frameNotes) {
			h.frameNotes = append(h.frameNotes, note)
		}
	}
	h.checkLogged()
}

// AddTrack has Spawn declare track on metronome beside the render track, for
// the test's plugins to run on its event too, such as an update beat. The
// render track is named render, so track takes another name:
//
//	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)))
//
// A fixed-step track beats at each of its deadlines a Step reaches, each beat
// finished before the frame is drawn: one whose step is FrameInterval, as
// FixedStep(60) gives, beats once in each Step. A variable track beats at most
// once in each Step, with the render track, in no order with the frame. It is
// called before Spawn, and fails the test after.
func (h *Harness) AddTrack(track metronome.Track) {
	h.t.Helper()
	if h.kernel != nil {
		h.t.Fatal("rendertest: adding a track after Spawn")
	}
	h.tracks = append(h.tracks, track)
}

// OpenWindow opens a headless window of size and pumps, and returns once gfx
// has made its surface, so the next Step acquires its framebuffer.
func (h *Harness) OpenWindow(size platform.Size) platform.Window {
	h.t.Helper()
	_, out := h.kernel.Publish(openWindowEvent{size: size})
	h.wait("the window's open", out)
	h.wait("the window's surface", h.surfaceMade)
	return h.opened
}

// SetFocused gives window the focus, taking it from the window that had it, or takes it
// away, leaving none focused, as the next pump reports. A window opened has the focus.
// It fails the test on the software adapter, whose windows are the system's.
func (h *Harness) SetFocused(window platform.Window, focused bool) {
	h.t.Helper()
	if h.softwareAdapter {
		h.t.Fatal("rendertest: setting the focus of a window that is not headless")
	}
	h.windows.SetFocused(window, focused)
}

// Windows answers platform/headless's windows, for a test to resize one, give
// it a safe area or move it to another monitor. It is called after Spawn, and
// fails the test before it or on the software adapter, whose windows are the
// system's.
func (h *Harness) Windows() *headless.Windows {
	h.t.Helper()
	switch {
	case h.kernel == nil:
		h.t.Fatal("rendertest: reaching the headless windows before Spawn")
	case h.softwareAdapter:
		h.t.Fatal("rendertest: reaching the headless windows on the software adapter")
	}
	return h.windows
}

// OnScreenKeyboard answers platform/headless's on-screen keyboard, which
// every kernel the harness spawns binds but on the software adapter: it always
// opens, and a test reads the field it is shown beside and sets the area it
// covers. It is called after Spawn, and fails the test before it or on the
// software adapter, which binds none.
func (h *Harness) OnScreenKeyboard() *headless.OnScreenKeyboard {
	h.t.Helper()
	switch {
	case h.kernel == nil:
		h.t.Fatal("rendertest: reaching the headless on-screen keyboard before Spawn")
	case h.softwareAdapter:
		h.t.Fatal("rendertest: reaching the headless on-screen keyboard on the software adapter")
	}
	return h.keyboard
}

// EnableTimestamps gives the fake GPU timestamp queries, so a test turns
// render's pass timings on: gfx requires FeatureFlagTimestampQuery, and
// gfx's recording adapter writes each pass's timestamps a nanosecond apart
// for each command the pass records, its beginning among them. It is called
// before Spawn, and fails the test after, or on the software adapter.
func (h *Harness) EnableTimestamps() {
	h.t.Helper()
	switch {
	case h.kernel != nil:
		h.t.Fatal("rendertest: enabling timestamps after Spawn")
	case h.softwareAdapter:
		h.t.Fatal("rendertest: enabling the fake GPU's timestamps on the software adapter")
	}
	h.timestampsEnabled = true
}

// UseSoftwareAdapter has Spawn run render on wgpu-native's software adapter,
// real rendering on the CPU, in place of gfx's recording adapter, for pixel
// tests: it lists input, host and wgpunative after gfx, with gfx's
// ForceFallbackAdapter, in place of platform/headless and the gfx/recording
// plugin, whose windows host's window system replaces and whose instance
// wgpunative's replaces. macOS has no software adapter, Metal having none, so there
// render runs on Metal's own. A test draws into textures and reads them back
// through render's readback; nothing is recorded, so Frames answers no frame.
//
// host makes every window call on the kernel's main thread. When
// the test binary's TestMain calls RunMain, that is the process's main
// thread, which runs the harness's Spawn, each tick and its quit. Without
// it, it is the test's goroutine, which Spawn locks to its OS thread until
// the harness quits, which serves on Windows and Linux.
//
// It is called before Spawn, and fails the test after, or with timestamps
// enabled. It skips the test under -short; on macOS without RunMain, where
// AppKit must be called on the process's main thread; and on Linux with no
// display.
func (h *Harness) UseSoftwareAdapter() {
	h.t.Helper()
	switch {
	case testing.Short():
		h.t.Skip("rendertest: a test on the software adapter is skipped under -short")
	case runtime.GOOS == "darwin" && mainThreadWork == nil:
		h.t.Skip("rendertest: AppKit must be called on the process's main thread on macOS: call rendertest.RunMain from TestMain")
	case runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "":
		h.t.Skip("rendertest: no display for host")
	case h.kernel != nil:
		h.t.Fatal("rendertest: choosing the software adapter after Spawn")
	case h.timestampsEnabled:
		h.t.Fatal("rendertest: choosing the software adapter with the fake GPU's timestamps enabled")
	}
	h.softwareAdapter = true
	h.mainThread = mainThreadWork
}

// RecordNothing has gfx's recording adapter keep no call, each still
// answered and checked as it would be, for a test counting what a frame
// allocates, such as a plugin's allocation gate, without the commands the
// adapter would keep: Frames then answers no frame. It is called before
// Spawn, and fails the test after.
func (h *Harness) RecordNothing() {
	h.t.Helper()
	if h.kernel != nil {
		h.t.Fatal("rendertest: recording nothing after Spawn")
	}
	h.recordingDisabled = true
}

// LoseDevice loses gfx's device and recovers it, as a GPU reset would, for a
// test of what a plugin does on render.RecoveredEvent: it steps the next
// beat, whose acquire of a window's framebuffer answers gfx.ErrDeviceLost,
// which the test then expects logged, and the beat after, which recovers
// the device, and returns once every handler of render.RecoveredEvent has
// run, each plugin's assets filled again. A window is open, or nothing is
// acquired and LoseDevice fails the test once it has waited the harness's
// Timeout. It serves the recording adapter alone, and fails the test on the
// software adapter or before Spawn.
func (h *Harness) LoseDevice() {
	h.t.Helper()
	switch {
	case h.kernel == nil:
		h.t.Fatal("rendertest: losing the device before Spawn")
	case h.softwareAdapter:
		h.t.Fatal("rendertest: losing the device on the software adapter")
	}
	h.ExpectError(func(logged error) bool { return errors.Is(logged, gfx.ErrDeviceLost) })
	h.useInstance(func(instance *recording.Instance) {
		instance.AnswerNext(recording.CallKindAcquireFramebuffer, recording.Answer{Error: gfx.ErrDeviceLost})
	})
	h.Step()
	h.Step()
	h.tickUntil("the device's recovery", makeReceiveCheck(h.recovered.C()))
}

// LengthenNextAcquire makes the next acquire of a window's framebuffer take d
// longer by the clock, as a GPU behind would, so the frame after it carries d
// in its AcquireWait. Calls queue, one for each acquire to come.
func (h *Harness) LengthenNextAcquire(d time.Duration) {
	h.LengthenNext(gfx.AcquireStopwatchName, d)
}

// LengthenNext makes the next measurement of a stopwatch named stopwatch,
// one a plugin made from metronome's Clock, take d longer by the clock, as
// canvas's sort and draw jobs are timed. Calls queue, one for each
// measurement to come.
func (h *Harness) LengthenNext(stopwatch string, d time.Duration) {
	h.clock.LengthenNext(stopwatch, d)
}

// ExpectReport names a kind of report the test expects: a render.Report of it
// that the kernel logs fails no test. A report of a kind no call named, and
// any other error, fails it.
func (h *Harness) ExpectReport(kind render.ReportKind) {
	h.expectedReports = append(h.expectedReports, kind)
}

// ExpectError names errors the test expects, by match: an error that the
// kernel logs and match answers true of fails no test, such as a report of
// a plugin drawing on render that the test triggers on purpose. Each call
// adds a match, an error any of them matches failing nothing. A
// render.Report is expected by its kind, with ExpectReport.
func (h *Harness) ExpectError(match func(error) bool) {
	h.errorMatches = append(h.errorMatches, match)
}

// Frames answers each frame gfx has drawn so far, read back from its
// recording adapter in render's terms, as render.Inspection says, with the
// beat of the Step that drew it and the reports logged during that Step.
// After RecordNothing, it answers no frame.
// Its command lists are every encoder gfx submitted, by order, those of
// plugins drawing on gfx alone included. What render made and wrote between
// two frames goes into the earlier, as recording.Recording.FrameCalls groups
// calls. On the software adapter nothing is recorded, so it answers no
// frame: a pixel test reads its texels back through render's readback.
func (h *Harness) Frames() []render.Inspection {
	if h.softwareAdapter {
		return nil
	}
	recorded := h.instance.Recording()
	h.mutex.Lock()
	answeredBindings := maps.Clone(h.answeredBindings)
	h.mutex.Unlock()
	reader := newFrameReader(recorded.Calls, answeredBindings)
	frameCalls := recorded.FrameCalls()
	var inspections []render.Inspection
	for index, frame := range recorded.Frames() {
		inspection := reader.makeInspection(frame, frameCalls[index])
		if index < len(h.frameNotes) {
			inspection.Beat = h.frameNotes[index].beat
			inspection.Reports = h.frameNotes[index].reports
		}
		inspections = append(inspections, inspection)
	}
	return inspections
}

// Reports answers every render.Report the kernel has logged so far, expected
// or not, in the order logged.
func (h *Harness) Reports() []render.Report {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.reports)
}

// takeInstance keeps instance, the recording plugin's, handed over in its
// Init, before gfx requests the adapter: it enables its timestamps and
// disables its recording as EnableTimestamps and RecordNothing asked, and
// runs on it each use useInstance was given before then, in order.
func (h *Harness) takeInstance(instance *recording.Instance) {
	h.instance = instance
	if h.timestampsEnabled {
		instance.EnableTimestamps()
	}
	if h.recordingDisabled {
		instance.DisableRecording()
	}
	for _, use := range h.instanceUses {
		use(instance)
	}
	h.instanceUses = nil
}

// useInstance runs use on the recording instance: now when the spawn has
// handed it over, or as it does when called before, so a call made before
// Spawn reaches the instance before gfx requests the adapter.
func (h *Harness) useInstance(use func(instance *recording.Instance)) {
	if h.instance == nil {
		h.instanceUses = append(h.instanceUses, use)
		return
	}
	use(h.instance)
}

// noteBeat keeps beat as the beat of the last FrameEvent published.
func (h *Harness) noteBeat(beat metronome.Beat) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.beat = beat
}

// checkLogged fails the test on each error logged since the last check, but
// one an ExpectError match answers true of, and a report of an expected
// kind.
func (h *Harness) checkLogged() {
	h.t.Helper()
	h.mutex.Lock()
	logged := h.logged
	h.logged = nil
	h.mutex.Unlock()
	for _, err := range logged {
		var report render.Report
		switch {
		case slices.ContainsFunc(h.errorMatches, func(match func(error) bool) bool { return match(err) }):
		case !errors.As(err, &report):
			h.t.Errorf("the kernel logged %v", err)
		case !slices.Contains(h.expectedReports, report.Kind):
			h.t.Errorf("render reported %v, of kind %d, which the test did not expect", err, report.Kind)
		}
	}
}

// quit terminates the supervisor and ticks the main thread, for the pinned jobs
// still to run, until every kernel is destroyed, and then unlocks the
// goroutine from the OS thread Spawn locked it to.
func (h *Harness) quit() {
	h.t.Helper()
	h.supervisor.Terminate()
	h.tickUntil("the supervisor's quit", makeReceiveCheck(h.supervisor.Done()))
	close(h.advanceRequests)
	if h.softwareAdapter && h.mainThread == nil {
		runtime.UnlockOSThread()
	}
}

// wait ticks the main thread until out, the job of what, has finished.
func (h *Harness) wait(what string, out kernel.JobHandle) {
	h.t.Helper()
	signal := kernel.NewSignal()
	h.kernel.Notify(signal, out)
	h.tickUntil(what, makeReceiveCheck(signal.C()))
}

// tickUntil ticks the main thread, for the pinned jobs to run, until done
// answers true, and fails the test naming what when that takes longer than
// Timeout.
func (h *Harness) tickUntil(what string, done func() bool) {
	h.t.Helper()
	deadline := time.Now().Add(Timeout)
	for {
		h.runOnMainThread(h.tickMainThread)
		if done() {
			return
		}
		if time.Now().After(deadline) {
			h.t.Fatalf("%s did not finish in %v", what, Timeout)
		}
		runtime.Gosched()
	}
}

// advanceClock advances the clock by FrameInterval for each request Step
// sends, sending on advances once Advance returns, until the harness quits.
func (h *Harness) advanceClock(advances chan<- struct{}) {
	for range h.advanceRequests {
		h.clock.Advance(FrameInterval)
		advances <- struct{}{}
	}
}

// runOnMainThread runs run on the kernel's main thread and waits for it: on
// the process's main thread, through RunMain, when the harness took it, a
// panic of run panicking again on the caller's goroutine, and on the
// caller's otherwise.
func (h *Harness) runOnMainThread(run func()) {
	if h.mainThread == nil {
		run()
		return
	}
	var recovered any
	finished := make(chan struct{})
	h.mainThread <- func() {
		defer close(finished)
		defer func() { recovered = recover() }()
		run()
	}
	<-finished
	if recovered != nil {
		panic(recovered)
	}
}

// makeReceiveCheck answers a check of whether a receive from channel would
// not block: it is closed, or a value was sent on it, which the check takes.
func makeReceiveCheck(channel <-chan struct{}) func() bool {
	return func() bool {
		select {
		case <-channel:
			return true
		default:
			return false
		}
	}
}

// frameNote is what a Step saw of a frame it drew: the beat of its
// FrameEvent, and the reports logged while it drew.
type frameNote struct {
	beat    metronome.Beat
	reports []render.Report
}
