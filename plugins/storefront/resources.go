package storefront

import "github.com/dvoyni/cog/kernel"

// Storefront is the resource of the storefront's reads, under
// kernel.Read[storefront.Storefront], from any job scheduled from Start on.
// Every call reaches the bound backend on the spot. Several jobs holding the
// read lock may call it at once; a job that tells the storefront something
// takes the write lock and ElevateStorefront.
type Storefront interface {
	// Language answers the language the storefront runs the game in, as a
	// BCP 47 tag such as "en", "pt-BR" or "zh-Hans", and "" for none.
	Language() string
	// PlayerName answers the name the player goes by, and "" for none.
	PlayerName() string
}

// ElevateStorefront answers the Storefront a job holds the write lock on as a
// WriteStorefront. Only the write handle gives it, so a job holding the read
// lock tells the storefront nothing.
func ElevateStorefront(handle kernel.Write[Storefront]) WriteStorefront {
	return writableStorefront{boundStorefront: handle.Get().(*boundStorefront)}
}

// WriteStorefront is a Storefront that is told things; it is no resource.
// ElevateStorefront gives the Storefront resource as one, and its calls
// reach the backend on the spot, one at a time under the write lock.
type WriteStorefront interface {
	Storefront
	// UnlockAchievement marks the named achievement earned. Unlocking one
	// already earned does no harm. It answers nothing: a name the backend
	// refuses is logged once for that name, as an error, since no caller can
	// act on it.
	UnlockAchievement(name string)
	// SetStat sets the named stat to value, never adding to it. A name the
	// backend refuses is logged once for that name, as an error.
	SetStat(name string, value int32)
	// ShowTextInput opens the on-screen keyboard beside field, and reports
	// whether it opened. Most of the time it does not: a desktop player has a
	// keyboard, and a storefront offers its own only on a handheld or in a
	// gamepad mode. What is typed on it arrives as ordinary input.
	ShowTextInput(field TextFieldBounds) bool
	// HideTextInput closes the on-screen keyboard, if it is open.
	HideTextInput()
}
