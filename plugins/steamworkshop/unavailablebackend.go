//go:build windows || linux || darwin

package steamworkshop

// unavailableBackend is the storefront.BackendSocket over a Steam that could
// not be reached: it accepts every call and sends it nowhere, as
// storefront's headless backend does, and its first Update answers why, but
// it still opens the store page by its URL.
type unavailableBackend struct {
	// plugin is the plugin that bound the backend, through whose URL opener
	// the store page opens.
	plugin *Plugin
	// unavailable is what the next Update answers: ErrUnavailable until the
	// first Update, and nil after.
	unavailable error
}

// UnlockAchievement accepts the unlock and sends it nowhere.
func (*unavailableBackend) UnlockAchievement(string) error { return nil }

// SetStat accepts the stat and sends it nowhere.
func (*unavailableBackend) SetStat(string, int32) error { return nil }

// Store succeeds, uploading nothing.
func (*unavailableBackend) Store() error { return nil }

// Language answers "", since no Steam was reached to give one.
func (*unavailableBackend) Language() string { return "" }

// PlayerName answers "", since no Steam was reached to give one.
func (*unavailableBackend) PlayerName() string { return "" }

// ShowStorePage opens the app's store page in the Steam client, and failing
// that on the web, through the plugin's URL opener, which a Steam not
// reached from the game hands to the one it wraps, host's, and answers
// whether one opened: a Steam not reached from the game may still be
// installed.
func (b *unavailableBackend) ShowStorePage(appID uint32) bool {
	return urlOpener{plugin: b.plugin}.openStorePage(appID)
}

// Update answers ErrUnavailable the first time, and nil after.
func (b *unavailableBackend) Update() error {
	err := b.unavailable
	b.unavailable = nil
	return err
}

// Close does nothing.
func (*unavailableBackend) Close() {}
