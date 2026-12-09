// Command printgamepads prints what the machine's gamepads do, as a game reads
// it from input, until it is interrupted. It opens no window. The hand check in
// docs/handcheck.md runs it:
//
//	go run github.com/dvoyni/cog/plugins/gamepad/cmd/printgamepads
package main

import (
	"fmt"
	"os"
	"os/signal"
	"runtime"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gamepad"
	"github.com/dvoyni/cog/plugins/gamepad/cmd/printgamepads/plugin"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
)

// init keeps the main goroutine on the main thread, where ProcessInput runs.
func init() { runtime.LockOSThread() }

func main() {
	supervisor := kernel.NewSupervisor(nil)
	configs := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{
			Tracks: []metronome.Track{metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60))},
		},
	}
	if _, err := supervisor.Spawn(configs, 2, platform.NewPlugin(), metronome.NewPlugin(), input.NewPlugin(), gamepad.NewPlugin(), plugin.NewPlugin()); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	fmt.Println("reading gamepads, with no window; Ctrl+C ends it")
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
