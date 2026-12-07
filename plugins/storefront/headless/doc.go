// Package headless is the plugin that binds storefront's BackendSocket to a
// Backend over no storefront, for tests and for a game that ships on none:
// it accepts every unlock, stat and upload and sends them nowhere, answers no
// language and no player name, and opens no store page. It imports kernel and
// storefront alone, and has no build tags. A game lists it beside storefront,
// anywhere, and binds no backend itself. A test reaches the backend through
// Config.TakeBackend, which the plugin hands it in its Init.
//
// See README.md and ../docs/design.md.
package headless
