//go:build (windows || linux || darwin) && (amd64 || arm64)

package host

import (
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// PluginName is the host plugin's name.
const PluginName kernel.PluginName = "host"

// Plugin is the host plugin. Its Init picks the window system it
// runs over, on Linux by the start order, and binds platform.WindowsSocket
// and input.KeyboardMouseSocket to that system's own window system and input
// source over the plugin, and platform.URLSocket to a URL opener of the
// system's own command, or on Android of its Java class, and
// platform.OperatingSystemSocket to the system it is built for; its Start
// and Stop start and stop the system on the main thread.
type Plugin struct {
	// system is the window system the plugin runs over, which every native
	// handle it gives names.
	system platform.WindowSystem
	// native is what the system's window system and input source share,
	// declared in the system's own file.
	native nativeState
}

// Config is the host plugin's part of the kernel's config, under
// PluginName. No environment variable overrides any of it.
type Config struct {
	// MainWindow is the window opened at start, through platform's
	// WindowManager like any other. The zero entry opens none.
	MainWindow platform.WindowEntry
	// LinuxWindowSystem forces X11 or Wayland on Linux, where a window system
	// forced but missing fails the spawn, naming it. Its zero value picks by
	// the start order. Windows, macOS and Android ignore it.
	LinuxWindowSystem LinuxWindowSystem
	// PlainLinuxDecorations keeps GTK out of the game on Wayland where the
	// compositor draws no decorations, so libdecor draws them with its Cairo
	// plugin rather than its GTK one.
	PlainLinuxDecorations bool
	// InputMethodTimeout is how long a key is held for an input method's
	// answer on Linux before it is reported as the IME never saw it. Zero
	// means 200 ms.
	InputMethodTimeout time.Duration
	// SessionEndTimeout is how long a logout, restart or shutdown is held on
	// Windows and macOS for the game to end, each of its windows sent a
	// forced close request, which a game's cancel only delays. Zero means
	// 5 s. Once its windows have closed, as they do when it terminates, or
	// the timeout has passed, the session proceeds, and on macOS AppKit ends
	// the process. On Android it is how long the activity's finishing that
	// the game did not ask for, such as a swipe from the recent apps, is held
	// for main.main to return, the window sent a forced close request, before
	// the process ends, though Android kills a removed task's process about
	// 1 s after its removal whatever the timeout.
	SessionEndTimeout time.Duration
}

// NewPlugin returns the host plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names platform, whose WindowManager Init opens the main window
// in. input must be listed too, before it or after, though it is none of its
// dependencies: Spawn panics when no plugin declares the socket Init binds.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName}
}

// Init picks the window system the plugin runs over: on Linux X11 or Wayland
// by Config.LinuxWindowSystem or the start order, failing the spawn with an
// error naming a window system forced but missing, or saying what is missing
// where neither exists, and on macOS failing it where AppKit does not load.
// It binds that system's window system to platform.WindowsSocket, its input
// source to input.KeyboardMouseSocket, a URL opener to platform.URLSocket and
// the system it is built for, with its version and device as read then, to
// platform.OperatingSystemSocket, registers the tasks that start and stop the system,
// pinned to the main thread, and opens Config.MainWindow in platform's
// WindowManager, which the first ProcessEvents run applies. A config of
// another type than *Config is a composition error, and panics.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	nativeConfig := kernel.PluginConfigOrDefault[Config](config)
	if err := bindSystem(configurator, p, nativeConfig); err != nil {
		return err
	}
	configurator.BindSocket(kernel.Fill[platform.URLSocket](urlOpener{}))
	configurator.BindSocket(kernel.Fill[platform.OperatingSystemSocket](makeOperatingSystem()))
	startTask := configurator.RegisterTask0(start(p))
	configurator.PinToMainThread(startTask)
	stopTask := configurator.RegisterTask0(stop(p))
	configurator.PinToMainThread(stopTask)
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event startEvent) (startEvent, kernel.JobHandle) {
		return startOnStart(ex, in, event, startTask)
	})
	configurator.InitResource(Handlers{
		StopSystem: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.StopWindowSystemEvent) (platform.StopWindowSystemEvent, kernel.JobHandle) {
			return stopOnStop(ex, in, event, stopTask)
		}),
	})
	if nativeConfig.MainWindow != (platform.WindowEntry{}) {
		manager, _ := configurator.Resource[*platform.WindowManager]()
		manager.Open(nativeConfig.MainWindow)
	}
	return nil
}

// Start publishes startEvent, whose job starts the system on the main thread
// as the kernel goes live.
func (*Plugin) Start(k *kernel.Kernel) error {
	k.Publish(startEvent{})
	return nil
}

// Stop does nothing: Handlers.StopSystem stops the system on the main thread
// on platform.StopWindowSystemEvent, which platform's Stop publishes after
// it, once what other plugins made over the windows' native handles, such as
// gfx's surfaces, is released.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing: the system was stopped by Handlers.StopSystem's job.
func (*Plugin) Destroy() error { return nil }
