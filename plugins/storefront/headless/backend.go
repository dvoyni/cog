package headless

// Backend is a storefront.BackendSocket over no storefront: every unlock,
// stat and upload succeeds and goes nowhere, it has no language or player
// name to answer and no store page to open. It records nothing.
type Backend struct{}

// NewBackend answers a headless backend.
func NewBackend() *Backend { return &Backend{} }

// UnlockAchievement accepts the unlock and sends it nowhere.
func (*Backend) UnlockAchievement(name string) error { return nil }

// SetStat accepts the stat and sends it nowhere.
func (*Backend) SetStat(name string, value int32) error { return nil }

// Store succeeds, uploading nothing.
func (*Backend) Store() error { return nil }

// Language answers "", since no storefront has a language to give.
func (*Backend) Language() string { return "" }

// PlayerName answers "", since no storefront has a name to give.
func (*Backend) PlayerName() string { return "" }

// ShowStorePage opens nothing and answers false, so the game opens its own
// link.
func (*Backend) ShowStorePage(appID uint32) bool { return false }

// Update does nothing and answers nil.
func (*Backend) Update() error { return nil }

// Close does nothing.
func (*Backend) Close() {}
