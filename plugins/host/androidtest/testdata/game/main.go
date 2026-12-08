// Command game is androidtest's test game, which its tests ship to an
// Android device with cogship and drive over adb. It opens host's window,
// draws through wgpunative, prints a line for each event platform and input
// publish, and acts on a few keys, as its plugin says. It prints "game
// started" before its kernel spawns and "game ended" as main.main returns.
package main

import (
	"fmt"
	"os"
	"runtime"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/host/androidtest/testdata/game/plugin"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// init keeps the main goroutine on the main thread, where windows are.
func init() { runtime.LockOSThread() }

func main() {
	fmt.Println("game started")
	supervisor := kernel.NewSupervisor(nil)
	configs := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{Tracks: []metronome.Track{
			metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)),
			metronome.NewTrack[gfx.RenderEvent]("render", metronome.Variable()),
		}},
		host.PluginName: &host.Config{
			MainWindow: platform.WindowEntry{Title: "androidtest", Size: platform.Size{Width: 960, Height: 640}},
		},
	}
	if _, err := supervisor.Spawn(configs, runtime.GOMAXPROCS(0),
		metronome.NewPlugin(),
		platform.NewPlugin(),
		input.NewPlugin(),
		gfx.NewPlugin(),
		host.NewPlugin(),
		wgpunative.NewPlugin(),
		plugin.NewPlugin(),
	); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	for supervisor.WaitMainThread() {
		supervisor.TickMainThread()
	}
	fmt.Println("game ended")
}
