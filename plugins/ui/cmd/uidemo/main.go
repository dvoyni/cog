// Command uidemo shows ui's features by hand, a screen for each, in a window that
// stays open until it is closed. The hand check in docs/handcheck.md runs it:
//
//	go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen panels
package main

import (
	"flag"
	"fmt"
	"os"
	"runtime"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/gamepad"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/cmd/uidemo/plugin"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// init keeps the main goroutine on the main thread, where windows are.
func init() { runtime.LockOSThread() }

func main() {
	screen := flag.String("screen", "", "the screen to show, empty for the first")
	flag.Parse()
	vsync := metronome.Variable()
	vsync.MinInterval = time.Second / 240
	vsync.MaxDelta = 250 * time.Millisecond

	supervisor := kernel.NewSupervisor(nil)
	configs := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{Tracks: []metronome.Track{
			metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)),
			metronome.NewTrack[gfx.RenderEvent]("render", vsync),
		}},
		platformnative.PluginName: &platformnative.Config{
			MainWindow: platform.WindowEntry{Title: "uidemo", Size: platform.Size{Width: 960, Height: 640}},
		},
		plugin.PluginName: &plugin.Config{Supervisor: supervisor, Screen: *screen},
	}
	if _, err := supervisor.Spawn(configs, runtime.GOMAXPROCS(0),
		metronome.NewPlugin(),
		platform.NewPlugin(),
		input.NewPlugin(),
		gamepad.NewPlugin(),
		gfx.NewPlugin(),
		platformnative.NewPlugin(),
		wgpunative.NewPlugin(),
		render.NewPlugin(),
		canvas.NewPlugin(),
		ui.NewPlugin[plugin.ElementID](),
		plugin.NewPlugin(),
	); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	for supervisor.WaitMainThread() {
		supervisor.TickMainThread()
	}
}
