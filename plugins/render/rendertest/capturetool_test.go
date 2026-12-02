package rendertest_test

import (
	"errors"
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
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

// captureAgentPlugin stands in for mcp in render_capture's tests: it makes a
// capability.Caller in Init, which declares mcp's socket so render binds its
// capability, keeps the kernel in Start, for callCapture to call it in, and
// edits the windows in a task of its own, for editWindows.
type captureAgentPlugin struct {
	caller *capability.Caller
	kernel *kernel.Kernel
	// mutex guards edit, what the next windowEditEvent's task does.
	mutex sync.Mutex
	edit  func(manager *platform.WindowManager)
}

// windowEditEvent has captureAgentPlugin's task edit the windows.
type windowEditEvent struct{}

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

// callCapture calls render_capture with request on a goroutine of its own,
// as the broker does, and answers what it answers: stepping h until then
// when step is set, and stepping nothing otherwise. It fails the test when
// no answer comes within the harness's timeout.
func (p *captureAgentPlugin) callCapture(t *testing.T, h *rendertest.Harness, request render.CaptureRequest, step bool) (render.CaptureResponse, error) {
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
		if step {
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
// to pair a still with an inspection or a snapshot of the same moment.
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
	for _, said := range []string{"when their `interpolatedTick`s match", "the units `input_send` clicks in", "writes only the file you name"} {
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
				file, err := os.Open(path)
				if err != nil {
					t.Fatal(err)
				}
				picture, err := png.Decode(file)
				file.Close()
				if err != nil {
					t.Fatalf("the still is no PNG: %v", err)
				}
				if picture.Bounds() != image.Rect(0, 0, size.Width, size.Height) {
					t.Errorf("the still is %v, want %dx%d", picture.Bounds(), size.Width, size.Height)
				}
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

// A path that is not absolute, or does not end in .png, answers Unavailable
// before a frame is spent.
func TestAPathNotAbsoluteOrNotAPNGAnswersUnavailable(t *testing.T) {
	h := rendertest.NewHarness(t)
	agent := &captureAgentPlugin{}
	h.Spawn(nil, agent)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})

	for _, path := range []string{"still.png", filepath.Join(t.TempDir(), "still.jpg"), ""} {
		_, err := agent.callCapture(t, h, render.CaptureRequest{Path: path}, false)
		requireUnavailable(t, err, "is not an absolute path ending in .png")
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
	h := rendertest.NewHarness(t)
	agent := &captureAgentPlugin{}
	h.Spawn(nil, agent)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	h.Step()
	called := time.Now()

	_, err := agent.callCapture(t, h, render.CaptureRequest{Path: filepath.Join(t.TempDir(), "still.png")}, false)

	requireUnavailable(t, err, "no frame was rendered within 2.017s: the game may be paused, minimised, or not rendering")
	if waited := time.Since(called); waited < 2*time.Second {
		t.Errorf("render_capture gave up after %v, before its deadline", waited)
	}
}
