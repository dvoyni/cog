// Package sdl3 holds SDL3 3.4.22, gzipped: SDL3.dll for Windows and
// libSDL3.so.0 for Linux, each for amd64 and arm64, and SDL3.framework for
// macOS, one for both. Their names are alike on both architectures, so each
// system's files are in a folder named for it, windows_amd64/SDL3.dll.gz, and
// macOS's in darwin. A build embeds its own system's alone, and none when
// tagged nolibraries. Find answers where the library is, for sdl3 to load; on
// any other system the package holds this comment and nothing to call.
//
// The Windows DLLs are SDL's, from github.com/libsdl-org/SDL's release
// release-3.4.22. The macOS framework is the macos-arm64_x86_64 one of the
// release's SDL3.xcframework, in its .dmg, of which the package holds the
// library and its Info.plist, laid out flat, SDL3.framework/SDL3 and
// SDL3.framework/Resources/Info.plist, since an embedded copy holds no
// symlinks. It loads as it is, though codesign finds its seal, made for the
// whole framework, broken; a shipped game carries the whole framework
// instead. SDL publishes no Linux library, so cog's workflow
// .github/workflows/sdl3-linux.yml builds it at the release's tag in the
// Steam Runtime 3 (sniper) SDK, needing no glibc newer than 2.31, with X11,
// Wayland and SDL's other optional libraries loaded when SDL starts, not
// linked, and commits it here once the package's test passes on it. The
// test names where each file came from and the SHA-256 of each.
package sdl3
