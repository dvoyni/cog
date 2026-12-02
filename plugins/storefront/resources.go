package storefront

import (
	"time"

	"github.com/dvoyni/cog/kernel"
)

// Tasks is the resource holding every task storefront offers others to
// schedule, read in a later plugin's Init with
// configurator.Resource[storefront.Tasks]().
type Tasks struct {
	// Pump gives the backend its turn, warning of whatever its Update
	// answers, and uploads what is pending when Config.StoreInterval has
	// passed since the last upload it attempted, successful or not. Changes
	// made inside one interval go up together; the first upload does not
	// wait for an interval, and a failed one leaves everything pending for
	// the next. It holds the Storefront's write lock.
	//
	// storefront schedules it nowhere. A game schedules it on each update
	// beat, passing the beat's Delta plus its Lost, since the interval is
	// measured in the time Pump is given, and joins it into the handler's out
	// dependency:
	//
	//	pumped := ex.Schedule(tasks.Pump, beat.Delta+beat.Lost, unlocked.Handle())
	//	return beat, ex.Join(in, pumped.Handle())
	//
	// A game that never schedules it gives the backend no turn, and uploads
	// nothing until the kernel is destroyed.
	Pump *kernel.Task[time.Duration, kernel.NoResult]
}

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
	// UnlockAchievement marks the named achievement earned, to go up with
	// the next upload Tasks.Pump makes. Unlocking one already earned does no
	// harm. It answers nothing: a name the backend refuses is logged once for
	// that name, as an error, since no caller can act on it, and leaves
	// nothing to upload.
	UnlockAchievement(name string)
	// SetStat sets the named stat to value, never adding to it, to go up
	// with the next upload Tasks.Pump makes. A name the backend refuses is
	// logged once for that name, as an error, and leaves nothing to upload.
	SetStat(name string, value int32)
	// ShowTextInput opens the on-screen keyboard beside field, and reports
	// whether it opened. Most of the time it does not: a desktop player has a
	// keyboard, and a storefront offers its own only on a handheld or in a
	// gamepad mode. What is typed on it arrives as ordinary input.
	ShowTextInput(field TextFieldBounds) bool
	// HideTextInput closes the on-screen keyboard, if it is open.
	HideTextInput()
	// ShowStorePage shows the player the storefront's page for appID, its id
	// on that storefront, where they wishlist or buy it themselves, and
	// reports whether anything opened. A demo or a playtest names the full
	// game's id, whose page holds the wishlist. A build with no storefront
	// opens nothing and reports false, and a game that wants the page anyway
	// opens its own link.
	ShowStorePage(appID uint32) bool
}
