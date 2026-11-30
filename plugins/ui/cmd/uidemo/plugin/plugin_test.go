package plugin_test

import (
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui/cmd/uidemo/plugin"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// configuredPlugin is the demo's plugin, initialized with a config in place of the
// kernel's, which the harness fills for its own plugins alone. initError takes what
// Init answered.
type configuredPlugin struct {
	*plugin.Plugin
	config    *plugin.Config
	initError *error
}

func (p configuredPlugin) Init(configurator *kernel.Configurator, _ any) error {
	err := p.Plugin.Init(configurator, p.config)
	if p.initError != nil {
		*p.initError = err
		return nil
	}
	return err
}

func TestEachScreenShowsWithNoReport(t *testing.T) {
	for _, screen := range []string{"", "panels", "images", "states", "labels", "buttons", "focus"} {
		t.Run(screen, func(t *testing.T) {
			h := uitest.NewHarness[plugin.ElementID](t)
			h.Spawn(nil, nil, nil, configuredPlugin{Plugin: plugin.NewPlugin(), config: &plugin.Config{Screen: screen}})
			h.OpenWindow(platform.Size{Width: 960, Height: 640})

			h.Step()
			h.Step()

			frames := h.Frames()
			cameras := frames[len(frames)-1].Cameras
			if len(cameras) == 0 || len(cameras[len(cameras)-1].Batches) == 0 {
				t.Errorf("the screen was drawn through %+v, want entries drawn", cameras)
			}
		})
	}
}

func TestAScreenThereIsNotFailsInit(t *testing.T) {
	var initError error
	h := uitest.NewHarness[plugin.ElementID](t)
	h.Spawn(nil, nil, nil, configuredPlugin{Plugin: plugin.NewPlugin(), config: &plugin.Config{Screen: "no such"}, initError: &initError})

	if initError == nil {
		t.Error("Init answered no error")
	}
}

func TestTheButtonsScreenShowsAClickAtOnce(t *testing.T) {
	h := uitest.NewHarness[plugin.ElementID](t)
	h.Spawn(nil, nil, nil, configuredPlugin{Plugin: plugin.NewPlugin(), config: &plugin.Config{Screen: "buttons"}})
	h.OpenWindow(platform.Size{Width: 960, Height: 640})
	h.Step()
	countBefore := countDrawnEntries(h)
	h.Click(1)

	h.Step()

	// What was told is listed at once.
	if count := countDrawnEntries(h); count <= countBefore {
		t.Errorf("the frame of the click drew %d entries, and the one before %d", count, countBefore)
	}
}

// The button that focuses a cell is clicked, and the keyboard's arrow moves focus on.
func TestTheFocusScreenMovesFocusByAKey(t *testing.T) {
	h := uitest.NewHarness[plugin.ElementID](t)
	h.Spawn(nil, nil, nil, configuredPlugin{Plugin: plugin.NewPlugin(), config: &plugin.Config{Screen: "focus"}})
	window := h.OpenWindow(platform.Size{Width: 960, Height: 640})
	h.Step()
	h.Click(130)
	h.Step()
	if id, found := h.Focused(window); !found || id != 100 {
		t.Fatalf("%d has focus (there is one: %v), want the first cell", id, found)
	}

	for range 2 {
		h.KeyboardMouse().PressKey(window, input.KeyDown)
		h.KeyboardMouse().ReleaseKey(window, input.KeyDown)
		h.Step()
	}

	// The first press only shows focus.
	if id, _ := h.Focused(window); id != 103 {
		t.Errorf("%d has focus, want the cell under the first", id)
	}
	h.Click(131)
	h.Step()
	if id, found := h.Focused(window); found {
		t.Errorf("%d has focus, cleared", id)
	}
}

// countDrawnEntries answers how many entries the last frame drew.
func countDrawnEntries(h *uitest.Harness[plugin.ElementID]) int {
	count := 0
	frames := h.Frames()
	for _, camera := range frames[len(frames)-1].Cameras {
		for _, batch := range camera.Batches {
			count += len(batch.Entries)
		}
	}
	return count
}
