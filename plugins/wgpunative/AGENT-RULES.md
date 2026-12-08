# wgpunative rules

## Code

- `internal/wgpu`'s `*_gen*.go` files are written by `internal/generate`: change the generator and run `go generate` in `internal/wgpu`, never the output. `TestTheGeneratorReproducesTheCommittedCode` holds them to it.
- `internal/wgpu/headers` holds the release's `webgpu.yml`, `webgpu.h` and `wgpu.h` byte for byte, with their licenses; they change only with wgpu-native's version, and `TestTheHeadersAreTheReleasesOwn` names each file's SHA-256.
- A function of `webgpu.h` that wgpu-native does not implement, which aborts the process, is left out by the generator's `leftOut` with where wgpu-native says so. `wgpu.h` is written by hand in `wgpu.go`, the part the design's binding names. Every constant and struct written by hand has its `handConstants` or `handStructs` entry in `layout_test.go`. (`docs/design.md`, *Shape*)
- A call follows the design's *Calling wgpu-native*: arguments through a `Caller`'s reused words, every pointer passed or written into a descriptor into its block or into C memory, a struct by value through `Caller.value`, floats through `purego.RegisterFunc`, one callback per type made once and told apart by integer userdata, and a pointer from C held as a `uintptr` until its length says it points at something. (`docs/design.md`, *Calling wgpu-native*)
- The plugin and `internal/wgpu` build without cgo for windows, linux and darwin on amd64 and arm64, and with cgo for android/arm64: every file of theirs but `doc.go` builds for those alone, and a change is checked with `go vet` for each of the six at `CGO_ENABLED=0`, and for android/arm64 at `CGO_ENABLED=1` with the NDK's `clang` and `clang++` with `--target=aarch64-linux-android29` as `CC` and `CXX`. `internal/generate`, a tool run on the developer's machine, builds anywhere.

## Tests

- The struct layouts and constants are compared with `internal/wgpu/testdata/headers.txt`, which `TestTheTableIsWhatTheHeadersCompileTo` checks against the headers for every target through clang, skipping without one; `-update` rewrites it when the binding mirrors a struct or constant more or less.
- A test that needs an adapter skips where there is none; nothing else needs a GPU.
