//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3

import (
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3/internal/sdl"
	redist "github.com/dvoyni/cog/redist/sdl3"
)

// PluginName is the sdl3 plugin's name.
const PluginName kernel.PluginName = "sdl3"

// Plugin is the sdl3 plugin. Its Init loads SDL3 and binds
// platform.WindowsSocket to a window system of its own over the plugin,
// which holds the windows it opened and what its next Pump reports,
// input.KeyboardMouseSocket to an input source over it, which holds what the
// Pumps polled for it, and platform.URLSocket to a URL opener of the system's
// own command; its Start and Stop start and stop SDL's video on the main
// thread.
type Plugin struct {
	// windows is every window the window system opened and has not closed,
	// in the order they opened.
	windows []openedWindow
	// changes is what the window system's next Pump reports first, in the
	// order it happened.
	changes []platform.WindowChange
	// inputChanges is what the input source's next AppendChanges reports, in
	// the order SDL queued it, and inputCollected whether AppendChanges was
	// ever called.
	inputChanges   []input.Change
	inputCollected bool
	// modifiers are those of the last key event reported, which the mouse's
	// buttons and scrolls carry.
	modifiers input.Modifiers
	// pointerOver is the ID of the window open the pointer last entered and
	// has not left, 0 for none.
	pointerOver sdl.WindowID
	// cursors is SDL's system cursor of each cursor shape asked since SDL
	// started, 0 for one not asked and for the default shape, whose cursor
	// is SDL's own.
	cursors [len(systemCursors)]sdl.Cursor
}

// Config is the sdl3 plugin's part of the kernel's config, under PluginName.
type Config struct {
	// LibraryDir is the folder SDL3 is loaded from, the plugin joining the
	// system's file name to it: SDL3.dll, libSDL3.so.0 or
	// SDL3.framework/SDL3. Empty, or a folder without it, loads the copy
	// beside the executable, or in a .app's Contents/Frameworks, or else the
	// copy the build embeds, written once to the user's cache folder; a build
	// tagged nolibraries embeds none.
	LibraryDir string
	// MainWindow is the window opened at start, through platform's
	// WindowManager like any other. The zero entry opens none.
	MainWindow platform.WindowEntry
}

// NewPlugin returns the sdl3 plugin.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names platform, whose WindowManager Init opens the main window
// in. input must be listed too, before it or after, though it is none of its
// dependencies: Spawn panics when no plugin declares the socket Init binds.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName}
}

// Init loads SDL3, once for the process, from where Config.LibraryDir says,
// and fails the spawn with an error naming the file when it finds none, when
// the file is an SDL other than 3 or older than 3.4.22, or when another file
// is already loaded. It binds a window system to platform.WindowsSocket, an
// input source to input.KeyboardMouseSocket and a URL opener to
// platform.URLSocket, registers the tasks that start SDL's video and stop
// SDL, pinned to the main thread, the second scheduled by Handlers.QuitSDL,
// which it installs, and opens Config.MainWindow in platform's
// WindowManager, which the first ProcessEvents run applies. A config of
// another type than *Config is a composition error, and panics.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	sdl3Config := kernel.PluginConfigOrDefault[Config](config)
	path, err := redist.Find(sdl3Config.LibraryDir)
	if err != nil {
		return fmt.Errorf("sdl3: %w", err)
	}
	if err := sdl.Load(path); err != nil {
		return err
	}
	windows := windowSystem{plugin: p}
	configurator.BindSocket[platform.WindowsSocket](windows)
	configurator.BindSocket[input.KeyboardMouseSocket](inputSource{plugin: p})
	configurator.BindSocket[platform.URLSocket](urlOpener{})
	startTask := configurator.RegisterTask0(startSDL)
	configurator.PinToMainThread(startTask)
	quitTask := configurator.RegisterTask0(quitSDL(windows))
	configurator.PinToMainThread(quitTask)
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event startEvent) (startEvent, kernel.JobHandle) {
		return startSDLOnStart(ex, in, event, startTask)
	})
	configurator.InitResource(Handlers{
		QuitSDL: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.StopWindowSystemEvent) (platform.StopWindowSystemEvent, kernel.JobHandle) {
			return quitSDLOnStop(ex, in, event, quitTask)
		}),
	})
	if sdl3Config.MainWindow != (platform.WindowEntry{}) {
		manager, _ := configurator.Resource[*platform.WindowManager]()
		manager.Open(sdl3Config.MainWindow)
	}
	return nil
}

// Start publishes startEvent, whose job starts SDL's video on the main
// thread as the kernel goes live.
func (*Plugin) Start(k *kernel.Kernel) error {
	k.Publish(startEvent{})
	return nil
}

// Stop does nothing: Handlers.QuitSDL destroys the windows still open and
// stops SDL on the main thread on platform.StopWindowSystemEvent, which
// platform's Stop publishes after it, once what other plugins made over the
// windows' native handles is released.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing: SDL3 stays loaded for the process.
func (*Plugin) Destroy() error { return nil }
