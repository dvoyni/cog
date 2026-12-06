//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// startOnStart handles startEvent: after in, it schedules startTask, and
// returns its job.
func startOnStart(ex *kernel.Executor, in kernel.JobHandle, event startEvent, startTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (startEvent, kernel.JobHandle) {
	return event, ex.Schedule(startTask, kernel.NoArg{}, in).Handle()
}

// start answers the body of the task Start schedules, on the main thread: it
// starts p's system, logging why it could not. It is a closure over the
// plugin, since platform and input call its sockets outside the kernel's
// locks, so what the system holds is the plugin's and no resource.
func start(p *Plugin) func(*kernel.Kernel, kernel.NoArg) kernel.NoResult {
	return func(k *kernel.Kernel, _ kernel.NoArg) kernel.NoResult {
		if err := startSystem(p); err != nil {
			k.Logger().LogErr(err)
		}
		return kernel.NoResult{}
	}
}

// stopOnStop handles platform.StopWindowSystemEvent: after in, which follows
// the release of what other plugins made over the windows' native handles, it
// schedules stopTask, and returns its job.
func stopOnStop(ex *kernel.Executor, in kernel.JobHandle, event platform.StopWindowSystemEvent, stopTask *kernel.Task[kernel.NoArg, kernel.NoResult]) (platform.StopWindowSystemEvent, kernel.JobHandle) {
	return event, ex.Schedule(stopTask, kernel.NoArg{}, in).Handle()
}

// stop answers the body of the task Handlers.StopSystem schedules, on the main thread: it
// stops p's system. It is a closure over the plugin, as start is.
func stop(p *Plugin) func(*kernel.Kernel, kernel.NoArg) kernel.NoResult {
	return func(*kernel.Kernel, kernel.NoArg) kernel.NoResult {
		stopSystem(p)
		return kernel.NoResult{}
	}
}
