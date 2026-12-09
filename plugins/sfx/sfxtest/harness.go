package sfxtest

import (
	"maps"
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/filesystems"
	"github.com/dvoyni/cog/plugins/sfx"
	"github.com/dvoyni/cog/plugins/sfx/headless"
)

// StepInterval is the clock time Step advances by, one beat of the harness's
// fixed-step track: what each flush's delta is. A sixty-fourth of a second is
// an exact binary fraction, so a playhead a test adds up flush by flush lands
// where the arithmetic says.
const StepInterval = time.Second / 64

// Timeout is how long the harness waits for the kernel before failing the
// test: 5s, ten times longer when the test binary is built with -race.
const Timeout = 5 * time.Second * raceSlowdown

// suspendedPumpInterval is the harness's metronome.Config.SuspendedPumpInterval:
// a day, beyond any test's steps.
const suspendedPumpInterval = 24 * time.Hour

// workerCount is how many workers the harness's kernel runs.
const workerCount = 2

// Harness runs sfx in a real kernel over the headless backend, for sfx's
// tests and those of a game's sound. Spawn spawns, through a
// kernel.Supervisor, in this order: platform with a memory mount; metronome
// with a fixed-step track on a metronome.ManualClock; sfx; the headless
// backend's plugin; the harness's own plugin, which schedules sfx's flush;
// and the test's plugins. UseBackend lists a backend of the test's in place
// of the headless one, UsePluginBackend lists none, leaving the socket to a
// plugin of the test's, and UsePluginFlush leaves the flush to a plugin of
// the test's. Step steps one beat, and Suspend and Resume publish the
// application's suspend and resume.
//
// It is strict: the test fails on every error the kernel logged, checked
// after each Step and when the test ends, unless a match given ExpectError
// answers true of it.
type Harness struct {
	t          testing.TB
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	clock      *metronome.ManualClock
	// backend is what UseBackend gave, which the harness's plugin binds in
	// place of the headless backend's plugin; nil without UseBackend.
	backend sfx.BackendSocket
	// errorMatches are the matches ExpectError was given; only the test's
	// goroutine reads and writes them.
	errorMatches []func(error) bool
	// memory is the memory mount Mount puts clip bytes in, bound at the root
	// of platform's FS.
	memory *filesystems.MemoryFS
	// pluginBackend is set by UsePluginBackend, for Spawn to list no
	// backend.
	pluginBackend bool
	// pluginFlush is set by UsePluginFlush, for the harness's plugin to
	// schedule no flush and Step to run the records before the beat.
	pluginFlush bool
	// configs are the configs Configure gave, by plugin, which Spawn puts in
	// the kernel's config beside sfx's and metronome's.
	configs map[kernel.PluginName]any
	// reading is what Read hands the views to, set while it waits for its
	// job.
	reading func(voices sfx.LiveVoices, clips sfx.ClipTable, buses sfx.BusVolumes, listener sfx.Listener, device sfx.DeviceView)
	// mutex guards records, the bodies Record queued for the next step,
	// which the harness's recording task takes; endings, every
	// VoiceEndedEvent published; reports, every error logged; warnings,
	// every warning logged; and checkedCount, how many of reports the
	// harness has checked.
	mutex        sync.Mutex
	records      []func(queue sfx.Queue)
	endings      []sfx.VoiceEndedEvent
	reports      []error
	warnings     []Warning
	checkedCount int
}

// Warning is one warning the kernel logged: its message, and its args as
// alternating keys and values, as log/slog takes them.
type Warning struct {
	Message string
	Args    []any
}

// NewHarness answers a harness whose kernel is not yet spawned. When the test
// ends, it terminates the supervisor, waits for every kernel to be
// destroyed, and checks the errors logged.
func NewHarness(t testing.TB) *Harness {
	t.Helper()
	h := &Harness{
		t:       t,
		clock:   metronome.NewManualClock(),
		memory:  filesystems.NewMemoryFS(),
		configs: map[kernel.PluginName]any{},
	}
	h.supervisor = kernel.NewSupervisor(logHandler{harness: h})
	t.Cleanup(h.quit)
	return h
}

// UseBackend has the harness's plugin bind backend to sfx's BackendSocket in
// place of the headless backend's plugin: a fake one, say, that answers its
// prepares with done=false or reports a device that is not ready. It is
// called before Spawn, and fails the test after it.
func (h *Harness) UseBackend(backend sfx.BackendSocket) {
	h.t.Helper()
	if h.kernel != nil {
		h.t.Fatal("sfxtest: UseBackend was called after Spawn")
	}
	h.backend = backend
}

// Spawn spawns platform, metronome, sfx with config, the headless backend's
// plugin, unless UseBackend or UsePluginBackend was called, the harness's own
// plugin and plugins, in that order, so the test's plugins are listed after
// sfx and the backend, each with the config Configure gave it. It fails the
// test when the spawn fails.
//
// The harness's plugin schedules sfx's flush on each beat itself, so a plugin
// among plugins that schedules the flush too, as a game's own does, would
// flush a second time each beat, advancing every playhead twice: a test
// spawning such a plugin calls UsePluginFlush first, leaving the flush to it.
func (h *Harness) Spawn(config *sfx.Config, plugins ...kernel.Plugin) {
	h.t.Helper()
	configs := maps.Clone(h.configs)
	configs[sfx.PluginName] = config
	configs[metronome.PluginName] = &metronome.Config{
		Clock:  h.clock,
		Tracks: []metronome.Track{metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(int(time.Second/StepInterval)))},
		// The harness runs no main thread for platform's pump, which
		// metronome runs while the application is suspended, so it never
		// falls due in a test's steps.
		SuspendedPumpInterval: suspendedPumpInterval,
	}
	stack := []kernel.Plugin{platform.NewPlugin(), metronome.NewPlugin(), sfx.NewPlugin()}
	var backend sfx.BackendSocket
	switch {
	case h.pluginBackend:
	case h.backend != nil:
		backend = h.backend
	default:
		stack = append(stack, headless.NewPlugin())
	}
	stack = append(stack, harnessPlugin{harness: h, backend: backend})
	id, err := h.supervisor.Spawn(configs, workerCount, append(stack, plugins...)...)
	if err != nil {
		h.t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
}

// UsePluginBackend has Spawn list no backend, so a plugin among the test's
// binds sfx's BackendSocket, as otosound's kernel tests bind otosound's over
// its fake device. It is called before Spawn, and fails the test after.
func (h *Harness) UsePluginBackend() {
	h.t.Helper()
	if h.kernel != nil {
		h.t.Fatal("sfxtest: leaving the backend to a plugin after Spawn")
	}
	h.pluginBackend = true
}

// UsePluginFlush has the harness schedule no flush, so a plugin among the
// test's schedules sfx's Tasks.Flush on each beat, as a game's own plugin
// does, and the test spawns that plugin whole. Each Step then runs the
// records queued in a job of their own before the beat, so they still land in
// its flush. It is called before Spawn, and fails the test after.
func (h *Harness) UsePluginFlush() {
	h.t.Helper()
	if h.kernel != nil {
		h.t.Fatal("sfxtest: leaving the flush to a plugin after Spawn")
	}
	h.pluginFlush = true
}

// Configure puts config under name in the kernel's config, for a plugin
// among the test's, or for the headless backend's: otosound's
// *otosound.Config, say, with a short DeviceRetry, or a *headless.Config
// with another SampleRate. It is called before Spawn, and fails the test after it, or
// for sfx or metronome, whose configs Spawn gives.
func (h *Harness) Configure(name kernel.PluginName, config any) {
	h.t.Helper()
	if h.kernel != nil {
		h.t.Fatal("sfxtest: Configure was called after Spawn")
	}
	if name == sfx.PluginName || name == metronome.PluginName {
		h.t.Fatalf("sfxtest: Configure was given %s's config, which Spawn gives", name)
	}
	h.configs[name] = config
}

// Mount puts data in the memory mount as the file path, which a play then
// names. It fails the test when path is no valid path.
func (h *Harness) Mount(path string, data []byte) {
	h.t.Helper()
	if err := h.memory.Put(path, data); err != nil {
		h.t.Fatal(err)
	}
}

// Record has the harness's recording task call record with sfx's queue in
// the next step, before its flush and after every record queued before it,
// so a test records without writing a plugin. Under UsePluginFlush the task
// runs before the step's beat, and so before the flush a plugin schedules in
// it.
func (h *Harness) Record(record func(queue sfx.Queue)) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.records = append(h.records, record)
}

// Step steps one beat, StepInterval long: the harness's recording task runs
// the records queued, then sfx's flush applies them, and Step returns once
// the beat has finished, every ending of it published. Under UsePluginFlush
// the recording task runs, and finishes, before the beat, whose flush is the
// plugin's.
func (h *Harness) Step() {
	h.t.Helper()
	if h.pluginFlush {
		_, recorded := h.kernel.Publish(recordEvent{})
		h.await(recorded, "the records")
	}
	h.clock.Advance(StepInterval)
	h.checkLogged()
}

// Endings answers every VoiceEndedEvent published so far, in the order
// published.
func (h *Harness) Endings() []sfx.VoiceEndedEvent {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.endings)
}

// ExpectError names errors the test expects, by match: an error that the
// kernel logs and match answers true of fails no test, such as a clip's
// failure the test causes on purpose. Each call adds a match, an error any
// of them matches failing nothing.
func (h *Harness) ExpectError(match func(error) bool) {
	h.errorMatches = append(h.errorMatches, match)
}

// Reports answers every error the kernel has logged so far, expected or not,
// in the order logged.
func (h *Harness) Reports() []error {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.reports)
}

// Warnings answers every warning the kernel has logged so far, in the order
// logged, such as a backend's device that could not be opened. A warning
// fails no test.
func (h *Harness) Warnings() []Warning {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.warnings)
}

// Read calls read with sfx's views, in a job holding their read locks, and
// returns once it has, so a test reads what the last step's flush left.
func (h *Harness) Read(read func(voices sfx.LiveVoices, clips sfx.ClipTable, buses sfx.BusVolumes, listener sfx.Listener, device sfx.DeviceView)) {
	h.t.Helper()
	h.reading = read
	defer func() { h.reading = nil }()
	_, out := h.kernel.Publish(readEvent{})
	h.await(out, "the read")
}

// Suspend publishes platform's ApplicationSuspendedEvent, as platform's pump
// does when the application goes to the background, and returns once its
// handlers' jobs have finished: metronome's pause of the harness's track,
// and sfx's flush pausing every voice. A Step while suspended publishes no
// beat, so it flushes nothing, until Resume.
func (h *Harness) Suspend() {
	h.t.Helper()
	_, out := h.kernel.Publish(platform.ApplicationSuspendedEvent{})
	h.await(out, "the suspend")
}

// Resume publishes platform's ApplicationResumedEvent, as platform's pump
// does when the application comes back, and returns once its handlers' jobs
// have finished.
func (h *Harness) Resume() {
	h.t.Helper()
	_, out := h.kernel.Publish(platform.ApplicationResumedEvent{})
	h.await(out, "the resume")
}

// await returns once job has finished, and fails the test when it has not in
// Timeout, naming what it waited on.
func (h *Harness) await(job kernel.JobHandle, what string) {
	h.t.Helper()
	signal := kernel.NewSignal()
	h.kernel.Notify(signal, job)
	select {
	case <-signal.C():
	case <-time.After(Timeout):
		h.t.Fatalf("sfxtest: %s did not finish in %v", what, Timeout)
	}
}

// takeRecords answers the records queued for this step, and queues none for
// the next.
func (h *Harness) takeRecords() []func(queue sfx.Queue) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	records := h.records
	h.records = nil
	return records
}

// noteEnding keeps ending, for Endings.
func (h *Harness) noteEnding(ending sfx.VoiceEndedEvent) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.endings = append(h.endings, ending)
}

// checkLogged fails the test on each error logged since the last check, but
// one an ExpectError match answers true of.
func (h *Harness) checkLogged() {
	h.t.Helper()
	h.mutex.Lock()
	unchecked := h.reports[h.checkedCount:]
	h.checkedCount = len(h.reports)
	h.mutex.Unlock()
	for _, err := range unchecked {
		if !slices.ContainsFunc(h.errorMatches, func(match func(error) bool) bool { return match(err) }) {
			h.t.Errorf("the kernel logged %v, which the test did not expect", err)
		}
	}
}

// quit terminates the supervisor, waits until every kernel is destroyed, and
// checks the errors logged.
func (h *Harness) quit() {
	h.t.Helper()
	h.supervisor.Terminate()
	select {
	case <-h.supervisor.Done():
	case <-time.After(Timeout):
		h.t.Fatalf("sfxtest: the supervisor's quit did not finish in %v", Timeout)
	}
	h.checkLogged()
}
