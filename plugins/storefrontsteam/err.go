//go:build windows || linux || darwin

package storefrontsteam

import (
	"errors"
	"fmt"
)

// ErrRelaunching is what NewBackend answers when the game was started outside
// Steam and Steam is starting it again through itself. It is no failure of
// the game: the game's plugin returns it from its Init, main finds it in what
// Spawn answers with errors.AsType, and the process exits with no message
// and status 0, leaving the start to Steam. Steam is not opened, so nothing
// is left to close. A steam_appid.txt holding the app id beside the
// executable, as in development, turns the check off.
//
// When other kernels already run, Spawn answers it all the same and touches
// none of them: ending the application, with Supervisor.Quit, is the game's,
// so the backend is best constructed in the first kernel spawned.
// storefrontsteam never ends the process itself.
type ErrRelaunching struct {
	// AppID is the app Steam starts again.
	AppID uint32
}

func (e ErrRelaunching) Error() string {
	return fmt.Sprintf("storefrontsteam: Steam is relaunching app %d through itself", e.AppID)
}

// ErrUnavailable is what the first Update of a backend Steam could not be
// reached for answers: the library is missing, a redist.ErrNotFound naming
// every folder looked in, or does not load or lacks a function, or Steam
// would not open, as when its client is not running. The game runs on as if
// on no storefront, every call accepted and sent nowhere, and later Updates
// answer nil, so it is said once.
type ErrUnavailable struct {
	// Err is why Steam could not be reached.
	Err error
}

func (e ErrUnavailable) Error() string {
	return fmt.Sprintf("storefrontsteam: running without Steam: %v", e.Err)
}

func (e ErrUnavailable) Unwrap() error { return e.Err }

// ErrInitFailed is a SteamAPI_InitFlat that did not succeed, with Steam's own
// result code and message. It reaches a game inside ErrUnavailable.
type ErrInitFailed struct {
	// Result is Steam's ESteamAPIInitResult.
	Result int32
	// Message is Steam's own account of the failure.
	Message string
}

func (e ErrInitFailed) Error() string {
	return fmt.Sprintf("SteamAPI_InitFlat failed (%d): %s", e.Result, e.Message)
}

// ErrAchievementRefused is what UnlockAchievement answers for an achievement
// Steam does not know: the name is missing from the app's published
// Steamworks configuration.
type ErrAchievementRefused struct {
	// Name is the achievement refused.
	Name string
}

func (e ErrAchievementRefused) Error() string {
	return fmt.Sprintf("storefrontsteam: Steam refused achievement %q", e.Name)
}

// ErrStatRefused is what SetStat answers for a stat Steam does not know, one
// it holds as another type than an integer, or one it does not let the
// client set.
type ErrStatRefused struct {
	// Name is the stat refused.
	Name string
}

func (e ErrStatRefused) Error() string {
	return fmt.Sprintf("storefrontsteam: Steam refused stat %q", e.Name)
}

// errStoreFailed is what Store answers when StoreStats returns false: Steam
// would not queue the upload. It is private because nothing tests for it:
// storefront retries a failed upload whatever the cause.
var errStoreFailed = errors.New("storefrontsteam: StoreStats failed")
