// Package steamworkshop is the plugin that binds storefront's backend socket
// to a backend over the Steamworks flat API, and wraps platform's on-screen
// keyboard and URL opener with Steam's floating keyboard and a URL opener
// over Steam's overlay, which falls back to host's. A game lists it after
// host, configured by its Config, and binds none of it itself. Steam's
// library is bound through purego, so the build needs no cgo, on Windows,
// Linux and macOS; on any other OS the package holds this comment alone.
//
// It loads Steam's library, steam_api64.dll on Windows, libsteam_api.so on
// Linux, libsteam_api.dylib on macOS, from Config.LibraryDir, then beside the
// executable or in a .app's Contents/Frameworks, then the copy the build
// embeds from the redist module's steam package, which holds SDK 1.65's
// redistributables, for a shipped game's build to copy. A build tagged
// nolibraries embeds no copy.
//
// See README.md and docs/design.md.
package steamworkshop
