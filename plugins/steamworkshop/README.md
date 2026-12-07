# steamworkshop

`github.com/dvoyni/cog/plugins/steamworkshop` is the backend that gives
[storefront](../storefront) Steam: an adapter, not a plugin, implementing
storefront's `BackendSocket` over the Steamworks flat API, which it binds
through `ebitengine/purego` v0.11.0, without cgo, on Windows, Linux and macOS.
Beside it, it answers Steam's on-screen keyboard and a URL opener over Steam's
overlay, which a game binds to [platform](../platform)'s sockets after the
system's, the URL opener falling back to the one it replaces, the system's. It imports storefront, platform,
purego and the nested [`redist`](../../redist) module's `steam` package,
which holds Steam's library, and neither storefront nor platform imports it
or purego, so a game on another storefront builds neither. Its words are
storefront's and platform's, in storefront's
[CONTEXT.md](../storefront/CONTEXT.md) and platform's
[CONTEXT.md](../platform/CONTEXT.md).

## Features

- **Steam's overlay and its achievement popups.** Steam opens in `NewBackend`,
  called in the game's plugin's `Init`, so it is open before any plugin's
  `Start` creates the graphics device, and the overlay can hook it.
- **Started through Steam.** A release build started outside Steam is started
  again through it, the first process leaving with no message.
- **Never stopped by Steam.** With no Steam to reach, the game runs as if on
  no storefront, warned once.
- **Steam's language as a BCP 47 tag,** `""` for one Steam added later; the
  player's Steam name.
- **Steam's keyboard through platform,** on a Steam Deck and in Big Picture
  mode, opening beside the field and answering whether it opened.
- **Links in Steam's overlay,** opened through platform, over the game; with
  the overlay off or Steam not running, in the system's browser.
- **The store page in the overlay,** over the game, or with the overlay off
  in the Steam client, by its `steam://` link, and failing that on the web,
  both through the URL opener `NewURLOpener` answered: the same opener a game
  binds platform's URL socket with, not platform's `URLOpener` resource,
  which a backend cannot reach. A game that does not bind the socket
  with it gets the store page in the overlay alone.
- **A name Steam refuses is reported by that name,** an achievement or a stat
  missing from the app's Steamworks configuration.
- **Several kernels, one Steam.** Kernels come and go in the process, at once
  or one after another, and Steam works in each.

## Shape

- **`NewBackend(Config)`** opens Steam and answers a
  `storefront.BackendSocket` for the game's plugin to bind, and an error,
  `ErrRelaunching`, when Steam starts the game again.
- **`Config`** is what Steam opens with, below.
- **`NewOnScreenKeyboard`** answers a `platform.OnScreenKeyboardSocket`, for
  `BindSocket`, whose parameters it ignores:
  Steam's floating keyboard of one line, opening beside the field on a Steam
  Deck and in Big Picture mode and answering false elsewhere and while Steam
  is not open. It takes no window, places itself by the field's window-space
  coordinates as Steam would the window's pixels, one and the same on a Steam
  Deck, and covers nothing, since Steam does not tell where it is.
- **`NewURLOpener`** answers a `platform.URLSocket`, for `BindSocket`,
  which hands it the URL opener it replaces, the plugin binding it listed
  after the system's: an `http` or `https` URL opens
  in Steam's overlay when Steam is open with its overlay on, and any other
  URL, or any URL otherwise, through the replaced opener, the system's, or
  answers `platform.ErrNoURLOpener` when nothing was bound.
- **`ErrRelaunching`**, **`ErrUnavailable`**, **`ErrInitFailed`**,
  **`ErrAchievementRefused`** and **`ErrStatRefused`** are what it answers,
  under *Reports*.
- **[`redist/steam`](../../redist/steam)**, in the nested `redist` module,
  holds Steam's libraries, SDK 1.65's, gzipped, embedded in a build for
  development, and for a shipped game's build to copy beside its executable.
- **[`cmd/steamcheck`](cmd/steamcheck/README.md)** checks by hand, against a
  real Steam, what only it shows: the overlay and its popups, the keyboard, the
  store page, the relaunch and real uploads, in numbered steps for each OS.

## Config

`steamworkshop.Config{...}`, a plain value given to `NewBackend`, not a part
of the kernel's config: steamworkshop is no plugin.

| Field | Zero means | What it sets |
|---|---|---|
| `AppID` | `NewBackend` panics | the game's Steam app id, under which Steam opens and a build started outside Steam is started again |
| `ResetStats` | nothing is cleared | clears every stat and achievement the Steam account holds for the game as Steam opens, for development, beside wiping the game's own records |
| `LibraryDir` | the shipped places and the embedded copy alone | a folder holding Steam's library, looked in first, to which `NewBackend` joins the file name for the system, so one value serves every system |

A `Config` given after Steam opened is ruled by *Several kernels*.

## Kernel surface

None of its own: an adapter has no `NewPlugin`, `PluginName` or lifecycle. Its
values are what the game's plugin binds, each with `BindSocket`, to
storefront's [`BackendSocket`](../storefront/docs/design.md#the-seam),
through `kernel.Fill`, and to platform's `OnScreenKeyboardSocket` and
`URLSocket`. The game's plugin is listed after what the system's plugin
binds, such as host, so those two bindings are handed host's, and fill the
sockets when none is bound: the URL opener hands what the overlay does not
take to the one it replaces, and the keyboard drops it.

## Binding

The game's plugin, listed after host, makes the backend in its `Init` and
binds it, and binds platform's on-screen keyboard and URL opener to Steam's. It never closes the backend:
storefront does, after the last upload.

```go
func (p *game) Init(c *kernel.Configurator, _ any) error {
	backend, err := steamworkshop.NewBackend(steamworkshop.Config{AppID: steamAppID})
	if err != nil {
		return err // steamworkshop.ErrRelaunching
	}
	c.BindSocket(kernel.Fill[storefront.BackendSocket](backend))
	c.BindSocket[platform.OnScreenKeyboardSocket](steamworkshop.NewOnScreenKeyboard)
	c.BindSocket[platform.URLSocket](steamworkshop.NewURLOpener)
	// ...
	return nil
}
```

The game then shows the keyboard and opens links through platform's
`OnScreenKeyboard` and `URLOpener` resources, as it does on any OS. The kernel's
description shows each socket bound by host, then by the game's plugin.

## Steam's library

A shipped game carries Steam's library beside the executable, or in its
`.app`'s `Contents/Frameworks` on macOS, unzipped from
[`redist/steam`](../../redist/steam):

| OS | Library |
|---|---|
| Windows | `steam_api64.dll` |
| Linux | `libsteam_api.so` |
| macOS | `libsteam_api.dylib` |

`NewBackend` loads it by its absolute path, never by name, from the first
place that holds it:

1. `Config.LibraryDir`, if set;
2. beside the executable, symlinks resolved, or `Contents/Frameworks` when the
   executable is in a `.app`;
3. the copy embedded in the build, written once to
   `os.UserCacheDir()/cog/steam_api-1.65-<hash>/`, the hash naming the
   embedded copy, and loaded from there.

So `go run` and `go test` need nothing. The `nolibraries` build tag leaves the
embedded copy out of a shipped executable; a library then found nowhere is a
`redist.ErrNotFound` naming the file and every folder looked in, and the game
runs without Steam, as below. A shipped macOS build must carry it in
`Contents/Frameworks`: the hardened runtime refuses a library written at run
time without the game's signature. A library older than SDK 1.65 may lack a
function steamworkshop binds, and is then not loaded: the game runs without
Steam, its warning naming the function.

## Relaunching

When a release build is started outside Steam, `NewBackend` answers
`ErrRelaunching` and opens nothing: Steam starts the game again through
itself. The game's plugin returns it from `Init`, `Spawn` answers it wrapped,
and `main` exits with no message and status 0. Nothing is on screen by then.

```go
if _, err := supervisor.Spawn(configs, workerCount, plugins...); err != nil {
	if _, relaunching := errors.AsType[steamworkshop.ErrRelaunching](err); relaunching {
		return // Steam starts the game again
	}
	log.Fatal(err)
}
```

A `steam_appid.txt` holding the app id beside the executable, in the folder
the game runs from, turns the check off, as in development.

When other kernels already run, `Spawn` answers the error all the same and
touches none of them: ending the application, with `Supervisor.Quit`, is the
game's. So the backend is best constructed in the first kernel spawned.
steamworkshop never ends the process.

## Running without Steam

When the library is found nowhere, does not load or lacks a function, or Steam
does not open, as
when its client is not running, `NewBackend` answers a backend that accepts
every call and sends it nowhere, as storefront's headless backend does, and no
error. Its first `Update` answers `ErrUnavailable`, wrapping why, and later
ones nil, so storefront tells it once. The game goes on as if on no
storefront, its language and the player's name `""` and no keyboard, but for
the store page, which it still opens by its `steam://` link, and failing that
on the web, through the URL opener, which hands them to the system's while
Steam is not open. Its links open in the system's browser.

The next `NewBackend`, in a kernel spawned later, tries Steam again.

## Several kernels

Steam is the process's. The first `NewBackend` that reaches Steam opens it with
its `Config`, and every later one, in any kernel, answers a backend over that
same Steam, loading and asking nothing again:

- **The `Config` that opened Steam is in force.** A later `AppID` other than
  it panics, a process being one Steam app, and a later `ResetStats` does
  nothing, so a later kernel does not wipe what an earlier one unlocked.
- **Steam is never shut down.** A backend's `Close` does nothing, and Steam
  stays open until the process ends, so a kernel destroyed leaves Steam working
  for the next. A spawn that fails leaves Steam open as well, and the next
  `NewBackend` uses it.
- **Calls reach Steam one at a time,** every kernel's, `Language` and
  `PlayerName` included, and the on-screen keyboard's and the URL opener's.
- **Each kernel uploads on its own interval,** each upload carrying every
  kernel's changes.

## Reports

steamworkshop answers errors and never logs: storefront tells each through
the kernel's Logger, at the level its [Reports](../storefront/docs/design.md#reports)
give.

| Error | Answered by | When |
|---|---|---|
| `ErrRelaunching{AppID}` | `NewBackend` | Steam starts the game again; not logged, since `main` exits |
| `ErrUnavailable{Err}` | the first `Update` of a backend Steam was not reached for | the library was found nowhere, a `redist.ErrNotFound`, did not load or lacks a function, or Steam did not open |
| `ErrInitFailed{Result, Message}` | inside `ErrUnavailable` | `SteamAPI_InitFlat` failed, with Steam's own result code and message |
| `ErrAchievementRefused{Name}` | `UnlockAchievement` | the name is not in the app's published Steamworks configuration |
| `ErrStatRefused{Name}` | `SetStat` | the stat is unknown, not an integer, or not settable by the client |

A `Store` that Steam would not queue answers a private error; storefront tries
the upload again at its next interval.

## Building

It builds without cgo for Windows, Linux and macOS. For any other OS the
package holds its doc comment alone, so a build calling `NewBackend` there
fails to compile.

A build without cgo needs no tag: host and wgpunative call their
systems through purego too, so one cgo shim is linked.

See [docs/design.md](docs/design.md) for the design and why it is this way.
