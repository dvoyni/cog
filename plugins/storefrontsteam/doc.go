// Package storefrontsteam is the backend that implements storefront's socket
// over the Steamworks flat API, beside Steam's on-screen keyboard and a URL
// opener over Steam's overlay, which a game's plugin gives platform with
// OverrideSocket in place of the system's. Steam's library is bound through
// purego, so the build needs no cgo, on Windows, Linux and macOS; on any other
// OS the package holds this comment alone.
//
// It needs Steam's library beside the executable: steam_api64.dll on Windows,
// libsteam_api.so on Linux, libsteam_api.dylib on macOS. The SDK 1.65
// redistributables are in redist/, for a game's build to copy. A library
// missing there is searched for by name, as the system searches.
//
// See docs/design.md.
package storefrontsteam
