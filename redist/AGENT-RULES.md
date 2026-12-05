# redist rules

## Code

- The module imports the standard library alone, and builds at `CGO_ENABLED=0` and `1` for windows, linux and darwin, checked with `go vet` for each.
- `Library.Find` looks in one order, the one sdl3's design gives: the library dir, beside the executable or in a `.app`'s `Contents/Frameworks`, then the embedded copy written once to `os.UserCacheDir()/cog/<Name>-<Version>-<hash>/`, the hash the first 12 hex digits of the SHA-256 of the embedded files. A library found nowhere is `ErrNotFound`, naming the file and every folder looked in, and nothing here logs, prints or panics.
- A library's package holds its files gzipped (`gzip -9 -n`), each under its file name and `.gz`, and embeds them in one build-tagged file per OS and architecture, tagged `!nolibraries`, by the file name's suffix: `embedded_windows_amd64.go`, or `embedded_darwin.go` for a universal macOS file. One file, tagged `nolibraries` and every system with no copy, declares the same `embed.FS` empty, so the loader finds no copy there. A build carries its own system's files alone.
- When a library's file names are alike on two systems, each system's files are in a folder named for it, every system's in that package alike, and its embedded file gives `Embedded` that folder through `fs.Sub`: wgpunative's `windows_amd64/wgpu_native.dll.gz`, and sdl3's `darwin/SDL3.framework/SDL3.gz` for its universal macOS copy. A library whose names all differ, as Steam's, keeps them beside its code.
- A library no upstream publishes for a system is built by a workflow in `.github/workflows/`, which commits the gzipped result into the package on the branch it runs on, never by hand: SDL3 for Linux, by `sdl3-linux.yml` in the Steam sniper SDK, so that it needs no glibc newer than 2.31. The package's test checks what the build promises.
- The embedded copy's hash names its cache folder with the version, so a copy for another architecture, or another build under the same version (the fork's wgpu-native, a rebuilt Linux SDL3), is never answered from a folder an earlier copy wrote.

## Tests

- A test of the loader lays out every place in a temporary folder through `Library.find`, never the user's cache. A library's package tests that `Find` answers its embedded file for this system, and, through `go/build`, which files each system's build embeds, with and without `nolibraries`.
- The module's tests run from `redist/`: `go vet ./... && go test -count=1 ./...`, and the library packages' once more with `-tags nolibraries`.
