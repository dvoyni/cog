# steamworkshop rules

## Code

- Steam is the process's: `processSteam` and `steamMutex` are the package's only state. `openBackend` holds `steamMutex` for its whole call, and every `steamBackend` method that calls Steam holds it through the call, `Language` and `PlayerName` included; a new method joins the round of `TestCallsFromTwoKernelsJobsNeverOverlap`. `Close` calls nothing, and `SteamAPI_Shutdown` stays unbound.
- steamworkshop answers errors, and storefront reports them: nothing here logs, prints or ends the process.
- A Steam function is a field of `api` and a line of `api.functions`, under the name SDK 1.65's flat library exports, an interface accessor by its versioned name. `TestEveryFunctionBoundIsExportedByEachRedistributable` finds each in all three libraries of the nested module's `redist/steam`, which stay SDK 1.65's, byte for byte v1's once unzipped.
- No Steam callback is read and no Steam struct's layout is mirrored, so the packing that differs between Windows and the rest never matters.
- The package builds without cgo for windows, linux and darwin: every file but `doc.go` builds for those three alone, by its tag `windows || linux || darwin` or its name's suffix, and a change is checked with `CGO_ENABLED=0 go vet` for each of them. It imports kernel, storefront, platform, purego and the redist module's `steam` package alone, its tests `redist` too for its error, and what needs the window and GPU plugins, host and wgpunative, or render goes in `cmd/steamcheck`.

## Tests

- No test opens Steam, which a machine running the suite may not have: a test of the library loads and binds one of `redist/steam` and calls none of its functions, and a test of what the plugin binds opens a fake Steam through the plugin, spawning it over `fakeSteam.load` with `fakeSteam.open`, `mustSpawn` or `spawn`, and leaves the process with no Steam open through `forgetProcessSteam`. What only a real Steam shows, the overlay, the keyboard, the relaunch and real uploads, is a step of `cmd/steamcheck/README.md`.

## Docs

- A change to `Config`, to what the plugin's `Init` answers and binds, or to the errors is carried into the doc comments, `doc.go`, `README.md` and `docs/design.md` together. The README's every Go block compiles verbatim in a scratch folder of the repository, beside the declarations it leaves out.
