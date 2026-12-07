# steamworkshop: design

The design of `github.com/dvoyni/cog/plugins/steamworkshop`, the backend that
implements [storefront](../../storefront/docs/design.md)'s socket over the
Steamworks flat API, without cgo, on Windows, Linux and macOS, beside the
on-screen keyboard and URL opener that override
[platform](../../platform/docs/design.md)'s. It is v1's steamplatform carried
over and reshaped onto the v2 kernel, mapped in
[its wayfinder map](https://github.com/dvoyni/cog/issues/1044); each section
links the ticket that holds its decisions. Its words are storefront's and
platform's, in [storefront's](../../storefront/CONTEXT.md) and
[platform's](../../platform/CONTEXT.md) `CONTEXT.md`, so it keeps no glossary
of its own.

Status: built, every section, ticket by ticket on the
[map](https://github.com/dvoyni/cog/issues/1044), from
[steamworkshop: Steam's library and its bound functions](https://github.com/dvoyni/cog/issues/1065)
to [steamworkshop: README and AGENTS.md](https://github.com/dvoyni/cog/issues/1069).
steamcheck's steps, *By hand*, are written. On macOS, Steam's overlay
appeared only preloaded, by step 6, and then its notice, Shift+Tab, the
achievement's popup and the stat's uploads all worked; the keyboard, the last
upload and the relaunch were not run there. The run on Windows and Linux is
still to come.
[storefront and storefrontsteam: Steam's keyboard and overlay override platform's](https://github.com/dvoyni/cog/issues/1206)
moved the keyboard out of the backend into the on-screen keyboard that
overrides platform's, and added the URL opener; their steps of steamcheck are
yet to run against a real Steam.

## Problem Statement

A game on Steam has to open Steam before its graphics device exists, or the
overlay never appears. It has to leave when Steam starts it again through
itself, and run on as usual when there is no Steam. v1's steamplatform did all
of it, as a plugin of a process with one engine. A v2 process may hold several
kernels, at once or one after another, and Steam is opened for the process.

## Solution

steamworkshop is an adapter, not a plugin. The game's plugin calls
`steamworkshop.NewBackend(config)` in its `Init` and binds the result. Steam
opens in the constructor, once for the process. Every later backend shares it,
and it stays open until the process ends. storefront makes every call and tells
the kernel's logger of every error.

```go
backend, err := steamworkshop.NewBackend(steamworkshop.Config{AppID: 480})
if err != nil {
	return err
}
configurator.BindSocket(kernel.Fill[storefront.BackendSocket](backend))
configurator.BindSocket[platform.OnScreenKeyboardSocket](steamworkshop.NewOnScreenKeyboard)
configurator.BindSocket[platform.URLSocket](steamworkshop.NewURLOpener)
```

The two bindings, the game's plugin listed after the system's, put Steam's
floating keyboard and Steam's overlay in place of what the system's plugin
binds to platform, so a game asks platform for a
keyboard or a link, as it does without Steam.

## User Stories

The actor is a **game developer** shipping a game on Steam.

1. As a game developer, I want to put Steam in by constructing and binding one value, wherever my plugin is listed.
2. As a game developer, I want Steam's overlay and its achievement popups over my game.
3. As a game developer, I want a release build started outside Steam to be started again through it, my first process leaving without a word.
4. As a game developer, I want a `steam_appid.txt` beside the executable to turn that off while I develop.
5. As a game developer, I want my game to run as if on no storefront when Steam cannot be reached, with one warning that says why.
6. As a game developer, I want Steam's language as a BCP 47 tag, and none for one Steam added later.
7. As a game developer, I want the player's Steam name.
8. As a game developer, I want Steam's keyboard on a Steam Deck and in Big Picture mode, beside the field, through platform's on-screen keyboard, and to know when there is none.
9. As a game developer, I want a name missing from my app's Steamworks configuration reported by that name.
10. As a game developer, I want to clear an account's stats and achievements at start, while developing.
11. As a game developer, I want to destroy my kernel and spawn another, or run two, with Steam working in each.
12. As a game developer, I want to build for every desktop OS without cgo.
13. As a game developer, I want my store page in Steam's overlay, over the game, and in Steam's client or the browser when the overlay is off or Steam was not reached, as v1 shows it ([storefront and storefrontsteam: open the store page, v1's ShowStorePageCmd](https://github.com/dvoyni/cog/issues/1123)).
14. As a game developer, I want a link my game opens through platform to show in Steam's overlay when it is on, and in the browser when it is off or Steam is not running ([Steam's keyboard and overlay override platform's](https://github.com/dvoyni/cog/issues/1206)).

## Implementation Decisions

### The package and its shape

([storefront: the last upload and the backend's close when a kernel is destroyed](https://github.com/dvoyni/cog/issues/1046))

- **A package of its own,** `github.com/dvoyni/cog/plugins/steamworkshop`, importing storefront, platform, whose sockets it overrides, `ebitengine/purego` v0.11.0, v1's version, and the `steam` package of the nested `redist` module, which holds Steam's library. It holds no system code: a URL Steam's overlay does not take goes to the URL opener its override replaces. It is a package beside storefront, not a subpackage of it, since it brings purego and Steam's libraries.
- **No plugin:** no `NewPlugin`, `PluginName` or lifecycle, so there is no plugin order to keep.
- **Build tags:** `windows || linux || darwin`, with a `doc.go` that has none. A build for another OS that calls `NewBackend` fails to compile.
- **`Config{AppID uint32, ResetStats bool, LibraryDir string}`,** a plain value given to the constructor.
- **`NewOnScreenKeyboard` and `NewURLOpener`** take what `BindSocket` hands a binding, and answer a `platform.OnScreenKeyboardSocket` and a `platform.URLSocket`: the game's plugin passes them to `BindSocket` themselves, under *Overriding platform's keyboard and URL opener*.
- **The library:** v1's SDK 1.65 redistributables, `steam_api64.dll`, `libsteam_api.so` and `libsteam_api.dylib`, gzipped in the nested `redist` module's `steam` package, which embeds only the build's own system's copy ([the redist module](https://github.com/dvoyni/cog/issues/1222)). `NewBackend` loads it by its absolute path, never by name, from the first place that holds it: `Config.LibraryDir`, a folder to which it joins the file name for the system; beside the executable, symlinks resolved, or `Contents/Frameworks` when the executable is in a `.app`, where a shipped game copies it; and the embedded copy, written once to `os.UserCacheDir()/cog/steam_api-1.65-<hash>/`, the hash the first 12 hex digits of the SHA-256 of the embedded files. The `nolibraries` build tag leaves the embedded copy out, and a library then found nowhere is a `redist.ErrNotFound` naming the file and every folder looked in.

### Opening Steam

([the last upload and the backend's close](https://github.com/dvoyni/cog/issues/1046), [steamworkshop: exiting quietly while Steam relaunches the game](https://github.com/dvoyni/cog/issues/1049))

`NewBackend` loads the library, binds every function, asks `SteamAPI_RestartAppIfNecessary`, and opens Steam with `SteamAPI_InitFlat`, in that order. Steam's [API overview](https://partner.steamgames.com/doc/sdk/api) says the third step "should be the first Steamworks function call you make, right before SteamAPI_Init."

| What happens | What `NewBackend` answers |
|---|---|
| Steam opens | a backend over it |
| The library is found nowhere, does not load or lacks a function, or the init fails | a backend that accepts everything and sends it nowhere, and no error; its first `Update` answers `ErrUnavailable`, and later ones nil |
| Steam starts the game again | `ErrRelaunching` |
| `AppID` is zero | it panics |

- **The overlay** needs this order. Steam's [overlay page](https://partner.steamgames.com/doc/features/overlay) says to call `SteamAPI_Init` "prior to initializing the OpenGL/D3D device", "otherwise it won't be able to hook the device creation." Every `Init` runs before any `Start`, and gfx requests its adapter and device in `Start`, so a constructor called in an `Init` is early enough wherever its plugin is listed.
- **Relaunching** reaches `main` as v1's did, through the error the game's plugin returns from `Init`, which `Spawn` wraps with `%w`:

  ```go
  if _, err := supervisor.Spawn(config, workers, plugins...); err != nil {
  	if _, relaunching := errors.AsType[steamworkshop.ErrRelaunching](err); relaunching {
  		return // Steam starts the game again
  	}
  	log.Fatal(err)
  }
  ```

  - The process exits with no message and status 0. A `steam_appid.txt` beside the executable turns the check off, as in development. Both are documented on `ErrRelaunching{AppID}`.
  - Nothing is visible by then: host opens its window when platform's `ProcessEvents` first runs. Steam is not open, so nothing is closed.
  - When other kernels already run, `Spawn` answers the same error and touches none of them: quitting is the game's. The doc says to construct the backend in the first kernel spawned. steamworkshop never ends the process.
- **A spawn that fails** before storefront's `Start` leaves Steam open, and the next construction uses it.

### One Steam in the process

([steamworkshop: one Steam in a process of several kernels](https://github.com/dvoyni/cog/issues/1050))

- **Opened once,** by the first `NewBackend` that can, and shared by every later one, as otosound shares oto's context. While it is not open, each `NewBackend` tries again, and each kernel is told by its own backend.
- **Never shut down.** `Close` does nothing, `SteamAPI_Shutdown` is never called, and the process's end closes Steam.
  - Steam's [API page](https://partner.steamgames.com/doc/api/steam_api) says "You should call this during process shutdown if possible." The pages read say nothing of opening Steam again after it, which a game that destroys its last kernel and spawns the next would need.
  - No unlock depends on it. storefront uploads before `Close`, and [ISteamUserStats](https://partner.steamgames.com/doc/api/ISteamUserStats) says "Steam will make another attempt to store the stats on game exit, if there are any changes."
- **The config that opened Steam is in force.** A later `NewBackend` with another `AppID` panics, a process being one Steam app. `ResetStats` acts only in the call that opens Steam, so that a later kernel does not wipe what the first has unlocked.
- **One package mutex** is taken by `NewBackend`, every backend method, and every call of the on-screen keyboard and the URL opener, while it calls Steam: the URL opener lets it go before it hands a URL to the opener it replaced, which reaches no Steam and may take a while to start a process. It does not depend on what Steam promises: the API page calls `SteamAPI_RunCallbacks` "safe to call from multiple threads simultaneously" and says nothing of the other calls. It also serializes `Language` and `PlayerName`, so the concurrency the socket allows never reaches Steam.
- **Two kernels** pump and upload on their own intervals, each upload carrying both kernels' changes, which is harmless.

### The calls

These are v1's, through 17 of v1's 18 functions, all but `SteamAPI_Shutdown`, and `ActivateGameOverlayToWebPage` for the URL opener, each a field of one private `api` struct bound with purego. No callback is read, so no Steam struct's layout is mirrored. v1's keyboard calls are the on-screen keyboard's, under *Overriding platform's keyboard and URL opener*.

| Method | Steam | Answers |
|---|---|---|
| `UnlockAchievement` | `SetAchievement` | `ErrAchievementRefused{Name}` on false: the name is not in the app's published configuration |
| `SetStat` | `SetStatInt32` | `ErrStatRefused{Name}` on false: unknown, of another type, or not settable by the client |
| `Store` | `StoreStats` | the private `errStoreFailed` on false; the outcome of one Steam accepted is a callback nothing reads |
| `Language` | `GetCurrentGameLanguage` | v1's table to BCP 47, `""` for a code not in it |
| `PlayerName` | `GetPersonaName` | the name the player's friends see |
| `ShowStorePage` | `IsOverlayEnabled`, then `ActivateGameOverlayToStore` with no flag; with the overlay off, `steam://store/<id>`, then `https://store.steampowered.com/app/<id>/`, through the URL opener `NewURLOpener` answered | whether one opened: the overlay always, a link when the URL opener opened it, and none with the overlay off when the game did not override platform's URL socket with it. A backend that could not reach Steam opens the links alone |
| `Update` | `SteamAPI_RunCallbacks` | `ErrUnavailable` once when Steam was not reached, otherwise nil |
| `Close` | none | nothing |

### Overriding platform's keyboard and URL opener

([storefront and storefrontsteam: Steam's keyboard and overlay override platform's](https://github.com/dvoyni/cog/issues/1206), decided in [text input and URLs](https://github.com/dvoyni/cog/issues/1188))

The on-screen keyboard and the URL opener are platform's, one seam for the system's and Steam's. steamworkshop answers a value for each, and the game's plugin gives platform each with `BindSocket`, listed after the system's plugin, host on the desktop, so its binding wraps what host binds. Each binding is handed what it replaces ([#1255](https://github.com/dvoyni/cog/issues/1255)): the URL opener keeps it and hands it every URL the overlay does not take, and the keyboard drops it.

| Call | Steam | Answers |
|---|---|---|
| keyboard `Show(window, field)` | `ShowFloatingGamepadTextInput`, single line, beside `field` | whether it opened, which it does on a Steam Deck and in Big Picture mode |
| keyboard `Hide(window)` | `DismissFloatingGamepadTextInput` | nothing |
| keyboard `CoveredArea(window)` | none | the empty rect: Steam does not tell, and its keyboard floats beside the field |
| URL opener `Open(url)` | `IsOverlayEnabled`, then `ActivateGameOverlayToWebPage` in its default mode, for an `http` or `https` URL; otherwise the replaced URL opener, the system's | nil from the overlay, which tells nothing of the page; the replaced opener's error otherwise, or `platform.ErrNoURLOpener` when nothing was bound |

- **Steam at each call.** Neither holds Steam: each reaches the process's Steam, which `NewBackend` opens, under the package mutex, so it may be made before or after the backend. While Steam is not open, the keyboard opens nothing and answers false, and the URL opener hands every URL to the one it replaced.
- **The keyboard takes no window,** since Steam's takes none. It is given `field` in window space, whole points, where Steam places its keyboard by the window's pixels: the two are one on a Steam Deck, whose scale is 1.
- **The overlay opens web pages alone.** A URL of another scheme, such as `steam://` or `mailto:`, goes to the replaced opener with the overlay on, as with it off. It goes to the replaced opener, not platform's `URLOpener` resource, which answers the Steam opener itself.
- **The store page falls back through the URL opener.** With the overlay off or Steam not open, a backend's `ShowStorePage` opens its links through the same opener a game overrides platform's URL socket with, so it carries no browser code of its own. It reaches that opener, not platform's `URLOpener` resource: only a job holding the resource's lock reaches it, and a backend is called by storefront, under storefront's lock alone. The opener is the value behind the resource once the game overrides ([#1206](https://github.com/dvoyni/cog/issues/1206)).
- **The backend finds the opener process-wide.** A backend is made in `Init`, before the kernel calls the override, so `NewURLOpener` keeps the opener it answers for a declared socket beside the process's Steam, under the package mutex, and every backend opens the store page through the last one. A game that does not override platform's URL socket with it gets the store page in the overlay alone, and `ShowStorePage` answers false otherwise ([#1255](https://github.com/dvoyni/cog/issues/1255)).
- **A test hands the URL opener a recording opener** in place of the system's, as the kernel hands it the one it replaces.

### Errors

([storefront and storefrontsteam: how their reports reach the kernel's logger](https://github.com/dvoyni/cog/issues/1048))

In `err.go`: `ErrUnavailable{Err}`, `ErrInitFailed{Result, Message}`, `ErrAchievementRefused{Name}`, `ErrStatRefused{Name}` and `ErrRelaunching{AppID}` are exported, and `errStoreFailed` is private. steamworkshop never logs: storefront tells each, at the levels its design gives. v1's `ErrInvalidConfig` and `ErrNoAppID` go.

### Building without cgo

A build without cgo that links steamworkshop beside the desktop plugins needs no tag: host and wgpunative call their systems through purego too, so one cgo shim is linked on Linux and macOS. purego carries no such shim on Windows. goffi, under the removed gogpu plugin, once carried a second shim, whose duplicate `_cgo_init` needed `-tags nofakecgo` until our goffi fork's change for cog#1254.

## Testing Decisions

([storefront and storefrontsteam: how they are tested on v2](https://github.com/dvoyni/cog/issues/1051))

No test opens Steam. Opening takes the function that loads the library, a test fills `api` with fakes, and the process-wide state is reset between tests. v1 had no tests.

| What is proved | Case |
|---|---|
| Opening | a library that does not load and a failed init each give a backend that accepts everything and answers `ErrUnavailable` from its first `Update` only; a relaunch gives `ErrRelaunching` and opens nothing; a zero `AppID` panics |
| Sharing | a second backend reuses the open Steam; another `AppID` panics; `ResetStats` acts once; a construction after a failed one tries again; after one backend's `Close`, another's calls still reach Steam |
| Serializing | calls from two kernels' jobs never overlap, under `-race`, seen to fail with the mutex taken out |
| Calls | each method against the fake `api`, the refusals and `errStoreFailed` among them |
| Language | a mapped code, and an unknown one answering `""` |
| Symbols | every name bound is found in all three libraries of `redist/steam`, on any OS, and the library of the OS running the test loads and binds, from `LibraryDir` and from the embedded copy |
| The keyboard | it opens Steam's floating keyboard beside the field and answers what Steam answers, false outside Big Picture; it hides it, covers nothing, and with no Steam open opens nothing |
| The URL opener | a web page opens in the overlay when it is enabled; with it off, with Steam not open, or for another scheme, the system opens the URL and its error is answered |
| Overriding | a game overriding platform's sockets with both, over a system's bindings, composes; the kernel's description shows each socket bound by the system's plugin, then the game's, and platform's resources reach Steam |

A search of v1's libraries for v1's 16 names found every one in each.

### By hand

The overlay's popup, the keyboard, the store page, the web page in the overlay, the relaunch and real uploads need Steam. `plugins/steamworkshop/cmd/steamcheck` is a command for them: it opens a window through host and wgpunative on Steam's test app 480, prints the language and the player's name, and on a key each unlocks an achievement, sets a stat, shows and hides the keyboard through platform, shows a store page, and opens a web page through platform. It is a command of its own, so that steamworkshop imports neither the window and GPU plugins nor render, and its plugin is a package of its own beside `main`. Its README gives numbered steps, each saying what to do and what should appear, for Windows, Linux and macOS.

## Out of Scope

- **What v1 left out:** cloud saves, which are Steam Auto-Cloud and need no code, reading anything back, handling callbacks, achievement progress, and deploy scripts.
- **A newer SDK** than v1's 1.65.

## Further Notes

### What changed from v1, and why

| v1 | v2 | Why |
|---|---|---|
| `steamplatform`, an Extension | `steamworkshop`, an adapter | storefront alone ends the backend, so there is no second lifecycle to order |
| opened at `Register` | opened in the constructor | the same place in the order, before gfx's device |
| `SteamAPI_Shutdown` at the end | never | kernels come and go in one process |
| one engine | one Steam shared, under a mutex | several kernels |
| `ErrNoAppID`, `ErrInvalidConfig`, `WithAppID`, `WithResetStats` | a panic; a typed `Config` | v2's composition errors and plain configs |
| the keyboard, a backend's | an on-screen keyboard overriding platform's | one seam serves the system's keyboard and Steam's |
