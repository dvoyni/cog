// Command mcpcheck checks mcp's tools against a real game, by hand: it opens a
// window through platformnative and wgpunative with ui, canvas, sfx, an ecs
// world, input and metronome with the tracks update and render, lists mcp
// last, and keeps the window open until it is closed. The steps in its README
// run it:
//
//	go run github.com/dvoyni/cog/plugins/mcp/cmd/mcpcheck
//
// It prints the URL an agent attaches to, mcp's default,
// http://127.0.0.1:7654/mcp.
package main

import (
	"fmt"
	"os"
	"os/signal"
	"reflect"
	"runtime"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ecs"
	"github.com/dvoyni/cog/plugins/gamepad"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/mcp"
	"github.com/dvoyni/cog/plugins/mcp/cmd/mcpcheck/plugin"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/otosound"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/sfx"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// init keeps the main goroutine on the main thread, where windows are.
func init() { runtime.LockOSThread() }

func main() {
	vsync := metronome.Variable()
	vsync.MinInterval = time.Second / 240
	vsync.MaxDelta = 250 * time.Millisecond
	// Each frame's interpolated tick is update's, so a capture and an
	// inspection pair with metronome_time's update tick.
	vsync.InterpolateAgainst = reflect.TypeFor[metronome.UpdateEvent]()

	supervisor := kernel.NewSupervisor(&errorPrinter{})
	configs := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{Tracks: []metronome.Track{
			metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)),
			metronome.NewTrack[gfx.RenderEvent]("render", vsync),
		}},
		platformnative.PluginName: &platformnative.Config{
			MainWindow: platform.WindowEntry{Title: "mcpcheck", Size: platform.Size{Width: 640, Height: 360}},
		},
		plugin.PluginName: &plugin.Config{Supervisor: supervisor},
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
		sfx.NewPlugin(),
		otosound.NewPlugin(),
		ecs.NewPlugin(),
		plugin.NewPlugin(),
		mcp.NewPlugin(),
	); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	interrupted := make(chan os.Signal, 1)
	signal.Notify(interrupted, os.Interrupt)
	go func() {
		<-interrupted
		supervisor.Quit()
	}()
	for supervisor.WaitMainThread() {
		supervisor.TickMainThread()
	}
}
