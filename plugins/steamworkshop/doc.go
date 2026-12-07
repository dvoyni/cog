// Package steamworkshop is the backend that implements storefront's socket
// over the Steamworks flat API, beside Steam's on-screen keyboard and a URL
// opener over Steam's overlay, which a game's plugin gives platform with
// BindSocket, listed after the system's, the URL opener falling back to it.
// Steam's library is bound through purego, so the build needs no cgo, on
// Windows, Linux and macOS; on any other OS the package holds this comment
// alone.
//
// It loads Steam's library, steam_api64.dll on Windows, libsteam_api.so on
// Linux, libsteam_api.dylib on macOS, from Config.LibraryDir, then beside the
// executable or in a .app's Contents/Frameworks, then the copy the build
// embeds from the redist module's steam package, which holds SDK 1.65's
// redistributables, for a shipped game's build to copy. A build tagged
// nolibraries embeds no copy.
//
// See docs/design.md.
package steamworkshop
