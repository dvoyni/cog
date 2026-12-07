// Package headless holds a storefront.BackendSocket over no storefront, for
// tests and for a game that ships on none: NewBackend answers a backend that
// accepts every unlock, stat and upload and sends them nowhere, answers no
// language and no player name, and opens no store page. It has no dependencies
// and no build tags. It is an adapter, not a plugin: a test's plugin, or an
// application's own, makes it and binds it in its Init.
//
//	func (p *gamePlugin) Init(c *kernel.Configurator, config any) error {
//		c.BindSocket(kernel.Fill[storefront.BackendSocket](headless.NewBackend()))
//		return nil
//	}
//
// See ../docs/design.md.
package headless
