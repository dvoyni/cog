//go:build windows || linux || darwin

package storefrontsteam

import (
	"bytes"
	"fmt"

	"github.com/dvoyni/cog/libs/desktop"
	"github.com/dvoyni/cog/plugins/storefront"
	"github.com/dvoyni/cog/plugins/storefront/headless"
)

// Config is what NewBackend opens Steam with, a plain value given to it.
type Config struct {
	// AppID is the game's Steam app id, which may not be zero. A release
	// build started outside Steam is started again through Steam under it.
	// A process is one Steam app: once Steam is open, every later NewBackend
	// must give the same AppID.
	AppID uint32
	// ResetStats clears every stat and achievement the Steam account holds
	// for the game when Steam opens. It is for development: run it together
	// with wiping the game's own records, or the game sends everything again
	// on the same start. It acts only in the NewBackend that opens Steam, so
	// a later kernel does not wipe what an earlier one unlocked.
	ResetStats bool
	// LibraryDir is a folder holding Steam's library, looked in before any
	// other place, to which NewBackend joins the library's file name for the
	// system: steam_api64.dll on Windows, libsteam_api.so on Linux,
	// libsteam_api.dylib on macOS. Empty means the shipped places alone:
	// beside the executable, or in a .app's Contents/Frameworks, and then the
	// copy embedded in the build.
	LibraryDir string
}

// NewBackend opens Steam and answers a backend over it, which the game's
// plugin binds in its Init with
// configurator.BindSocket[storefront.BackendSocket]. Steam opens here, so
// that it is open before any plugin's Start creates the graphics device and
// its overlay can hook the device: wherever the game's plugin is listed,
// every Init runs before any Start.
//
// It loads Steam's library, binds its functions, asks Steam whether it must
// start the game again, and opens Steam, in that order. It loads the library
// by its absolute path, never by name, from the first place that holds it:
// config.LibraryDir, if set; beside the executable, symlinks resolved, or in
// Contents/Frameworks when the executable is in a .app; and the copy embedded
// in the build, written once to os.UserCacheDir()/cog/steam_api-1.65-<hash>/.
// A build tagged nolibraries embeds no copy. Then:
//
//   - When Steam starts the game again, it answers ErrRelaunching and opens
//     nothing.
//   - When the library is in no place, as a redist.ErrNotFound naming every
//     folder looked in, or does not load or lacks a function, or Steam does
//     not open, it answers a backend that accepts everything and sends it
//     nowhere, as storefront's headless backend does, and no error: that
//     backend's first Update answers ErrUnavailable, and later ones nil.
//
// Steam is the process's, opened once and shared by every kernel in it, at
// once or one after another. The NewBackend that opens Steam opens it with
// its config, and every later one answers a backend over that same Steam,
// without loading or asking anything again: its ResetStats does nothing, and
// an AppID other than the one Steam opened for panics. While Steam is not
// open, because the last attempt could not reach it or Steam was relaunching
// the game, each NewBackend tries again, and each backend that could not
// reach Steam says so from its own first Update.
//
// A zero config.AppID panics. It never logs, and SteamAPI_Shutdown is never
// called: a backend's Close does nothing, and Steam stays open until the
// process ends, so after one backend's Close every other one still reaches
// Steam.
//
// One package mutex is held by NewBackend and through every call a backend
// over Steam makes, so the calls of every kernel in the process, Language
// and PlayerName among them, reach Steam one at a time.
func NewBackend(config Config) (storefront.BackendSocket, error) {
	if config.AppID == 0 {
		panic("storefrontsteam: NewBackend with a zero Config.AppID")
	}
	return openBackend(config, func() (*api, error) { return loadAPI(config.LibraryDir) }, desktop.OpenURL)
}

// openBackend is NewBackend over the api loadSteamAPI answers, its backend
// falling back to the URL opener over openURLWith, which asks the system, so
// that a test opens a fake Steam. It answers a backend over processSteam when
// Steam is open, and calls loadSteamAPI and opens Steam otherwise.
func openBackend(config Config, loadSteamAPI func() (*api, error), openURLWith func(url string) error) (storefront.BackendSocket, error) {
	opener := urlOpener{openURL: openURLWith}
	steamMutex.Lock()
	defer steamMutex.Unlock()
	if processSteam != nil {
		if config.AppID != processSteam.appID {
			panic(fmt.Sprintf("storefrontsteam: NewBackend for app %d after Steam opened for app %d: a process is one Steam app",
				config.AppID, processSteam.appID))
		}
		return &steamBackend{steam: processSteam, urlOpener: opener}, nil
	}
	steamAPI, err := loadSteamAPI()
	if err != nil {
		return &unavailableBackend{unavailable: ErrUnavailable{Err: err}, urlOpener: opener}, nil
	}
	if steamAPI.restartAppIfNecessary(config.AppID) {
		return nil, ErrRelaunching{AppID: config.AppID}
	}
	var message [errorMessageSize]byte
	if result := steamAPI.initFlat(&message); result != initResultOK {
		text, _, _ := bytes.Cut(message[:], []byte{0})
		return &unavailableBackend{unavailable: ErrUnavailable{Err: ErrInitFailed{Result: result, Message: string(text)}}, urlOpener: opener}, nil
	}
	steam := &openedSteam{
		appID:     config.AppID,
		api:       steamAPI,
		userStats: steamAPI.userStats(),
		apps:      steamAPI.apps(),
		friends:   steamAPI.friends(),
		utils:     steamAPI.utils(),
	}
	if config.ResetStats && steamAPI.resetAllStats(steam.userStats, true) {
		steamAPI.storeStats(steam.userStats)
	}
	processSteam = steam
	return &steamBackend{steam: steam, urlOpener: opener}, nil
}

// unavailableBackend is the storefront.BackendSocket over a Steam that could
// not be reached: storefront's headless backend, whose first Update answers
// why, but for the store page, which it still opens by its URL.
type unavailableBackend struct {
	headless.Backend
	// unavailable is what the next Update answers: ErrUnavailable until the
	// first Update, and nil after.
	unavailable error
	// urlOpener is the URL opener NewURLOpener answers, which the store page
	// falls back to.
	urlOpener urlOpener
}

// ShowStorePage opens the app's store page in the Steam client, and failing
// that on the web, through the URL opener NewURLOpener answers, which asks
// the system while Steam is not open, and answers whether one opened: a Steam
// not reached from the game may still be installed.
func (b *unavailableBackend) ShowStorePage(appID uint32) bool {
	return b.urlOpener.Open(fmt.Sprintf("steam://store/%d", appID)) == nil ||
		b.urlOpener.Open(fmt.Sprintf("https://store.steampowered.com/app/%d/", appID)) == nil
}

// Update answers ErrUnavailable the first time, and nil after.
func (b *unavailableBackend) Update() error {
	err := b.unavailable
	b.unavailable = nil
	return err
}
