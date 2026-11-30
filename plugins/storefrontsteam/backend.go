//go:build windows || linux || darwin

package storefrontsteam

import (
	"bytes"

	"github.com/dvoyni/cog/plugins/storefront"
	"github.com/dvoyni/cog/plugins/storefront/headless"
)

// Config is what NewBackend opens Steam with, a plain value given to it.
type Config struct {
	// AppID is the game's Steam app id, which may not be zero. A release
	// build started outside Steam is started again through Steam under it.
	AppID uint32
	// ResetStats clears every stat and achievement the Steam account holds
	// for the game when Steam opens. It is for development: run it together
	// with wiping the game's own records, or the game sends everything again
	// on the same start.
	ResetStats bool
}

// NewBackend opens Steam and answers a backend over it, which the game's
// plugin binds in its Init with
// configurator.BindSocket[storefront.BackendSocket]. Steam opens here, so
// that it is open before any plugin's Start creates the graphics device and
// its overlay can hook the device: wherever the game's plugin is listed,
// every Init runs before any Start.
//
// It loads Steam's library, from beside the executable and then by name,
// binds its functions, asks Steam whether it must start the game again, and
// opens Steam, in that order:
//
//   - When Steam starts the game again, it answers ErrRelaunching and opens
//     nothing.
//   - When the library does not load or lacks a function, or Steam does not
//     open, it answers a backend that accepts everything and sends it
//     nowhere, as storefront's headless backend does, and no error: that
//     backend's first Update answers ErrUnavailable, and later ones nil.
//
// A zero config.AppID panics. It never logs, and SteamAPI_Shutdown is never
// called: Steam stays open until the process ends.
//
// The backend over Steam holds no lock: storefront makes its calls one at a
// time, but for Language and PlayerName.
func NewBackend(config Config) (storefront.BackendSocket, error) {
	if config.AppID == 0 {
		panic("storefrontsteam: NewBackend with a zero Config.AppID")
	}
	return openBackend(config, loadAPI)
}

// openBackend is NewBackend over the api loadSteamAPI answers, so that a test
// opens a fake Steam.
func openBackend(config Config, loadSteamAPI func() (*api, error)) (storefront.BackendSocket, error) {
	steamAPI, err := loadSteamAPI()
	if err != nil {
		return &unavailableBackend{unavailable: ErrUnavailable{Err: err}}, nil
	}
	if steamAPI.restartAppIfNecessary(config.AppID) {
		return nil, ErrRelaunching{AppID: config.AppID}
	}
	var message [errorMessageSize]byte
	if result := steamAPI.initFlat(&message); result != initResultOK {
		text, _, _ := bytes.Cut(message[:], []byte{0})
		return &unavailableBackend{unavailable: ErrUnavailable{Err: ErrInitFailed{Result: result, Message: string(text)}}}, nil
	}
	steam := &openedSteam{
		api:       steamAPI,
		userStats: steamAPI.userStats(),
		apps:      steamAPI.apps(),
		friends:   steamAPI.friends(),
		utils:     steamAPI.utils(),
	}
	if config.ResetStats && steamAPI.resetAllStats(steam.userStats, true) {
		steamAPI.storeStats(steam.userStats)
	}
	return &steamBackend{steam: steam}, nil
}

// unavailableBackend is the storefront.BackendSocket over a Steam that could
// not be reached: storefront's headless backend, whose first Update answers
// why.
type unavailableBackend struct {
	headless.Backend
	// unavailable is what the next Update answers: ErrUnavailable until the
	// first Update, and nil after.
	unavailable error
}

// Update answers ErrUnavailable the first time, and nil after.
func (b *unavailableBackend) Update() error {
	err := b.unavailable
	b.unavailable = nil
	return err
}
