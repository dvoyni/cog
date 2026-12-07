# storefront

`github.com/dvoyni/cog/plugins/storefront` is the plugin through which a game
tells the storefront it ships on what the player has earned, and asks it the
player's language, name and the game's store page, without knowing which
storefront it is. It is an interface plugin, as [sfx](../sfx) is: a backend
binds its socket, [steamworkshop](../steamworkshop) on Steam, or the
[`storefront/headless`](headless) plugin for a game that ships on none and
for tests. It imports [kernel](../../kernel) alone, and knows nothing of
windows or input. A storefront's on-screen keyboard is
[platform's](../platform), which steamworkshop binds in place of the system's.

## Features

- **An unlock is one line,** made as it happens, with no batching. Unlocking
  an achievement already earned does no harm, so a game sends all of its own
  records again at every start.
- **A stat is set, never added to,** so sending it again catches up a
  storefront that lost a write. The game's own records are the source of
  truth; nothing is read back from the storefront.
- **Uploads are throttled for the game.** Changes go up together, at most
  once every `Config.StoreInterval`; the first does not wait, and one that
  failed is tried again at the next interval.
- **Quitting loses nothing.** What is still pending when the kernel is
  destroyed goes up once, after its last job, whatever the interval, an
  unlock from the game's own `Stop` or from a beat after storefront's `Stop`
  included; then the backend is closed, the last call it gets. After a spawn
  that failed before storefront's `Start`, the backend is left open.
- **The language and the player's name,** as a BCP 47 tag and a name, both
  empty when the storefront has none, from any job scheduled from `Start` on.
- **The store page,** where the player wishlists or buys the game
  themselves, shown by its id on the storefront and answering whether it
  opened; a game with no storefront opens its own link.
- **Never stopped by a storefront.** What it refuses or fails at is logged
  (*Reports*), and the game goes on.
- **Zero allocations per steady pump,** unlock and stat over a backend that
  allocates none, which the tests assert.

## Shape

- **`Plugin`**, from `NewPlugin()`, is storefront, named **`PluginName`**,
  `"storefront"`. **`Config`** is its part of the kernel's config, below.
- **`Tasks.Pump`** is the task the game schedules on each update beat, given
  the beat's `Delta + Lost`. It gives the backend its turn and uploads when an
  upload is due.
- **`Storefront`** is the resource of the reads, `Language` and `PlayerName`,
  under `kernel.Read[storefront.Storefront]`. Under its write lock,
  **`ElevateStorefront`** answers the **`WriteStorefront`** that is told
  things: `UnlockAchievement`, `SetStat` and `ShowStorePage`. Every call
  reaches the backend on the spot.
- **`BackendSocket`** is the seam, which only a backend sees.
- **`headless.NewPlugin()`**, in the `headless` subpackage, is the plugin
  binding the backend over no storefront: every unlock, stat and upload
  succeeds and goes nowhere, it answers no language and no name, and opens no
  store page. It has no dependencies and no build tags, so a web build lists
  it, and a test takes its backend through `headless.Config.TakeBackend`.

## Config

`storefront.PluginName: &storefront.Config{...}`, read in `Init`. A config of
another type than `*Config` panics.

| Field | Zero means | What it sets | Panics when |
|---|---|---|---|
| `StoreInterval` | 5 s | the shortest gap between two uploads, measured in the time `Tasks.Pump` is given | negative |

## Kernel surface

- **Resources it installs:** `Tasks` (`Pump`), read in a later plugin's
  `Init`, for the game to schedule; and `Storefront`, read under
  `kernel.Read[storefront.Storefront]` for the language and the player's
  name, and written under `kernel.Write[storefront.Storefront]`, through
  `ElevateStorefront`, to unlock, set a stat or show the store page.
- **Resources it reads from other plugins:** none.
- **Tasks it offers:** `Tasks.Pump`, holding the `Storefront`'s write lock,
  which storefront schedules nowhere.
- **Events it publishes:** none.
- **Events it subscribes to:** none, so it has no `Handlers` resource.
- **Sockets it declares:** `BackendSocket`, exclusive and not optional, so a
  kernel no backend binds panics in `Spawn`: bound by the steamworkshop
  plugin or the `storefront/headless` plugin, whichever the game lists.
- **Sockets it binds:** none.

storefront names no dependencies, and a plugin that uses it is listed after
it, since its `Init` reads `storefront.Tasks`. The plugin binding the backend
may be listed anywhere. Nothing of it is pinned to the main thread: the
backend is called from whichever goroutine runs the job.

## Reports

Every report is storefront's, through the kernel's Logger; a backend answers
errors and never logs.

| What storefront learns | How it is logged | Once key |
|---|---|---|
| The backend refused an achievement | `LogErrOnce`, from `UnlockAchievement` | `"storefront: achievement refused: "` + name |
| The backend refused a stat | `LogErrOnce`, from `SetStat` | `"storefront: stat refused: "` + name |
| An upload failed | `LogWarnOnce`, from `Pump` or `Destroy` | `"storefront: upload failed"` |
| The backend's `Update` answered an error | `LogWarn`, from `Pump`, every time | none |

A refused name marks nothing pending, and the calls after it go on.
`Destroy` answers nil when its upload fails.

## Wiring

On Steam, the game lists the steamworkshop plugin, after host, and binds no
backend itself. steamworkshop opens Steam in its `Init`, so that Steam is
open before any plugin's `Start` creates the graphics device:

```go
config := map[kernel.PluginName]any{
	steamworkshop.PluginName: &steamworkshop.Config{AppID: steamAppID},
}
if _, err := supervisor.Spawn(config, runtime.GOMAXPROCS(0),
	platform.NewPlugin(),
	host.NewPlugin(),
	steamworkshop.NewPlugin(), // the backend, over Steam
	storefront.NewPlugin(),
	&game{},
); err != nil {
	return err // steamworkshop.ErrRelaunching: main exits quietly
}
```

A build on no storefront, or a test, lists the headless plugin instead:

```go
if _, err := supervisor.Spawn(config, runtime.GOMAXPROCS(0),
	storefront.NewPlugin(),
	headless.NewPlugin(), // the backend, over no storefront
	&game{},
); err != nil {
	return err
}
```

storefront schedules `Pump` nowhere. A handler of the update beat schedules it
with the beat's `Delta + Lost` and **returns it in its out dependency**, so
the track's in-flight limit sees it:

```go
storefrontTasks, _ := c.Resource[storefront.Tasks]()
c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
	pumped := ex.Schedule(storefrontTasks.Pump, beat.Delta+beat.Lost, in)
	return beat, pumped.Handle()
})
```

A game that never schedules it gives the backend no turn, and uploads nothing
until the kernel is destroyed.

A job the game schedules when its own records change, such as a win, tells
the storefront what they say, under the write lock, elevated:

```go
func recordWin(_ *kernel.Kernel, winCount int32, handle kernel.Write[storefront.Storefront]) kernel.NoResult {
	writable := storefront.ElevateStorefront(handle)
	writable.UnlockAchievement("ACH_FIRST_WIN")
	writable.SetStat("STAT_WINS", winCount)
	return kernel.NoResult{}
}
```

A job asks it under the read lock, from `Start` on:

```go
func pickLanguage(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Read[storefront.Storefront], chosen kernel.Write[*settings]) kernel.NoResult {
	if tag := handle.Get().Language(); tag != "" {
		chosen.Get().language = tag
	}
	return kernel.NoResult{}
}
```

See [docs/design.md](docs/design.md) for the design and why it is this way,
and [CONTEXT.md](CONTEXT.md) for its words.
