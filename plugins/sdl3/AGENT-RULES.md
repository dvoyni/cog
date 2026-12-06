# sdl3 rules

## Code

- Every SDL call but `sdl.Load` is made on the main thread: in platform's `ProcessEvents` and input's `ProcessInput`, which their plugins pin, and in the plugin's own start and quit tasks, which it pins. `internal/sdl`'s memory is the package's, used from there alone, with no lock. (`docs/design.md`, *The main thread*)
- A call follows the design's *The binding*: its arguments through `internal/sdl`'s reused `words`, every pointer it passes into a variable of the package's or its pinned buffer of C strings, never at a caller's variable, a C bool read from its low byte, and a function taking or answering a float, or answering a C string, through `purego.RegisterFunc`. (`docs/design.md`, *The binding*)
- `internal/sdl/headers` holds SDL's headers at release-3.4.22 byte for byte, those the binding's headers include, with SDL's license; they change only with SDL's version, and `TestTheHeadersAreTheReleasesOwn` names each file's SHA-256. Every struct and constant `sdl.go` declares has its entry in `layout_test.go`'s `layouts`, `constants` or `stringConstants`.
- The plugin and `internal/sdl` build without cgo for windows, linux and darwin on amd64 and arm64: every file of theirs but `doc.go` builds for those alone, and a change is checked with `go vet` for each of the six at `CGO_ENABLED=0`.

## Tests

- The plugin is tested through platform's public API, in a kernel spawned from the main thread, on a real display: a test asserts through `WindowManager` and platform's events, never the plugin's own state, and skips where there is no display. Its window and input tests are `platform/platformtest`'s, the shared suite, which its `Driver` in `driver_test.go` runs; a window or input test a window plugin could pass goes into the suite, not here. What only the system sends, as the user's close, is pushed onto SDL's own queue by `export_test.go`, never handed to the plugin past SDL.
- The struct layouts and integer constants are compared with `internal/sdl/testdata/headers.txt`, which `TestTheTableIsWhatTheHeadersCompileTo` checks against the headers for every target through clang, skipping without one; `-update` rewrites it when the binding mirrors a struct or constant more or less. The property names and hints are compared with the headers' own definitions.
