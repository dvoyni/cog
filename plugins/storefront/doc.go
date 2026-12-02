// Package storefront is how a game tells the storefront it ships on what the
// player has earned, and asks it the player's language, name, on-screen
// keyboard and the game's store page, without knowing which storefront it
// is. It is an interface plugin: a backend binds its BackendSocket,
// storefrontsteam's for Steam or package headless's for a game that ships on
// none.
//
// A job holding the read lock on the Storefront resource asks the language
// and the player's name. A job holding its write lock, elevated with
// ElevateStorefront, unlocks achievements, sets stats to absolute values,
// shows and hides the on-screen keyboard, and shows the store page. Every
// call reaches the backend on the spot. A name the backend refuses is logged
// once for that name, as an error.
//
// The game schedules Tasks.Pump on its update beat. It gives the backend its
// turn and uploads what is pending, at most once every Config.StoreInterval,
// trying a failed upload again at the next. When the kernel is destroyed,
// after its last job, what is still pending goes up once, and then the
// backend is closed.
//
// See docs/design.md.
package storefront
