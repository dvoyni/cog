//go:build windows || linux || darwin

package storefrontsteam

import "github.com/dvoyni/cog/plugins/storefront"

// steamBackend is the storefront.BackendSocket over an open Steam.
type steamBackend struct {
	// steam is the Steam the calls go to.
	steam *openedSteam
}

// UnlockAchievement sets the achievement with SetAchievement, and answers
// ErrAchievementRefused when Steam refuses it, the name being missing from
// the app's published configuration.
func (b *steamBackend) UnlockAchievement(name string) error {
	if !b.steam.api.setAchievement(b.steam.userStats, name) {
		return ErrAchievementRefused{Name: name}
	}
	return nil
}

// SetStat sets the integer stat with SetStatInt32, and answers
// ErrStatRefused when Steam refuses it: it is unknown, of another type, or
// not settable by the client.
func (b *steamBackend) SetStat(name string, value int32) error {
	if !b.steam.api.setStatInt32(b.steam.userStats, name, value) {
		return ErrStatRefused{Name: name}
	}
	return nil
}

// Store uploads with StoreStats, and answers an error when Steam would not
// queue the upload. The outcome of one it queued arrives as a callback
// nothing reads, since the game's next start sends everything again.
func (b *steamBackend) Store() error {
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
	return steamLanguages[b.steam.api.getCurrentGameLanguage(b.steam.apps)]
}

// PlayerName answers the player's Steam persona name, the one their friends
// see.
func (b *steamBackend) PlayerName() string {
	return b.steam.api.getPersonaName(b.steam.friends)
}

// ShowTextInput opens Steam's floating keyboard of one line beside field,
// which types into the game as the operating system's keyboard does. Steam
// opens it only on a Steam Deck or in Big Picture mode, and answers false
// everywhere else.
func (b *steamBackend) ShowTextInput(field storefront.TextFieldBounds) bool {
	return b.steam.api.showFloatingGamepadTextInput(b.steam.utils, floatingTextInputModeSingleLine,
		int32(field.X), int32(field.Y), int32(field.Width), int32(field.Height))
}

// HideTextInput dismisses Steam's floating keyboard.
func (b *steamBackend) HideTextInput() {
	b.steam.api.dismissFloatingGamepadTextInput(b.steam.utils)
}

// Update runs Steam's callbacks, which nothing reads but Steam needs drained.
func (b *steamBackend) Update() error {
	b.steam.api.runCallbacks()
	return nil
}

// Close does nothing: SteamAPI_Shutdown is never called, and Steam stays
// open until the process ends.
func (b *steamBackend) Close() {}

// openedSteam is Steam once opened: its bound functions, and the interfaces
// they are called on.
type openedSteam struct {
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
