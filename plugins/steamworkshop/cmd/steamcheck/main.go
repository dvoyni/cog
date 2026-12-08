// Command steamcheck checks steamworkshop against a real Steam, by hand, on
// Steam's test app 480: it lists the steamworkshop plugin after host, opens a
// window through host and wgpunative, prints the language and the player's name, and on a button each
// unlocks an achievement, sets a stat, shows and hides Steam's keyboard
// through platform, shows a store page, and opens a web page through
// platform. The steps in its README run it, built beside Steam's library:
//
//	go build -o DIRECTORY github.com/dvoyni/cog/plugins/steamworkshop/cmd/steamcheck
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
	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/steamworkshop"
	"github.com/dvoyni/cog/plugins/steamworkshop/cmd/steamcheck/plugin"
	"github.com/dvoyni/cog/plugins/storefront"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// workerCount is how many workers the kernel runs.
const workerCount = 2

// steamTestAppID is Spacewar, the app Steam gives every developer to test
// with, which any Steam account may run.
const steamTestAppID = 480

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
		host.PluginName:          &host.Config{MainWindow: platform.WindowEntry{Title: "steamcheck", Size: platform.Size{Width: 640, Height: 360}}},
		steamworkshop.PluginName: &steamworkshop.Config{AppID: steamTestAppID, ResetStats: *resetStats},
		plugin.PluginName:        &plugin.Config{Supervisor: supervisor},
	}
	_, err := supervisor.Spawn(configs, workerCount,
		metronome.NewPlugin(),
		platform.NewPlugin(),
		input.NewPlugin(),
		gfx.NewPlugin(),
		host.NewPlugin(),
		steamworkshop.NewPlugin(),
		wgpunative.NewPlugin(),
		gamepad.NewPlugin(),
		render.NewPlugin(),
		storefront.NewPlugin(),
		plugin.NewPlugin(),
	)
	if err != nil {
		if _, relaunching := errors.AsType[steamworkshop.ErrRelaunching](err); relaunching {
			return // Steam starts the app again
		}
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	interrupted := make(chan os.Signal, 1)
	signal.Notify(interrupted, os.Interrupt)
	go func() {
		<-interrupted
		supervisor.Terminate()
	}()
	for supervisor.WaitMainThread() {
		supervisor.TickMainThread()
	}
}
