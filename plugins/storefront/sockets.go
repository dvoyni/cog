package storefront

// BackendSocket is the backend seam: one storefront's achievements, stats,
// player, on-screen keyboard and store page. Exactly one backend binds it in
// an Init, with configurator.BindSocket[storefront.BackendSocket]:
// storefrontsteam's, or the headless backend. It is an adapter the game's plugin constructs and
// binds, wherever that plugin is listed. A kernel with none panics in Spawn.
//
// storefront makes every call one at a time, but for Language and
// PlayerName, which may be called at the same time as each other, so a
// backend needs no lock of its own against storefront's calls. It calls from
// whichever goroutine runs the job, never from a thread of the backend's
// choosing.
//
// What a backend is told is final, never incremental: an achievement is
// unlocked by name and a stat is set to an absolute value. The game's own
// records are the source of truth, and its sending them again is how a
// backend that lost a write catches up. A backend answers errors and never
// logs: storefront reports what it answers.
type BackendSocket interface {
	// UnlockAchievement marks the named achievement earned. Unlocking one
	// already earned is no error.
	UnlockAchievement(name string) error
	// SetStat sets the named stat to value, never adding to it.
	SetStat(name string, value int32) error
	// Store uploads what UnlockAchievement and SetStat changed since the last
	// upload that succeeded. storefront calls it at most once an interval,
	// and once more at the end, and calls it again at a later interval when
	// it fails, so a backend never retries on its own.
	Store() error
	// Language answers the language the storefront runs the game in, as a
	// BCP 47 tag such as "en", "pt-BR" or "zh-Hans", and "" for none.
	Language() string
	// PlayerName answers the name the player goes by on the storefront, and
	// "" for none.
	PlayerName() string
	// ShowTextInput opens the storefront's on-screen keyboard beside field,
	// for a player with no physical keyboard, and reports whether it opened.
	// What the player types arrives as ordinary input. A storefront with no
	// keyboard to offer here opens nothing and reports false.
	ShowTextInput(field TextFieldBounds) bool
	// HideTextInput closes the on-screen keyboard, if it is open.
	HideTextInput()
	// ShowStorePage shows the player the storefront's page for appID, where
	// they can wishlist or buy it, and reports whether anything opened. No
	// storefront lets a game wishlist on the player's behalf, so the page is
	// as far as a game can take them. A backend with no storefront opens
	// nothing and reports false.
	ShowStorePage(appID uint32) bool
	// Update gives the backend its turn to pump its storefront, once per
	// pump. Its error is a failure nothing else could have reported, such as
	// a storefront that never came up. storefront logs it each time, so a
	// backend sees to saying a lasting one once.
	Update() error
	// Close releases the storefront. It is the last call, and storefront
	// alone makes it.
	Close()
}
