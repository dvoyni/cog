// Command steamcheck checks storefrontsteam against a real Steam, by hand, on
// Steam's test app 480: it opens a window through platformnative and
// wgpunative, prints the language and the player's name, and on a button each
// unlocks an achievement, sets a stat, shows and hides Steam's keyboard
// through platform, shows a store page, and opens a web page through
// platform. The steps in its README run it, built beside Steam's library:
//
//	go build -o DIRECTORY github.com/dvoyni/cog/plugins/storefrontsteam/cmd/steamcheck
//
// Usage:
//
//	steamcheck [-resetstats]
//
// With -resetstats, Steam clears the account's stats and achievements of app
// 480 as it opens. When Steam starts the app again through itself, it exits at
// once with no message and status 0.
package main

import (
	"errors"
	"flag"
	"fmt"
	"os"
	"os/signal"
	"runtime"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gamepad"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/storefront"
	"github.com/dvoyni/cog/plugins/storefrontsteam"
	"github.com/dvoyni/cog/plugins/storefrontsteam/cmd/steamcheck/plugin"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// workerCount is how many workers the kernel runs.
const workerCount = 2

// init keeps the main goroutine on the main thread, where windows are and
// the pinned jobs run.
func init() { runtime.LockOSThread() }

func main() {
	resetStats := flag.Bool("resetstats", false, "clear the account's stats and achievements of app 480 as Steam opens")
	flag.Parse()
	supervisor := kernel.NewSupervisor(&errorPrinter{})
	frames := metronome.Variable()
	frames.MinInterval = time.Second / 240
	configs := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{Tracks: []metronome.Track{
			metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)),
			metronome.NewTrack[gfx.RenderEvent]("render", frames),
		}},
		platformnative.PluginName: &platformnative.Config{MainWindow: platform.WindowEntry{Title: "steamcheck", Size: platform.Size{Width: 640, Height: 360}}},
		plugin.PluginName: &plugin.Config{Supervisor: supervisor, ResetStats: *resetStats},
	}
	_, err := supervisor.Spawn(configs, workerCount,
		metronome.NewPlugin(),
		platform.NewPlugin(),
		input.NewPlugin(),
		gfx.NewPlugin(),
		platformnative.NewPlugin(),
		wgpunative.NewPlugin(),
		gamepad.NewPlugin(),
		render.NewPlugin(),
		storefront.NewPlugin(),
		plugin.NewPlugin(),
	)
	if err != nil {
		if _, relaunching := errors.AsType[storefrontsteam.ErrRelaunching](err); relaunching {
			return // Steam starts the app again
		}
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
