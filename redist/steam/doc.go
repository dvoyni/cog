// Package steam holds Steam's library, the Steamworks SDK 1.65
// redistributables, gzipped: steam_api64.dll for 64-bit Windows,
// libsteam_api.so for 64-bit Linux and the universal libsteam_api.dylib for
// macOS. A build embeds its own system's alone, and none when tagged
// nolibraries. Find answers where the library is, for storefrontsteam to load;
// on any other system the package holds this comment and nothing to call.
package steam
