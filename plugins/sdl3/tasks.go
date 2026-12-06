//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3

import (
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3/internal/sdl"
)

// startSDLOnStart handles startEvent: after in, it schedules startTask, and
// returns its job.
func startSDLOnStart(ex *kernel.Executor, in kernel.JobHandle, event startEvent, startTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (startEvent, kernel.JobHandle) {
	return event, ex.Schedule(startTask, kernel.NoArg{}, in).Handle()
}

// startSDL starts SDL's video, on the main thread, logging why it could not.
func startSDL(k *kernel.Kernel, _ kernel.NoArg) kernel.NoResult {
	if err := startVideo(); err != nil {
		k.Logger().LogErr(err)
	}
	return kernel.NoResult{}
}

// startVideo starts SDL's video, unless it is started, with SDL's signal
// handlers off, which would take Go's, and its quit at the last window's
// close off, since closing a window is the application's. It runs on the
// main thread: from startSDL, and from the window system's Open, should a
// ProcessEvents run scheduled before Start's job open a window first.
func startVideo() error {
	if sdl.WasInit(sdl.InitVideo) != 0 {
		return nil
	}
	sdl.SetHint(sdl.HintNoSignalHandlers, "1")
	sdl.SetHint(sdl.HintQuitOnLastWindowClose, "0")
	if !sdl.Init(sdl.InitVideo) {
		return fmt.Errorf("sdl3: starting SDL's video: %s", sdl.GetError())
	}
	return nil
}

// quitSDLOnStop handles platform.StopWindowSystemEvent: after in, which
// follows the release of what other plugins made over the windows' native
// handles, it schedules quitTask, and returns its job.
func quitSDLOnStop(ex *kernel.Executor, in kernel.JobHandle, event platform.StopWindowSystemEvent, quitTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (platform.StopWindowSystemEvent, kernel.JobHandle) {
	return event, ex.Schedule(quitTask, kernel.NoArg{}, in).Handle()
}

// quitSDL answers the body of the task Stop schedules, on the main thread:
// it destroys every window windows has open, each Metal view before its
// window, forgetting them, what the next Pump and AppendChanges would have
// reported, the window the pointer is over and the cursors SDL made, then
// stops SDL, which destroys those cursors. It is a closure over the window
// system, since platform opens and closes those windows through the socket,
// outside the kernel's locks, so they are the plugin's and no resource.
func quitSDL(windows windowSystem) func(*kernel.Kernel, kernel.NoArg) kernel.NoResult {
	return func(*kernel.Kernel, kernel.NoArg) kernel.NoResult {
		for _, opened := range windows.plugin.windows {
			destroy(opened)
		}
		windows.plugin.windows = windows.plugin.windows[:0]
		windows.plugin.changes = windows.plugin.changes[:0]
		windows.plugin.inputChanges = windows.plugin.inputChanges[:0]
		windows.plugin.pointerOver = 0
		clear(windows.plugin.cursors[:])
		sdl.Quit()
		return kernel.NoResult{}
	}
}
