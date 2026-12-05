# storefrontsteam

`github.com/dvoyni/cog/plugins/storefrontsteam` is the backend that gives
[storefront](../storefront) Steam: an adapter, not a plugin, implementing
storefront's `BackendSocket` over the Steamworks flat API, which it binds
through `ebitengine/purego` v0.11.0, without cgo, on Windows, Linux and macOS.
It imports storefront, purego and [`libs/desktop`](../../libs/desktop), which
opens a link with the system's own command, and storefront imports neither it
nor purego, so a game on another storefront builds neither. Its words are storefront's, in
[CONTEXT.md](../storefront/CONTEXT.md).

## Features

- **Steam's overlay and its achievement popups.** Steam opens in `NewBackend`,
  called in the game's plugin's `Init`, so it is open before any plugin's
  `Start` creates the graphics device, and the overlay can hook it.
- **Started through Steam.** A release build started outside Steam is started
  again through it, the first process leaving with no message.
- **Never stopped by Steam.** With no Steam to reach, the game runs as if on
  no storefront, warned once.
- **Steam's language as a BCP 47 tag,** `""` for one Steam added later; the
  player's Steam name; and Steam's keyboard, on a Steam Deck and in Big
  Picture mode, answering whether it opened.
- **The store page in the overlay,** over the game, or with the overlay off
  in the Steam client, by its `steam://` link, and failing that on the web.
- **A name Steam refuses is reported by that name,** an achievement or a stat
  missing from the app's Steamworks configuration.
- **Several kernels, one Steam.** Kernels come and go in the process, at once
  or one after another, and Steam works in each.

## Shape

- **`NewBackend(Config)`** opens Steam and answers a
  `storefront.BackendSocket` for the game's plugin to bind, and an error,
  `ErrRelaunching`, when Steam starts the game again.
- **`Config`** is what Steam opens with, below.
- **`ErrRelaunching`**, **`ErrUnavailable`**, **`ErrInitFailed`**,
  **`ErrAchievementRefused`** and **`ErrStatRefused`** are what it answers,
  under *Reports*.
- **`redist/`** holds Steam's libraries, SDK 1.65's, for a game's build to
  copy beside its executable.
- **[`cmd/steamcheck`](cmd/steamcheck/README.md)** checks by hand, against a
  real Steam, what only it shows: the overlay and its popups, the keyboard, the
  store page, the relaunch and real uploads, in numbered steps for each OS.

## Config

`storefrontsteam.Config{...}`, a plain value given to `NewBackend`, not a part
of the kernel's config: storefrontsteam is no plugin.

| Field | Zero means | What it sets |
|---|---|---|
| `AppID` | `NewBackend` panics | the game's Steam app id, under which Steam opens and a build started outside Steam is started again |
| `ResetStats` | nothing is cleared | clears every stat and achievement the Steam account holds for the game as Steam opens, for development, beside wiping the game's own records |

A `Config` given after Steam opened is ruled by *Several kernels*.

## Kernel surface

None of its own: an adapter has no `NewPlugin`, `PluginName` or lifecycle, so
there is no plugin order to keep. It is the value the game's plugin binds to
storefront's [`BackendSocket`](../storefront/docs/design.md#the-seam).

## Binding

The game's plugin, listed anywhere, makes the backend in its `Init` and binds
it. It never closes it: storefront does, after the last upload.

```go
func (p *game) Init(c *kernel.Configurator, _ any) error {
	backend, err := storefrontsteam.NewBackend(storefrontsteam.Config{AppID: steamAppID})
	if err != nil {
		return err // storefrontsteam.ErrRelaunching
	}
	c.BindSocket[storefront.BackendSocket](backend)
	// ...
	return nil
}
```

## Steam's library

Steam's library ships beside the executable, copied from `redist/`:

| OS | Library |
|---|---|
| Windows | `steam_api64.dll` |
| Linux | `libsteam_api.so` |
| macOS | `libsteam_api.dylib` |

`NewBackend` looks for it beside the executable, symlinks resolved, and then
lets the system search for it by name. A library older than SDK 1.65 may lack a
function storefrontsteam binds, and is then not loaded: the game runs without
Steam, its warning naming the function.

## Relaunching

When a release build is started outside Steam, `NewBackend` answers
`ErrRelaunching` and opens nothing: Steam starts the game again through
itself. The game's plugin returns it from `Init`, `Spawn` answers it wrapped,
and `main` exits with no message and status 0. Nothing is on screen by then.

```go
if _, err := supervisor.Spawn(configs, workerCount, plugins...); err != nil {
	if _, relaunching := errors.AsType[storefrontsteam.ErrRelaunching](err); relaunching {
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
storefrontsteam never ends the process.

## Running without Steam

When the library does not load or lacks a function, or Steam does not open, as
when its client is not running, `NewBackend` answers a backend that accepts
every call and sends it nowhere, as storefront's headless backend does, and no
error. Its first `Update` answers `ErrUnavailable`, wrapping why, and later
ones nil, so storefront tells it once. The game goes on as if on no storefront, its language and the player's
name `""` and no keyboard, but for the store page, which it still asks the
system to open by its `steam://` link, and failing that on the web.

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
  `PlayerName` included.
- **Each kernel uploads on its own interval,** each upload carrying every
  kernel's changes.

## Reports

storefrontsteam answers errors and never logs: storefront tells each through
the kernel's Logger, at the level its [Reports](../storefront/docs/design.md#reports)
give.

| Error | Answered by | When |
|---|---|---|
| `ErrRelaunching{AppID}` | `NewBackend` | Steam starts the game again; not logged, since `main` exits |
| `ErrUnavailable{Err}` | the first `Update` of a backend Steam was not reached for | the library did not load or lacks a function, or Steam did not open |
| `ErrInitFailed{Result, Message}` | inside `ErrUnavailable` | `SteamAPI_InitFlat` failed, with Steam's own result code and message |
| `ErrAchievementRefused{Name}` | `UnlockAchievement` | the name is not in the app's published Steamworks configuration |
| `ErrStatRefused{Name}` | `SetStat` | the stat is unknown, not an integer, or not settable by the client |

A `Store` that Steam would not queue answers a private error; storefront tries
the upload again at its next interval.

## Building

It builds without cgo for Windows, Linux and macOS. For any other OS the
package holds its doc comment alone, so a build calling `NewBackend` there
fails to compile.

A build without cgo that also links gogpu needs `-tags nofakecgo` on Linux and
macOS: purego and goffi, under gogpu, each carry a cgo shim, and the link fails
with a duplicate `_cgo_init`. Windows needs no tag. steamcheck's
[README](cmd/steamcheck/README.md#building) builds it so on each OS.

See [docs/design.md](docs/design.md) for the design and why it is this way.
