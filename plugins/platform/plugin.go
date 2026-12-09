package platform

import (
	"fmt"
	"io/fs"

	"github.com/dvoyni/cog/kernel"
)

// PluginName is platform's plugin name.
const PluginName kernel.PluginName = "platform"

// Plugin is platform: it declares the sockets the window implementation, the
// writable filesystem, the read mounts, the on-screen keyboard, the URL
// opener and the operating system are bound to, installs the FS resource
// over the files, Values, the WindowManager, the OnScreenKeyboard resource,
// the URLOpener, the OperatingSystem and Tasks,
// registers ProcessEvents, and flushes the values when a window closes.
type Plugin struct {
	// fileSystem is the FS resource, kept for Start to check its read
	// mounts.
	fileSystem *fileSystem
}

// Config is platform's part of the kernel's config, under PluginName. Where
// windows come from is the implementing plugins' Config, and where files
// come from the adapters the application binds.
type Config struct {
	// ValuesFile is the file in FS the values are kept in; empty is
	// DefaultValuesFile.
	ValuesFile string
	// AllowDeviceSleep lets the device's display sleep, and its screensaver
	// start, after the system's idle timeout while the game runs, as for any
	// app. By default the DeviceSleepSocket bound keeps the device awake from
	// the first ProcessEvents on, as a game is often watched untouched.
	AllowDeviceSleep bool
}

// NewPlugin returns platform.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies answers none: platform reads no other plugin's resource;
// the implementations it needs come through its sockets.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init declares the optional exclusive sockets of the window implementation,
// the device's sleep, the writable filesystem, the on-screen keyboard, the URL
// opener and the operating system, and the optional socket of the read mounts, installs the
// FS resource, *Values, *WindowManager, the OnScreenKeyboard resource,
// URLOpener, OperatingSystem and Tasks, and
// subscribes to WindowClosedEvent to flush the
// values, its Sub kept in the Handlers resource, and to an event of its own
// that Stop publishes. ProcessEvents is registered
// pinned to the main thread and scheduled nowhere. A config of another type
// than *Config is a composition error, and panics; the kernel reports a
// socket bound wrongly.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	valuesFile := pluginConfig.ValuesFile
	if valuesFile == "" {
		valuesFile = DefaultValuesFile
	}
	p.fileSystem = &fileSystem{
		writable: configurator.DeclareExclusiveSocket[WriteFSSocket](true),
		mounts:   configurator.DeclareSocket[ReadMountSocket](true),
	}
	configurator.InitResource[FS](p.fileSystem)
	configurator.InitResource(&Values{file: valuesFile})
	flushOnClose := configurator.RegisterTask2(flushValues)
	configurator.InitResource(Handlers{
		FlushValues: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event WindowClosedEvent) (WindowClosedEvent, kernel.JobHandle) {
			return event, ex.Schedule(flushOnClose, kernel.NoArg{}, in).Handle()
		}),
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event stopEvent) (stopEvent, kernel.JobHandle) {
		_, released := ex.Publish(in, ReleaseNativeHandlesEvent{})
		_, stopped := ex.Publish(released, StopWindowSystemEvent{})
		return event, stopped
	})
	configurator.InitResource(&WindowManager{})
	configurator.InitResource(urlOpener{socket: configurator.DeclareExclusiveSocket[URLSocket](true)})
	configurator.InitResource(operatingSystem{socket: configurator.DeclareExclusiveSocket[OperatingSystemSocket](true)})
	configurator.InitResource(&eventProcessor{
		windows:            configurator.DeclareExclusiveSocket[WindowsSocket](true),
		deviceSleep:        configurator.DeclareExclusiveSocket[DeviceSleepSocket](true),
		deviceSleepAllowed: pluginConfig.AllowDeviceSleep,
	})
	configurator.InitResource[OnScreenKeyboard](&boundOnScreenKeyboard{
		keyboard: configurator.DeclareExclusiveSocket[OnScreenKeyboardSocket](true),
	})
	tasks := Tasks{ProcessEvents: configurator.RegisterTask2(processEvents)}
	configurator.PinToMainThread(tasks.ProcessEvents)
	configurator.InitResource(tasks)
	return nil
}

// Start checks the read mounts bound: one without an FS, or with a prefix
// that is no valid path or is the root, is a composition error, and panics.
func (p *Plugin) Start(*kernel.Kernel) error {
	for _, mount := range p.fileSystem.mounts.GetAll() {
		switch {
		case mount.FS == nil:
			panic(fmt.Sprintf("platform: a read mount at priority %d has no FS", mount.Priority))
		case mount.Prefix != "" && (!fs.ValidPath(mount.Prefix) || mount.Prefix == "."):
			panic(fmt.Sprintf("platform: a read mount's prefix %q is no valid path below the root", mount.Prefix))
		}
	}
	return nil
}

// Stop publishes ReleaseNativeHandlesEvent and then, after its handlers' jobs,
// StopWindowSystemEvent, through an event of its own, so what plugins made
// over windows' native handles is released before the window system's plugin
// stops, closing the display they were made on, whichever of them is listed
// first.
func (*Plugin) Stop(k *kernel.Kernel) error {
	k.Publish(stopEvent{})
	return nil
}

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
