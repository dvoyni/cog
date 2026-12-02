package storefront

// The once keys of a refused name, followed by the name, so each name is
// reported once for the run, an achievement apart from a stat of the same
// name.
const (
	achievementRefusedKey = "storefront: achievement refused: "
	statRefusedKey        = "storefront: stat refused: "
)

// writableStorefront is the Storefront resource as ElevateStorefront gives
// it, adding the writes to the reads of boundStorefront.
type writableStorefront struct{ *boundStorefront }

// UnlockAchievement tells the backend, and marks an upload pending when it
// accepts the unlock or logs its refusal once under the name.
func (w writableStorefront) UnlockAchievement(name string) {
	if err := w.backend.Get().UnlockAchievement(name); err != nil {
		w.logger.LogErrOnce(achievementRefusedKey+name, err)
		return
	}
	w.uploadPending = true
}

// SetStat tells the backend, and marks an upload pending when it accepts the
// stat or logs its refusal once under the name.
func (w writableStorefront) SetStat(name string, value int32) {
	if err := w.backend.Get().SetStat(name, value); err != nil {
		w.logger.LogErrOnce(statRefusedKey+name, err)
		return
	}
	w.uploadPending = true
}

// ShowTextInput answers whether the backend opened its keyboard.
func (w writableStorefront) ShowTextInput(field TextFieldBounds) bool {
	return w.backend.Get().ShowTextInput(field)
}

// HideTextInput tells the backend to close its keyboard.
func (w writableStorefront) HideTextInput() { w.backend.Get().HideTextInput() }

// ShowStorePage answers whether the backend opened the store page.
func (w writableStorefront) ShowStorePage(appID uint32) bool {
	return w.backend.Get().ShowStorePage(appID)
}
