// Package steamworkshop is the plugin that binds storefront's backend socket
// to a backend over the Steamworks flat API, and wraps platform's on-screen
// keyboard and URL opener with Steam's floating keyboard and a URL opener
// over Steam's overlay, which falls back to host's. A game lists it after
// host, configured by its Config, and binds none of it itself. Steam's
// library is bound through purego, so the build needs no cgo, on Windows,
// Linux and macOS; on any other OS the package holds this comment alone.
//
// It loads Steam's library, SDK 1.65's steam_api64.dll on Windows,
// libsteam_api.so on Linux and libsteam_api.dylib on macOS, which it carries
// in its redist tree, through libs/plugin: a game built with cogship has it
// beside the executable, or in a .app's Contents/Frameworks, and any other
// build reads it in the plugin's source folder.
//
// See README.md and docs/design.md.
package steamworkshop
