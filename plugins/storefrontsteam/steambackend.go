//go:build windows || linux || darwin

package storefrontsteam

import (
	"fmt"
	"sync"
)

// processSteam is the process's Steam, nil until the first openBackend that
// reaches Steam opens it, under steamMutex. It is package state because Steam
// is the process's: every backend after the first shares it, in every kernel,
// and it is never shut down. steamMutex is also held through every call to
// Steam a steamBackend, the on-screen keyboard or the URL opener makes, so
// that two jobs' calls, in one kernel or two, never reach Steam at once.
var (
	steamMutex   sync.Mutex
	processSteam *openedSteam
)

// steamBackend is the storefront.BackendSocket over an open Steam. Every
// method but Close, which calls nothing, holds steamMutex while it calls
// Steam.
type steamBackend struct {
	// steam is the Steam the calls go to.
	steam *openedSteam
	// urlOpener is the URL opener NewURLOpener answers, which the store page
	// falls back to with the overlay off.
	urlOpener urlOpener
}

// UnlockAchievement sets the achievement with SetAchievement, and answers
// ErrAchievementRefused when Steam refuses it, the name being missing from
// the app's published configuration.
func (b *steamBackend) UnlockAchievement(name string) error {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	if !b.steam.api.setAchievement(b.steam.userStats, name) {
		return ErrAchievementRefused{Name: name}
	}
	return nil
}

// SetStat sets the integer stat with SetStatInt32, and answers
// ErrStatRefused when Steam refuses it: it is unknown, of another type, or
// not settable by the client.
func (b *steamBackend) SetStat(name string, value int32) error {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	if !b.steam.api.setStatInt32(b.steam.userStats, name, value) {
		return ErrStatRefused{Name: name}
	}
	return nil
}

// Store uploads with StoreStats, and answers an error when Steam would not
// queue the upload. The outcome of one it queued arrives as a callback
// nothing reads, since the game's next start sends everything again.
func (b *steamBackend) Store() error {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	if !b.steam.api.storeStats(b.steam.userStats) {
		return errStoreFailed
	}
	return nil
}

// Language answers the language the player runs the game in on Steam, from
// GetCurrentGameLanguage, as a BCP 47 tag, and "" for a language Steam added
// after this table was written. Steam answers only languages the app's
// Steamworks configuration lists, and English when it lists none.
func (b *steamBackend) Language() string {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	return steamLanguages[b.steam.api.getCurrentGameLanguage(b.steam.apps)]
}

// PlayerName answers the player's Steam persona name, the one their friends
// see.
func (b *steamBackend) PlayerName() string {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	return b.steam.api.getPersonaName(b.steam.friends)
}

// ShowStorePage shows the app's store page in the Steam overlay, over the
// game, when the overlay is enabled. With it off, it opens the page in the
// Steam client, and failing that on the web, through the URL opener
// NewURLOpener answers, the same one a game overrides platform's URL socket
// with, which asks the system. It answers whether one opened.
func (b *steamBackend) ShowStorePage(appID uint32) bool {
	if b.showStoreInOverlay(appID) {
		return true
	}
	return b.urlOpener.Open(fmt.Sprintf("steam://store/%d", appID)) == nil ||
		b.urlOpener.Open(fmt.Sprintf("https://store.steampowered.com/app/%d/", appID)) == nil
}

// Update runs Steam's callbacks, which nothing reads but Steam needs drained.
func (b *steamBackend) Update() error {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	b.steam.api.runCallbacks()
	return nil
}

// Close does nothing: SteamAPI_Shutdown is never called, and Steam stays
// open until the process ends, for every other backend over it.
func (b *steamBackend) Close() {}

// showStoreInOverlay shows the app's store page in the Steam overlay and
// answers true when the overlay is enabled, and answers false otherwise. It
// holds steamMutex while it calls Steam, and lets it go before the URL opener,
// which takes it again, is asked.
func (b *steamBackend) showStoreInOverlay(appID uint32) bool {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	if !b.steam.api.isOverlayEnabled(b.steam.utils) {
		return false
	}
	b.steam.api.activateGameOverlayToStore(b.steam.friends, appID, overlayToStoreNone)
	return true
}

// openedSteam is Steam once opened: the app it opened for, its bound
// functions, and the interfaces they are called on.
type openedSteam struct {
	appID     uint32
	api       *api
	userStats uintptr
	apps      uintptr
	friends   uintptr
	utils     uintptr
}

// steamLanguages maps Steam's API language codes, which
// GetCurrentGameLanguage answers, to BCP 47 tags. A code missing here is one
// Steam added later, and maps to no language.
var steamLanguages = map[string]string{
	"arabic":     "ar",
	"brazilian":  "pt-BR",
	"bulgarian":  "bg",
	"czech":      "cs",
	"danish":     "da",
	"dutch":      "nl",
	"english":    "en",
	"finnish":    "fi",
	"french":     "fr",
	"german":     "de",
	"greek":      "el",
	"hungarian":  "hu",
	"indonesian": "id",
	"italian":    "it",
	"japanese":   "ja",
	"koreana":    "ko",
	"latam":      "es-419",
	"norwegian":  "no",
	"polish":     "pl",
	"portuguese": "pt",
	"romanian":   "ro",
	"russian":    "ru",
	"schinese":   "zh-Hans",
	"spanish":    "es",
	"swedish":    "sv",
	"tchinese":   "zh-Hant",
	"thai":       "th",
	"turkish":    "tr",
	"ukrainian":  "uk",
	"vietnamese": "vi",
}
