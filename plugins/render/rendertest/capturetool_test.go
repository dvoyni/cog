package rendertest_test

import (
	"errors"
	"fmt"
	"image"
	"image/png"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/gfx/recording"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/internal/capturedeadline"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

// captureAgentPlugin stands in for mcp in render_capture's tests: it makes a
// capability.Caller in Init, which declares mcp's socket so render binds its
// capability, keeps the kernel in Start, for callCapture to call it in, and
// edits the windows and the tracks' pauses in tasks of its own, for
// editWindows and controlTracks.
type captureAgentPlugin struct {
	caller *capability.Caller
	kernel *kernel.Kernel
	// mutex guards edit, what the next windowEditEvent's task does, and
	// control, what the next trackControlEvent's task does.
	mutex   sync.Mutex
	edit    func(manager *platform.WindowManager)
	control func(control metronome.PauseControl)
}

// windowEditEvent has captureAgentPlugin's task edit the windows.
type windowEditEvent struct{}

// trackControlEvent has captureAgentPlugin's task act on the tracks' pauses.
type trackControlEvent struct{}

func (*captureAgentPlugin) Name() kernel.PluginName { return "agent" }

func (*captureAgentPlugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{render.PluginName}
}

func (p *captureAgentPlugin) Init(configurator *kernel.Configurator, _ any) error {
	p.caller = capability.NewCaller(configurator)
	editTask := configurator.RegisterTask1(func(k *kernel.Kernel, _ windowEditEvent, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
		p.mutex.Lock()
		defer p.mutex.Unlock()
		p.edit(manager.Get())
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event windowEditEvent) (windowEditEvent, kernel.JobHandle) {
		return event, ex.Schedule(editTask, event, in).Handle()
	})
	controlTask := configurator.RegisterTask1(func(k *kernel.Kernel, _ trackControlEvent, control kernel.Write[metronome.PauseControl]) kernel.NoResult {
		p.mutex.Lock()
		defer p.mutex.Unlock()
		p.control(control.Get())
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event trackControlEvent) (trackControlEvent, kernel.JobHandle) {
		return event, ex.Schedule(controlTask, event, in).Handle()
	})
	return nil
}

func (p *captureAgentPlugin) Start(k *kernel.Kernel) error {
	p.kernel = k
	return nil
}

func (*captureAgentPlugin) Stop(*kernel.Kernel) error { return nil }

func (*captureAgentPlugin) Destroy() error { return nil }

// editWindows runs edit on platform's window manager in a task, and returns
// once it has.
func (p *captureAgentPlugin) editWindows(h *rendertest.Harness, edit func(manager *platform.WindowManager)) {
	p.mutex.Lock()
	p.edit = edit
	p.mutex.Unlock()
	signal := kernel.NewSignal()
	_, out := p.kernel.Publish(windowEditEvent{})
	p.kernel.Notify(signal, out)
	h.WaitForReceive("the windows' edit", signal.C())
}

// controlTracks runs control on metronome's PauseControl in a task, and
// returns once it has.
func (p *captureAgentPlugin) controlTracks(h *rendertest.Harness, control func(control metronome.PauseControl)) {
	p.mutex.Lock()
	p.control = control
	p.mutex.Unlock()
	signal := kernel.NewSignal()
	_, out := p.kernel.Publish(trackControlEvent{})
	p.kernel.Notify(signal, out)
	h.WaitForReceive("the tracks' control", signal.C())
}

// callCapture calls render_capture with request on a goroutine of its own,
// as the broker does, and answers what it answers: stepping h until then
// when step is set, and stepping nothing otherwise. It fails the test when
// no answer comes within the harness's timeout.
func (p *captureAgentPlugin) callCapture(t *testing.T, h *rendertest.Harness, request render.CaptureRequest, step bool) (render.CaptureResponse, error) {
	t.Helper()
	return p.callCaptureStepping(t, h, request, func() bool { return step })
}

// callCaptureStepping calls render_capture as callCapture does, stepping h
// until the answer comes each time step answers true.
func (p *captureAgentPlugin) callCaptureStepping(t *testing.T, h *rendertest.Harness, request render.CaptureRequest, step func() bool) (render.CaptureResponse, error) {
	t.Helper()
	var response render.CaptureResponse
	var err error
	answered := make(chan struct{})
	go func() {
		response, err = p.caller.Call[render.CaptureResponse](p.kernel, render.PluginName, "capture", request)
		close(answered)
	}()
	h.WaitUntil("render_capture's answer", func() bool {
		select {
		case <-answered:
			return true
		default:
		}
		if step() {
			h.Step()
		}
		return false
	})
	return response, err
}

// openTitledWindows opens a window of each of entries' sizes, titled with
// its title, and answers them.
func openTitledWindows(h *rendertest.Harness, agent *captureAgentPlugin, entries ...platform.WindowEntry) []platform.Window {
	windows := make([]platform.Window, len(entries))
	for index, entry := range entries {
		windows[index] = h.OpenWindow(entry.Size)
	}
	agent.editWindows(h, func(manager *platform.WindowManager) {
		for index, window := range windows {
			manager.SetTitle(window, entries[index].Title)
		}
	})
	return windows
}

// requireUnavailable fails the test unless err is a capability.Unavailable
// whose reason holds each of said.
func requireUnavailable(t *testing.T, err error, said ...string) {
	t.Helper()
	var unavailable capability.Unavailable
	if !errors.As(err, &unavailable) {
		t.Fatalf("render_capture answered %v, want Unavailable", err)
	}
	for _, words := range said {
		if !strings.Contains(unavailable.Reason, words) {
			t.Errorf("render_capture answered Unavailable %q, which never says %q", unavailable.Reason, words)
		}
	}
}

// requirePNGOfSize fails the test unless the file at path is a PNG of size.
func requirePNGOfSize(t *testing.T, path string, size platform.Size) {
	t.Helper()
	file, err := os.Open(path)
	if err != nil {
		t.Fatal(err)
	}
	picture, err := png.Decode(file)
	file.Close()
	if err != nil {
		t.Fatalf("%s is no PNG: %v", path, err)
	}
	if picture.Bounds() != image.Rect(0, 0, size.Width, size.Height) {
		t.Errorf("%s is %v, want %dx%d", path, picture.Bounds(), size.Width, size.Height)
	}
}

// captureSocketPlugin declares mcp's socket in the broker's place and keeps
// it, so a test reads what render bound to it.
type captureSocketPlugin struct {
	socket kernel.Socket[capability.Socket]
}

func (*captureSocketPlugin) Name() kernel.PluginName { return "mcp" }

func (*captureSocketPlugin) Dependencies() []kernel.PluginName { return nil }

func (p *captureSocketPlugin) Init(configurator *kernel.Configurator, _ any) error {
	p.socket = configurator.DeclareSocket[capability.Socket](true)
	return nil
}

func (*captureSocketPlugin) Start(*kernel.Kernel) error { return nil }

func (*captureSocketPlugin) Stop(*kernel.Kernel) error { return nil }

func (*captureSocketPlugin) Destroy() error { return nil }

// render offers capture, read-only, whose description tells the agent how
// to pair a still with an inspection or a snapshot of the same moment, and
// how to take a burst.
func TestRenderOffersCaptureReadOnlyStatingHowItPairs(t *testing.T) {
	h := rendertest.NewHarness(t)
	mcp := &captureSocketPlugin{}
	h.Spawn(nil, mcp)

	var offered *capability.Socket
	for _, entry := range mcp.socket.Entries() {
		if entry.Plugin == render.PluginName && entry.Value.Name() == "capture" {
			offered = &entry.Value
		}
	}
	if offered == nil {
		t.Fatal("render offers no capture")
	}
	if !offered.ReadOnly() {
		t.Error("capture is not read-only")
	}
	for _, said := range []string{"when their `interpolatedTick`s match", "the units `input_send` clicks in", "writes only the files you name", "put `%04d` in the path", "answers the stills it wrote"} {
		if !strings.Contains(offered.Description(), said) {
			t.Errorf("capture's description never says %q", said)
		}
	}
}

// A still is written, its directories made and a file there overwritten, of
// the main window when the request names none and of the window it names by
// title, and answered with the beat of the frame it shows and both sizes.
func TestRenderCaptureWritesAStillAndAnswersItsBeat(t *testing.T) {
	for _, test := range []struct {
		name        string
		window      string
		windowIndex int
	}{
		{"the main window", "", 0},
		{"a window by its title", "second", 1},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := rendertest.NewHarness(t)
			frames := newCapturePlugin()
			agent := &captureAgentPlugin{}
			h.Spawn(nil, frames, agent)
			sizes := []platform.Size{{Width: 64, Height: 48}, {Width: 32, Height: 16}}
			windows := openTitledWindows(h, agent, platform.WindowEntry{Title: "first", Size: sizes[0]}, platform.WindowEntry{Title: "second", Size: sizes[1]})
			// A frame configures the windows' surfaces, so they can be captured.
			h.Step()
			path := filepath.Join(t.TempDir(), "made", "deeper", "still.png")

			for call := range 2 {
				if call == 1 {
					// The second call overwrites what is there.
					if err := os.WriteFile(path, []byte("not a picture"), 0o644); err != nil {
						t.Fatal(err)
					}
				}
				response, err := agent.callCapture(t, h, render.CaptureRequest{Window: test.window, Path: path}, true)
				if err != nil {
					t.Fatalf("render_capture answered %v", err)
				}
				frames.waitForDelivery(h)
				captured := frames.readCaptured()
				last := captured[len(captured)-1]
				if last.Window != windows[test.windowIndex] {
					t.Fatalf("captured %v, want %v", last.Window, windows[test.windowIndex])
				}
				size := sizes[test.windowIndex]
				want := render.CaptureResponse{
					Stills:       []render.Still{{Index: 0, Path: path, Tick: last.Beat.Tick, InterpolatedTick: last.Beat.InterpolatedTick}},
					PixelWidth:   size.Width,
					PixelHeight:  size.Height,
					WindowWidth:  float32(size.Width),
					WindowHeight: float32(size.Height),
				}
				if !reflect.DeepEqual(response, want) {
					t.Errorf("render_capture answered %+v, want %+v", response, want)
				}
				requirePNGOfSize(t, path, size)
			}
		})
	}
}

// A title no open window has, or that several have, answers Unavailable
// listing each open window's title and size, at once, with no frame spent.
func TestAnUnknownOrAmbiguousTitleAnswersUnavailableListingTheOpenWindows(t *testing.T) {
	h := rendertest.NewHarness(t)
	agent := &captureAgentPlugin{}
	h.Spawn(nil, agent)
	openTitledWindows(h, agent,
		platform.WindowEntry{Title: "tools", Size: platform.Size{Width: 64, Height: 48}},
		platform.WindowEntry{Title: "map", Size: platform.Size{Width: 32, Height: 16}},
		platform.WindowEntry{Title: "map", Size: platform.Size{Width: 16, Height: 8}})
	path := filepath.Join(t.TempDir(), "still.png")
	listing := `"tools" (64x48), "map" (32x16), "map" (16x8)`

	_, err := agent.callCapture(t, h, render.CaptureRequest{Window: "inventory", Path: path}, false)
	requireUnavailable(t, err, `no open window is titled "inventory"`, listing)

	_, err = agent.callCapture(t, h, render.CaptureRequest{Window: "map", Path: path}, false)
	requireUnavailable(t, err, `2 open windows are titled "map"`, listing)
}

// A path that is not absolute answers Unavailable before a frame is spent.
func TestAPathNotAbsoluteAnswersUnavailable(t *testing.T) {
	h := rendertest.NewHarness(t)
	agent := &captureAgentPlugin{}
	h.Spawn(nil, agent)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})

	for _, path := range []string{"still.png", ""} {
		_, err := agent.callCapture(t, h, render.CaptureRequest{Path: path}, false)
		requireUnavailable(t, err, "is not an absolute path")
	}
}

// A window being captured, one that acquired nothing, one that cannot be
// captured and a lost device each answer Unavailable naming the cause.
func TestACaptureThatCannotBeTakenAnswersUnavailableNamingWhy(t *testing.T) {
	t.Run("a window being captured", func(t *testing.T) {
		h := rendertest.NewHarness(t)
		frames := newCapturePlugin()
		var window platform.Window
		frames.duringFrame = func(frameIndex int, frame render.Frame) {
			if frameIndex == 0 {
				if err := frame.RequestCapture(window); err != nil {
					t.Errorf("RequestCapture answered %v", err)
				}
			}
		}
		agent := &captureAgentPlugin{}
		h.Spawn(nil, frames, agent)
		window = h.OpenWindow(platform.Size{Width: 64, Height: 48})
		h.Step()

		_, err := agent.callCapture(t, h, render.CaptureRequest{Path: filepath.Join(t.TempDir(), "still.png")}, false)

		requireUnavailable(t, err, "a capture of this window is in flight; ask again")
	})
	t.Run("a window that acquired nothing", func(t *testing.T) {
		h := rendertest.NewHarness(t)
		agent := &captureAgentPlugin{}
		h.Spawn(nil, agent)
		window := openTitledWindows(h, agent, platform.WindowEntry{Title: "hidden", Size: platform.Size{Width: 64, Height: 48}})[0]
		h.Step()
		agent.editWindows(h, func(manager *platform.WindowManager) { manager.SetHidden(window, true) })

		_, err := agent.callCapture(t, h, render.CaptureRequest{Path: filepath.Join(t.TempDir(), "still.png")}, true)

		requireUnavailable(t, err, `the window "hidden" drew no picture in that frame: it may be hidden or minimised`)
	})
	t.Run("a window that cannot be captured", func(t *testing.T) {
		h := rendertest.NewHarness(t)
		agent := &captureAgentPlugin{}
		h.Spawn(nil, agent)
		// No frame has configured its surface yet.
		openTitledWindows(h, agent, platform.WindowEntry{Title: "new", Size: platform.Size{Width: 64, Height: 48}})

		_, err := agent.callCapture(t, h, render.CaptureRequest{Path: filepath.Join(t.TempDir(), "still.png")}, false)

		requireUnavailable(t, err, `the window "new" cannot be captured`)
	})
	t.Run("a lost device", func(t *testing.T) {
		h := rendertest.NewHarness(t)
		h.ExpectLoggedError(gfx.ErrDeviceLost)
		agent := &captureAgentPlugin{}
		h.Spawn(nil, agent)
		h.OpenWindow(platform.Size{Width: 64, Height: 48})
		h.AnswerNext(recording.CallKindAcquireFramebuffer, recording.Answer{Error: gfx.ErrDeviceLost})
		h.Step()

		_, err := agent.callCapture(t, h, render.CaptureRequest{Path: filepath.Join(t.TempDir(), "still.png")}, false)

		requireUnavailable(t, err, "the GPU device is lost")
	})
}

// A capture gfx failed is a tool error pointing at the game's log, not
// Unavailable, and writes no file.
func TestAFailedCaptureIsAToolError(t *testing.T) {
	h := rendertest.NewHarness(t)
	failure := errors.New("refused")
	h.ExpectLoggedError(failure)
	agent := &captureAgentPlugin{}
	h.Spawn(nil, agent)
	openTitledWindows(h, agent, platform.WindowEntry{Title: "main", Size: platform.Size{Width: 64, Height: 48}})
	h.Step()
	// The capture's map is the only map: no readback is recorded.
	h.AnswerNext(recording.CallKindMapBuffer, recording.Answer{Error: failure})
	path := filepath.Join(t.TempDir(), "still.png")

	_, err := agent.callCapture(t, h, render.CaptureRequest{Path: path}, true)

	var unavailable capability.Unavailable
	if err == nil || errors.As(err, &unavailable) || !strings.Contains(err.Error(), "see the game's log") {
		t.Errorf("render_capture answered %v, want a tool error pointing at the game's log", err)
	}
	if _, statErr := os.Stat(path); !errors.Is(statErr, os.ErrNotExist) {
		t.Errorf("a failed capture left a file: %v", statErr)
	}
}

// A capture no frame serves answers Unavailable at its deadline, naming the
// likely causes.
func TestACaptureNoFrameServesAnswersUnavailableAtItsDeadline(t *testing.T) {
	// The deadline is 20ms and a beat at 1/60 s in place of 2 s and the beat.
	if floor := capturedeadline.Floor(); floor != 2*time.Second {
		t.Errorf("render_capture's deadline is %v and the burst's beats, want 2s and them", floor)
	}
	t.Cleanup(capturedeadline.Set(20 * time.Millisecond))
	h := rendertest.NewHarness(t)
	agent := &captureAgentPlugin{}
	h.Spawn(nil, agent)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	h.Step()
	called := time.Now()

	_, err := agent.callCapture(t, h, render.CaptureRequest{Path: filepath.Join(t.TempDir(), "still.png")}, false)

	requireUnavailable(t, err, "no frame was rendered within 37ms: the window may be minimised, or the game not rendering")
	if waited := time.Since(called); waited < 20*time.Millisecond+time.Second/60 {
		t.Errorf("render_capture gave up after %v, before its deadline", waited)
	}
}

// A capture that gave up withdraws its request from gfx before it answers,
// so the frame after takes nothing for it, and the window may be captured
// again at once.
func TestACaptureThatGaveUpLeavesNoRequestInFlight(t *testing.T) {
	t.Cleanup(capturedeadline.Set(20 * time.Millisecond))
	h := rendertest.NewHarness(t)
	frames := newCapturePlugin()
	var window platform.Window
	// mutex guards requested, what RequestCapture answered in the frame after.
	var mutex sync.Mutex
	var requested error
	frames.duringFrame = func(frameIndex int, frame render.Frame) {
		if frameIndex == 1 {
			mutex.Lock()
			defer mutex.Unlock()
			requested = frame.RequestCapture(window)
		}
	}
	agent := &captureAgentPlugin{}
	h.Spawn(nil, frames, agent)
	window = h.OpenWindow(platform.Size{Width: 64, Height: 48})
	h.Step()
	_, err := agent.callCapture(t, h, render.CaptureRequest{Path: filepath.Join(t.TempDir(), "still.png")}, false)
	requireUnavailable(t, err, "no frame was rendered within")

	h.Step()

	mutex.Lock()
	defer mutex.Unlock()
	if requested != nil {
		t.Errorf("RequestCapture in the frame after a capture gave up answered %v, want the window free", requested)
	}
}

// A capture while both tracks are paused steps the render track, and it
// alone, until its still is delivered: the still shows the frame drawn from
// the update tick the pause held, and both tracks stay paused. A burst steps
// it to each still's frame.
func TestACaptureWhileTheTracksArePausedStepsTheRenderTrackAlone(t *testing.T) {
	for _, test := range []struct {
		name             string
		amount, interval int
	}{
		{"a still", 1, 1},
		{"a burst", 3, 2},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := rendertest.NewHarness(t)
			h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)))
			frames := newCapturePlugin()
			agent := &captureAgentPlugin{}
			h.Spawn(nil, frames, agent)
			size := platform.Size{Width: 64, Height: 48}
			h.OpenWindow(size)
			h.Step()
			h.Step()
			agent.controlTracks(h, func(control metronome.PauseControl) { control.Pause("update", "render") })
			frames.mutex.Lock()
			held := frames.frameBeats[len(frames.frameBeats)-1].InterpolatedTick
			frames.mutex.Unlock()
			path := filepath.Join(t.TempDir(), "still-%d.png")

			// Each Step has the GPU finish what was submitted, and moves no
			// paused track.
			response, err := agent.callCapture(t, h, render.CaptureRequest{Path: path, Amount: test.amount, Interval: test.interval}, true)

			if err != nil {
				t.Fatalf("render_capture while the tracks are paused answered %v", err)
			}
			if len(response.Stills) != test.amount {
				t.Fatalf("render_capture answered %d stills, want %d", len(response.Stills), test.amount)
			}
			for index, still := range response.Stills {
				if still.InterpolatedTick != held {
					t.Errorf("still %d was drawn from update tick %d, want %d, the tick the pause held", index, still.InterpolatedTick, held)
				}
				if index > 0 && still.Tick < response.Stills[index-1].Tick+uint64(test.interval) {
					t.Errorf("still %d is of render tick %d, want %d at the earliest", index, still.Tick, response.Stills[index-1].Tick+uint64(test.interval))
				}
				requirePNGOfSize(t, still.Path, size)
			}
			agent.controlTracks(h, func(control metronome.PauseControl) {
				if !control.Paused("update") || !control.Paused("render") {
					t.Error("a track runs after the capture, want both still paused")
				}
			})
		})
	}
}

// A burst writes each still named by its index, its numbering verb filled
// with it, each taken an interval after the previous one's beat at the
// earliest and answered with its beat; a single still's verb is filled with
// 0, and %% is a percent sign. A still is a PNG whatever its path's
// extension, or none.
func TestABurstWritesEachStillNamedByItsIndexAndAnsweredWithItsBeat(t *testing.T) {
	for _, test := range []struct {
		name      string
		path      string
		amount    int
		interval  int
		wantNames []string
	}{
		{"a burst", "frame-%04d.png", 3, 4, []string{"frame-0000.png", "frame-0001.png", "frame-0002.png"}},
		{"one still with a numbering verb", "still-%d.png", 0, 0, []string{"still-0.png"}},
		{"a burst with a percent sign and another extension", "100%%-%03d.jpg", 2, 0, []string{"100%-000.jpg", "100%-001.jpg"}},
		{"one still with a percent sign and no extension", "100%%", 0, 0, []string{"100%"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := rendertest.NewHarness(t)
			frames := newCapturePlugin()
			agent := &captureAgentPlugin{}
			h.Spawn(nil, frames, agent)
			size := platform.Size{Width: 64, Height: 48}
			h.OpenWindow(size)
			h.Step()
			directory := t.TempDir()

			response, err := agent.callCapture(t, h, render.CaptureRequest{Path: filepath.Join(directory, test.path), Amount: test.amount, Interval: test.interval}, true)

			if err != nil {
				t.Fatalf("render_capture answered %v", err)
			}
			for range test.wantNames {
				frames.waitForDelivery(h)
			}
			captured := frames.readCaptured()
			if len(response.Stills) != len(test.wantNames) || len(captured) != len(test.wantNames) {
				t.Fatalf("render_capture answered %d stills of %d captures, want %d", len(response.Stills), len(captured), len(test.wantNames))
			}
			for index, still := range response.Stills {
				want := render.Still{Index: index, Path: filepath.Join(directory, test.wantNames[index]), Tick: captured[index].Beat.Tick, InterpolatedTick: captured[index].Beat.InterpolatedTick}
				if still != want {
					t.Errorf("still %d is %+v, want %+v", index, still, want)
				}
				if interval := uint64(max(test.interval, 1)); index > 0 && still.Tick < response.Stills[index-1].Tick+interval {
					t.Errorf("still %d is of tick %d, less than %d after still %d's %d", index, still.Tick, interval, index-1, response.Stills[index-1].Tick)
				}
				requirePNGOfSize(t, want.Path, size)
			}
			if response.PixelWidth != size.Width || response.PixelHeight != size.Height || response.WindowWidth != float32(size.Width) || response.WindowHeight != float32(size.Height) {
				t.Errorf("render_capture answered sizes %+v, want %dx%d of both", response, size.Width, size.Height)
			}
		})
	}
}

// A burst's path with no numbering verb, a path with two or with a % that
// starts none, and an amount or interval out of bounds are refused before a
// frame is spent, writing nothing.
func TestABurstOutOfBoundsIsRefusedBeforeAFrameIsSpent(t *testing.T) {
	h := rendertest.NewHarness(t)
	agent := &captureAgentPlugin{}
	h.Spawn(nil, agent)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	h.Step()
	directory := t.TempDir()
	numbered := filepath.Join(directory, "frame-%04d.png")

	for _, test := range []struct {
		name    string
		request render.CaptureRequest
		said    string
	}{
		{"a burst with no numbering verb", render.CaptureRequest{Path: filepath.Join(directory, "still.png"), Amount: 2}, "a burst needs a numbering verb in the path"},
		{"two numbering verbs", render.CaptureRequest{Path: filepath.Join(directory, "%d-%d.png")}, "the path holds 2 numbering verbs"},
		{"another verb", render.CaptureRequest{Path: filepath.Join(directory, "frame-%s.png"), Amount: 2}, `"%s" in the path is no numbering verb`},
		{"a numbering verb too wide", render.CaptureRequest{Path: filepath.Join(directory, "frame-%0100d.png"), Amount: 2}, `"%0100" in the path is no numbering verb`},
		{"a percent sign alone", render.CaptureRequest{Path: filepath.Join(directory, "100%.png")}, `"%." in the path is no numbering verb`},
		{"over 60 stills", render.CaptureRequest{Path: numbered, Amount: 61}, "amount is 61: ask for 1 to 60 stills"},
		{"a negative amount", render.CaptureRequest{Path: numbered, Amount: -1}, "amount is -1: ask for 1 to 60 stills"},
		{"a negative interval", render.CaptureRequest{Path: numbered, Amount: 2, Interval: -1}, "interval is -1"},
		{"over 600 beats", render.CaptureRequest{Path: numbered, Amount: 60, Interval: 11}, "amount × interval is 660 render ticks: one burst spans 600 at most"},
	} {
		t.Run(test.name, func(t *testing.T) {
			_, err := agent.callCapture(t, h, test.request, false)

			requireUnavailable(t, err, test.said)
		})
	}
	if written, _ := os.ReadDir(directory); len(written) != 0 {
		t.Errorf("refused requests wrote %d files", len(written))
	}
}

// A burst cut short, by its deadline or by a still it cannot take, answers
// the stills it wrote.
func TestABurstCutShortAnswersTheStillsItWrote(t *testing.T) {
	t.Run("by its deadline", func(t *testing.T) {
		t.Cleanup(capturedeadline.Set(200 * time.Millisecond))
		h := rendertest.NewHarness(t)
		frames := newCapturePlugin()
		agent := &captureAgentPlugin{}
		h.Spawn(nil, frames, agent)
		h.OpenWindow(platform.Size{Width: 64, Height: 48})
		h.Step()
		path := filepath.Join(t.TempDir(), "frame-%04d.png")
		called := time.Now()

		// No frame is rendered after the first still's, so the second,
		// ten beats later, is never taken.
		response, err := agent.callCaptureStepping(t, h, render.CaptureRequest{Path: path, Amount: 2, Interval: 10}, func() bool {
			return len(frames.readCaptured()) == 0
		})

		if err != nil {
			t.Fatalf("render_capture answered %v", err)
		}
		if len(response.Stills) != 1 || response.Stills[0].Path != fmt.Sprintf(path, 0) {
			t.Errorf("render_capture answered %+v, want the first still alone", response.Stills)
		}
		// The deadline is 200ms, in place of 2 s, and the burst's 20 beats
		// at 1/60 s each.
		if waited := time.Since(called); waited < 200*time.Millisecond+20*time.Second/60 {
			t.Errorf("render_capture cut the burst short after %v, before its deadline", waited)
		}
	})
	t.Run("by a window hidden", func(t *testing.T) {
		h := rendertest.NewHarness(t)
		frames := newCapturePlugin()
		agent := &captureAgentPlugin{}
		h.Spawn(nil, frames, agent)
		window := h.OpenWindow(platform.Size{Width: 64, Height: 48})
		h.Step()
		path := filepath.Join(t.TempDir(), "frame-%04d.png")
		hidden := false

		// The window is hidden once the first still is taken, ten beats
		// before the second may be.
		response, err := agent.callCaptureStepping(t, h, render.CaptureRequest{Path: path, Amount: 3, Interval: 10}, func() bool {
			if !hidden && len(frames.readCaptured()) > 0 {
				agent.editWindows(h, func(manager *platform.WindowManager) { manager.SetHidden(window, true) })
				hidden = true
			}
			return true
		})

		if err != nil {
			t.Fatalf("render_capture answered %v", err)
		}
		if len(response.Stills) != 1 || response.Stills[0].Path != fmt.Sprintf(path, 0) {
			t.Errorf("render_capture answered %+v, want the first still alone", response.Stills)
		}
	})
}
