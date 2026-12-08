//go:build windows || linux || darwin

package steamworkshop

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/storefront"
)

// PluginName is the steamworkshop plugin's name.
const PluginName kernel.PluginName = "steamworkshop"

// Config is the steamworkshop plugin's part of the kernel's config, under
// PluginName: what it opens Steam with.
type Config struct {
	// AppID is the game's Steam app id, which may not be zero. A release
	// build started outside Steam is started again through Steam under it.
	// A process is one Steam app: once Steam is open, every later kernel's
	// plugin must be given the same AppID.
	AppID uint32
	// ResetStats clears every stat and achievement the Steam account holds
	// for the game when Steam opens. It is for development: run it together
	// with wiping the game's own records, or the game sends everything again
	// on the same start. It acts only in the Init that opens Steam, so a
	// later kernel does not wipe what an earlier one unlocked.
	ResetStats bool
	// LibraryDir is a folder holding Steam's library, looked in before any
	// other place, to which Init joins the library's file name for the
	// system: steam_api64.dll on Windows, libsteam_api.so on Linux,
	// libsteam_api.dylib on macOS. Empty means the shipped places alone:
	// beside the executable, or in a .app's Contents/Frameworks, and then the
	// copy embedded in the build.
	LibraryDir string
}

// Plugin opens Steam and binds storefront's BackendSocket to a backend over
// it, and platform's OnScreenKeyboardSocket and URLSocket to Steam's
// keyboard and overlay, wrapping what was bound before. It installs no
// resource, publishes nothing and subscribes to nothing.
type Plugin struct {
	// loadSteamAPI loads Steam's library, looking in the folder it is given
	// first, and binds its functions: loadAPI, or a test's fake Steam.
	loadSteamAPI func(libraryDir string) (*api, error)
	// replacedURLOpener is what platform's URLSocket was bound to before the
	// plugin's URL opener, which hands it what the overlay does not take:
	// host's, or nil when nothing was. The kernel sets it, calling the
	// plugin's binding, once every Init has run.
	replacedURLOpener platform.URLSocket
}

// NewPlugin returns the steamworkshop plugin.
func NewPlugin() *Plugin { return &Plugin{loadSteamAPI: loadAPI} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none: the sockets it binds resolve once every Init has
// run, wherever it is listed. It is listed after host, whose URL opener its
// own wraps: listed before it, host's binding refuses the socket bound
// before, and Spawn panics naming both.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init opens Steam and binds storefront's BackendSocket to a backend over it
// with kernel.Fill, refusing another backend bound before. Steam opens here,
// so that it is open before any plugin's Start creates the graphics device
// and its overlay can hook the device: every Init runs before any Start.
//
// It loads Steam's library, binds its functions, asks Steam whether it must
// start the game again, and opens Steam, in that order. It loads the library
// by its absolute path, never by name, from the first place that holds it:
// Config.LibraryDir, if set; beside the executable, symlinks resolved, or in
// Contents/Frameworks when the executable is in a .app; and the copy embedded
// in the build, written once to os.UserCacheDir()/cog/steam_api-1.65-<hash>/.
// A build tagged nolibraries embeds no copy. Then:
//
//   - When Steam starts the game again, it answers ErrRelaunching, opens
//     nothing and binds nothing, and Spawn fails with it.
//   - When the library is in no place, as a redist.ErrNotFound naming every
//     folder looked in, or does not load or lacks a function, or Steam does
//     not open, it binds a backend that accepts everything and sends it
//     nowhere, as storefront's headless backend does, and answers no error:
//     that backend's first Update answers ErrUnavailable, and later ones nil.
//
// It binds platform's OnScreenKeyboardSocket to Steam's floating keyboard,
// dropping what was bound before, and platform's URLSocket to a URL opener
// over Steam's overlay, which hands what the overlay does not take to what
// was bound before, host's URL opener. Neither holds Steam: each reaches the
// process's at each call, and opens nothing in Steam while it is not open.
//
// Steam is the process's, opened once and shared by every kernel in it, at
// once or one after another. The Init that opens Steam opens it with its
// config, and every later one binds a backend over that same Steam, without
// loading or asking anything again: its ResetStats does nothing, and an
// AppID other than the one Steam opened for panics. While Steam is not open,
// because the last attempt could not reach it or Steam was relaunching the
// game, each Init tries again, and each backend that could not reach Steam
// says so from its own first Update.
//
// A zero Config.AppID, or a config of another type than *Config, is a
// composition error, and panics. It never logs, and SteamAPI_Shutdown is
// never called: a backend's Close does nothing, and Steam stays open until
// the process ends, so after one kernel's backend closes every other one
// still reaches Steam.
//
// One package mutex is held by Init while it opens Steam and through every
// call to Steam the plugin's backend, keyboard and URL opener make, so the
// calls of every kernel in the process, Language and PlayerName among them,
// reach Steam one at a time.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	if pluginConfig.AppID == 0 {
		panic("steamworkshop: Config.AppID is zero")
	}
	backend, err := openBackend(p, *pluginConfig)
	if err != nil {
		return err
	}
	configurator.BindSocket(kernel.Fill[storefront.BackendSocket](backend))
	configurator.BindSocket(func(platform.OnScreenKeyboardSocket, bool, bool) platform.OnScreenKeyboardSocket {
		return onScreenKeyboard{}
	})
	configurator.BindSocket(func(replaced platform.URLSocket, _, _ bool) platform.URLSocket {
		p.replacedURLOpener = replaced
		return urlOpener{plugin: p}
	})
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing: storefront makes the last upload and closes the
// backend, and Steam stays open for the process.
func (*Plugin) Destroy() error { return nil }
