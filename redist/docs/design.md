# redist: design

`github.com/dvoyni/cog/redist` is the nested module that holds the native
libraries cog's desktop plugins load, gzipped in plain git, a package per
library, and `Library`, the loader that finds a library's file for a plugin
to load. `wgpunative` holds wgpu-native, which
[wgpunative](../../plugins/wgpunative/docs/design.md) loads, and `steam`
Steam's library, which [storefrontsteam](../../plugins/storefrontsteam/docs/design.md)
loads. The design comes from
[shipping the desktop libraries](https://github.com/dvoyni/cog/issues/1222)
and the [shipping research](https://github.com/dvoyni/cog/issues/1219).

## Problem

A plugin over a native library needs that library at run time:

- `go run`, `go test` and CI should find it with no setup step.
- A shipped game carries it beside its executable, or inside its `.app`, so
  that players need nothing installed.
- A game that does not use the plugin should not download it.

## Solution

- **One nested module,** `github.com/dvoyni/cog/redist`, holds every
  library, gzipped in plain git, not LFS: a game gets cog through the module
  proxy, which would hand out LFS files as pointers.
  - It has a package per library, with build-tagged `//go:embed` files per
    OS and architecture, so a build carries only its own system's files.
  - Only games using these plugins download it.
  - It is the one exception to `AGENTS.md`'s "the repository is one Go
    module", and `AGENTS.md`'s Layout says so.
- **cog's `go.mod` requires it at a tagged version** (`redist/vX.Y.Z`). go.sum
  then pins every file. A change to the module is released by a new tag and
  the require moved to it, and until the first tag, `redist/v0.1.0`, a
  `replace` builds the tree from `./redist`, as
  [`AGENTS.md`'s Layout](../../AGENTS.md#layout) says.

## Finding a library

`Library.Find(libraryDir)` answers the absolute path of a library's file,
looking in this order:

1. `libraryDir`, the plugin's `Config.LibraryDir`, if set;
2. beside the executable, symlinks resolved, or `Contents/Frameworks` when
   the executable is in a `.app`'s `Contents/MacOS`;
3. the copy embedded in the build, written once to
   `os.UserCacheDir()/cog/<Name>-<Version>-<hash>/` and found there after,
   by this process and every later one. The hash, the first 12 hex digits of
   the SHA-256 of the embedded files, keeps apart copies for two
   architectures and two builds of one version.

So `go run`, tests and CI need nothing. The `nolibraries` build tag leaves
every embedded copy out of a shipped executable. A library found nowhere is
then `ErrNotFound`, naming the file and every folder looked in. A plugin
always loads the library by the absolute path `Find` answers, never the
Steam Runtime's or the system's by name. Nothing in the module logs, prints
or panics.

A library's embedded copy may hold several files, as a macOS framework's
library beside its `Resources`: each is written to the cache folder, the
library's own file last, so a folder holding it holds all of them, each
through a file beside its place renamed into it, so another process never
sees one half written.

## The libraries

- **wgpu-native v29.0.1.1,** our fork's release files from
  `v29.0.1.1-cog.3`: `wgpu_native.dll` for Windows and `libwgpu_native.so`
  for Linux, each for amd64 and arm64, and one universal
  `libwgpu_native.dylib` for macOS. The Windows DLLs are linked with the
  static C runtime, so they need no Visual C++ runtime. Their names are alike
  on both architectures, so each system's file is in a folder named for it.
  The embedded copy's `Version` names the fork's release, so its cache
  folder says which build it holds.
- **Steam's library,** the Steamworks SDK 1.65 redistributables:
  `steam_api64.dll`, `libsteam_api.so` and the universal
  `libsteam_api.dylib`, byte for byte v1's once unzipped. Their names all
  differ, so they sit beside the package's code.

A library no upstream publishes for a system is built by a workflow in
`.github/workflows/`, which commits the gzipped result into the package,
never by hand.

## Shipping

- **Windows and Linux:** the libraries go beside the executable.
- **macOS:** the libraries go in the `.app`'s `Contents/Frameworks`, since a
  shipped Mac build cannot use the embedded copy: the hardened runtime
  refuses libraries written at run time without the game's signature.
- **Windows signing:** a game that signs its executable signs the DLLs too,
  for Smart App Control.

[wgpunative's guide](../../plugins/wgpunative/docs/README.md#shipping) gives
each system's layout and command, the macOS `.app`'s universal binary,
signing and notarizing included. A bundling tool is a later effort.

## History

The module first held SDL3 too, for the sdl3 plugin, with its Linux build
made by a workflow of cog's in the Steam sniper SDK, since SDL publishes no
Linux binary. The plugin and its package were removed before the module's
first tag, once platformnative, which loads only the system's own
libraries, passed the shared suite on every system
([removing sdl3](https://github.com/dvoyni/cog/issues/1279)), so
`redist/v0.1.0` ships wgpu-native and Steam's library alone.

## Testing

- **The loader** is tested with every place laid out in a temporary folder
  through `Library.find`, never the user's cache.
- **Each library's package** tests that `Find` answers its embedded file for
  this system, and, through `go/build`, which files each system's build
  embeds, with and without `nolibraries`.
- **The module's tests run from `redist/`,** which the root's `./...` leaves
  out: `go vet ./... && go test -count=1 ./...`, and once more with
  `-tags nolibraries`. CI runs them on Windows, Linux and macOS.
