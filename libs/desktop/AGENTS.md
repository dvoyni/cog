# libs/desktop

A library, not a plugin: what a desktop system, Windows, macOS or Linux, does for a game through its own commands. `OpenURL` opens a URL with `rundll32`, `open` or `xdg-open`, and answers `errors.ErrUnsupported` on any other system. The gogpu and platformnative plugins bind platform's `URLSocket` over it, and storefrontsteam opens its store links through it.

- It imports the standard library alone, and builds on every OS with no build tags, so storefrontsteam's builds without cgo stay as they are.
- No test runs a command, which would open a browser: the tests check the command `newOpenURLCommand` chooses for each system. Opening a URL for real is checked by hand.
