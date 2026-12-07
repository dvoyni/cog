# storefront: design

The design of `github.com/dvoyni/cog/plugins/storefront`, the plugin through
which a game unlocks achievements, sets stats, asks its storefront for the
player's language and name, and shows the game's store page. It is v1's
platform Slot carried over and reshaped onto the v2 kernel, mapped in
[its wayfinder map](https://github.com/dvoyni/cog/issues/1044); each section
links the ticket that holds its decisions. The vocabulary is in
[`CONTEXT.md`](../CONTEXT.md). The backend over Steam is
[steamworkshop](../../steamworkshop/docs/design.md).

Status: built, every section, ticket by ticket on the
[map](https://github.com/dvoyni/cog/issues/1044), from
[storefront: unlocks, stats, reads and the keyboard over a bound backend](https://github.com/dvoyni/cog/issues/1060)
to [storefront: README and AGENTS.md](https://github.com/dvoyni/cog/issues/1064).
The on-screen keyboard has since moved to
[platform](../../platform/docs/design.md), in
[storefront and storefrontsteam: Steam's keyboard and overlay override platform's](https://github.com/dvoyni/cog/issues/1206),
so that one seam serves the system's keyboard and a storefront's.

## Problem Statement

A game that ships on a storefront tells it what the player has earned, and the
storefront shows it. That means calls into a service the game does not control:
it may be missing, refuse a name, throttle uploads, or fail one. A game should
not have to know which service it ships on, batch or throttle its own calls, or
lose an unlock made just before it quits.

v1's platform did this on v1's kernel, with commands, a required Port and a
subscription to the last update of a frame. v2 has none of the three, and its
kernels come and go.

## Solution

storefront is an interface plugin over a backend the game chooses. A task that
holds the `Storefront` resource's write lock unlocks an achievement or sets a
stat, and the call reaches the backend at once. A task that holds its read lock
asks the language or the player's name. The game schedules one task, the pump,
on its update beat. The pump gives the backend its turn and uploads what is
pending, at most once every `Config.StoreInterval`. What is left goes up when
the kernel is destroyed.

The behaviour is v1's. Only what v2 forces is changed, and *What changed from
v1, and why* lists it.

## User Stories

The actors are a **game developer** composing a game that ships on a storefront,
a **backend author** binding storefront's socket, and a **test author** testing
a game that uses it.

### Telling the storefront

1. As a game developer, I want to unlock an achievement by its name, as it happens, without batching, so that an unlock is one line.
2. As a game developer, I want to unlock an achievement already earned without harm, so that I can send all of my own records again at every start.
3. As a game developer, I want to set a stat to an absolute value, so that sending it again catches up a storefront that lost a write.
4. As a game developer, I want uploads throttled for me, so that I never think about the storefront's rate limit.
5. As a game developer, I want an upload that failed to be tried again later, so that a moment offline loses nothing.
6. As a game developer, I want what is pending uploaded when the kernel is destroyed, an unlock from my own plugin's `Stop` included, so that quitting loses nothing.

### Asking the storefront

7. As a game developer, I want the language the storefront runs the game in as a BCP 47 tag, from any job scheduled from `Start` on, so that I can pick the game's language before the first frame.
8. As a game developer, I want the name the player goes by, to offer as their own.
9. As a game developer, I want both empty when the storefront has none, so that I fall back to my own choice.

### The store page

10. As a game developer, I want to show the player my game's store page, where they wishlist or buy it themselves, and to know in the same call whether it opened, so that a build on no storefront opens my own link instead.

([storefront and storefrontsteam: open the store page, v1's ShowStorePageCmd](https://github.com/dvoyni/cog/issues/1123))

### Composing and reports

11. As a game developer, I want to choose a storefront by binding its backend, so that nothing else in my game names it.
12. As a game developer, I want a kernel with no backend to panic in `Spawn`, so that forgetting Steam cannot lose every unlock in silence.
13. As a game developer, I want a backend for a build on no storefront.
14. As a game developer, I want a name the storefront refuses reported once, as an error, so that I find it while developing.
15. As a game developer, I want an upload that fails, and a storefront that cannot be reached, to be warnings, so that neither stops my game.

### Backends and tests

16. As a backend author, I want my calls made one at a time but for two reads, so that I need no lock against storefront.
17. As a backend author, I want `Close` to be the last call I get, after the last upload.
18. As a test author, I want to pass the pump any time I like, so that a test of the interval never sleeps.
19. As a test author, I want to list a backend that does nothing, and reach it.

## Implementation Decisions

### The package and the plugin

([storefront on the kernel: what a game records and reads, its socket and Tasks, and what paces the pump](https://github.com/dvoyni/cog/issues/1045))

- **A package of its own,** `github.com/dvoyni/cog/plugins/storefront`, importing the kernel alone.
- **`storefront.PluginName`** is `"storefront"`. `Dependencies` names none. A plugin that uses storefront is listed after it.
- **`Config`,** under `PluginName`, given as a pointer and read with `kernel.PluginConfigOrDefault`: `StoreInterval`, the shortest gap between two uploads. Zero means 5 s, and a negative one panics in `Init`.
- **Kernel surface:**
  - resources: it installs `Tasks` and `Storefront`, and reads none;
  - events: it publishes none and subscribes to none, so it has no `Handlers`;
  - sockets: it declares `BackendSocket`, exclusive and required, and binds none.
- **Nothing is pinned.** v1 called its backend from any goroutine, and so does storefront.

### The resource

([storefront on the kernel](https://github.com/dvoyni/cog/issues/1045))

```go
// Storefront is the resource of the storefront's reads, under
// kernel.Read[storefront.Storefront], from any job scheduled from Start on.
type Storefront interface {
	// Language answers the language the storefront runs the game in, as a
	// BCP 47 tag such as "en", "pt-BR" or "zh-Hans", and "" for none.
	Language() string
	// PlayerName answers the name the player goes by, and "" for none.
	PlayerName() string
}

// ElevateStorefront answers the Storefront a job holds the write lock on as a
// WriteStorefront. Only the write handle gives it.
func ElevateStorefront(handle kernel.Write[Storefront]) WriteStorefront

// WriteStorefront is a Storefront that is told things; it is no resource.
type WriteStorefront interface {
	Storefront
	// UnlockAchievement marks the named achievement earned.
	UnlockAchievement(name string)
	// SetStat sets the named stat to value, never adding to it.
	SetStat(name string, value int32)
	// ShowStorePage shows the storefront's page for appID, and reports
	// whether anything opened.
	ShowStorePage(appID uint32) bool
}
```

- **Every call reaches the backend on the spot,** as `platform.FS` and `gfx.Device` reach theirs. There is no queue: sfx has one because a flush applies everything at once, and nothing here does. A job therefore waits for the lock while the pump runs.
- **The write lock serializes the calls,** as v1's lock on its state did, but for `Language` and `PlayerName`, which several jobs may call at once under the read lock.
- **The value is a private type** that cannot be asserted into writing from a read handle.
- **An unlock or a stat answers nothing.** A refused one is reported once per name (*Reports*), since no caller can act on it. One that was accepted marks an upload pending.

### The pump

([storefront on the kernel](https://github.com/dvoyni/cog/issues/1045))

`storefront.Tasks{Pump *kernel.Task[time.Duration, kernel.NoResult]}`. Its body is a named function in `tasks.go`, under `kernel.Write[Storefront]`. In order, it adds the time it is given to the time since the last attempt, calls the backend's `Update` and reports its error, and calls `Store` when something is pending and `StoreInterval` has passed since the last attempt, successful or not.

- **The game schedules it,** storefront nowhere: tracks are the application's, so storefront cannot know one. It passes the beat's `Delta + Lost` and joins the job into the handler's out dependency, as it does with `sfx.Tasks.Flush`:

  ```go
  pumped := ex.Schedule(tasks.Pump, beat.Delta+beat.Lost, unlocked.Handle())
  return beat, ex.Join(in, pumped.Handle())
  ```

- **The update beat is the documented choice.** After a stall its catch-up steps pump several times in a row, where v1 pumped once per frame, which is harmless.
- **The time is the argument,** so storefront does not depend on metronome.
- **The first upload does not wait** for an interval.
- **A failed upload leaves everything pending** until the next interval.
- **A game that never schedules it uploads nothing** until the kernel is destroyed, and the doc comment says so.

### Lifetime

([storefront: the last upload and the backend's close when a kernel is destroyed](https://github.com/dvoyni/cog/issues/1046))

- **`Init`** declares the socket and installs the resources. The state the resource's value works on keeps the socket and reaches the bound backend through it at each call, as sfx's does, since the socket resolves before any `Start`. **`Start`** only notes that the spawn got that far, for `Destroy`.
- **`Stop` does nothing.** It runs in reverse plugin order, so before metronome's when metronome is listed first: a beat may still publish after it and a game's job still unlock something.
- **`Destroy` ends the backend,** after the kernel's last job. It uploads once if something is pending, whatever the interval, never retrying, and then calls `Close`. It takes no lock, since nothing else runs, and every unlock, from a game's `Stop` or a late job, is in that upload.
- **If `Start` never ran,** because the spawn failed before it, `Destroy` does neither, which it tells by the note `Start` leaves. The socket panics when read before it resolves, and no job of a user of storefront has run. The backend then stays open.
- **The plugin holds the state the resource's value works on,** as gfx holds its device, so that `Destroy` reaches it; it never holds the resource.

### The seam

([storefront on the kernel](https://github.com/dvoyni/cog/issues/1045), [the last upload and the backend's close](https://github.com/dvoyni/cog/issues/1046))

```go
type BackendSocket interface {
	UnlockAchievement(name string) error
	SetStat(name string, value int32) error
	Store() error
	Language() string
	PlayerName() string
	ShowStorePage(appID uint32) bool
	Update() error
	Close()
}
```

These are v1's methods and contract, `ShowStorePage` the one v1 gained after the snapshot the port started from, but for its keyboard's two, which are platform's on-screen keyboard, alone in `sockets.go`, its doc comments v1's reworded for v2:

- what a backend is told is final, never incremental;
- unlocking an achievement already earned is no error;
- `Store` is called at most once an interval, and once more at the end, and a backend never retries on its own;
- `Update` is called once per pump, and its error is a failure nothing else could have reported. storefront logs it each time, so the backend sees to saying a lasting one once;
- `Language` and `PlayerName` may be called at the same time as each other, and every other call runs alone;
- `Close` is the last call, and is made by storefront alone.

A backend is bound in an `Init`, wherever its plugin is listed: the headless plugin binds its own, which the game lists, and the game's plugin constructs steamworkshop's and binds it.

### Reports

([storefront and storefrontsteam: how their reports reach the kernel's logger](https://github.com/dvoyni/cog/issues/1048))

Every report is storefront's; a backend answers errors and never logs. As in sfx, a mistake in the game is `LogErr` and a fact about the machine is `LogWarn`.

| Report | Told by | Once key |
|---|---|---|
| An achievement refused | `LogErrOnce`, from `UnlockAchievement` | `"storefront: achievement refused: "` + name |
| A stat refused | `LogErrOnce`, from `SetStat` | `"storefront: stat refused: "` + name |
| An upload that failed | `LogWarnOnce`, from `Pump` or `Destroy` | `"storefront: upload failed"` |
| Whatever `Update` answers | `LogWarn`, from `Pump` | none |

- **The keys are never forgotten:** a refused name stays refused, and a failing upload is told once for the run.
- **`Destroy` answers nil** when its upload fails, since the kernel passes a plugin's `Destroy` error to `LogErr`.
- **The logger** is `configurator.Logger()`, kept from `Init` in the state behind the resource, since `UnlockAchievement` and `SetStat` take no `*kernel.Kernel`.
- **Nothing is wrapped,** and storefront has no error type of its own: the backend's error carries the name.

### The headless backend

([storefront: where the empty backend goes](https://github.com/dvoyni/cog/issues/1047), [storefront/headless: a plugin binding storefront's backend](https://github.com/dvoyni/cog/issues/1332))

`headless.Backend`, in `plugins/storefront/headless`, is v1's noplatform carried over. Every unlock, stat and upload succeeds and goes nowhere, `Language` and `PlayerName` answer `""`, `ShowStorePage` answers false, and the rest do nothing. It records nothing, and has no dependencies and no build tags, so a web build lists it.

- **A plugin, as every implementation of a socket is:** `headless.NewPlugin()`, named `"storefront/headless"` for its path, fills `BackendSocket` with `kernel.Fill` in its `Init`. A game on no storefront lists it beside storefront and binds nothing itself. It names no dependencies and may be listed anywhere; another backend bound before it fails the spawn.
- **Only the plugin makes the backend.** A test reaches it through `headless.Config.TakeBackend`, which the plugin hands it in its `Init`; nil hands it to nobody.

## Testing Decisions

([storefront and storefrontsteam: how they are tested on v2](https://github.com/dvoyni/cog/issues/1051))

A test drives storefront through a real kernel: a test plugin schedules the jobs and `Tasks.Pump`, over a private recording `fakeBackend` in `fakebackend_test.go`, and asserts on the calls it got and on what the kernel logged. Intervals are the durations handed to `Pump`, so nothing sleeps. v1's `internal/plugin_test.go` is the prior art.

| What is proved | Case |
|---|---|
| The interval | changes go up together, the first at once, at most one upload an interval |
| Retry | a failed upload stays pending, goes up at the next interval, and is warned of once |
| Refusal | a refused name is an error once, marks nothing pending, and does not stop the others |
| Reads | language and player name are the backend's |
| The store page | it reaches the backend with the app's id, and answers whether one opened |
| The end | what is pending goes up once, whatever the interval, and then `Close`, the last call; nothing pending, no upload |
| Late unlocks | one from a game's `Stop`, and one from a beat after storefront's `Stop`, are in the last upload |
| A failed spawn | one that fails before storefront's `Start` makes no call to the backend |
| Reports | each at its level; a failing last upload warns and `Destroy` answers nil |
| Composition | a negative `StoreInterval`, and a kernel with no backend, panic |
| Concurrency | jobs reading, unlocking and pumping at once, under `-race`, seen to fail with the write lock taken as a read lock |
| Allocation | a steady `Pump`, and a repeated `UnlockAchievement` and `SetStat`, allocate nothing over the fake backend; skipped under `-race` |
| The headless backend | each method answers as *The headless backend* says, on the backend `Config.TakeBackend` is handed; storefront runs on it in a kernel listing the plugin, with nothing logged |

- **Not carried over from v1:** the catch-up step, pumping being the game's schedule, and calls after `Stop`, since no job is left to make one.
- **No harness for games,** as v1 had none: a game's test lists the headless plugin or binds a fake of its own.

## Out of Scope

- **What v1 left out:** cloud saves, reading anything back, achievement progress.
- **Other storefronts,** Epic among them.

## Further Notes

### What changed from v1, and why

| v1 | v2 | Why |
|---|---|---|
| `platform` | `storefront` | `platform` is v2's windows and filesystems |
| commands | the `Storefront` resource and `WriteStorefront` | v2 has no commands, and a task's arg is pointer-free |
| `UnlockAchievementsCmd{Names}`, `SetStatsCmd{Stats}` | one unlock or stat per call | a task holds the lock across its calls, so there is nothing to batch |
| `ShowTextInput`, `HideTextInput` and `TextField` | platform's on-screen keyboard | one seam serves the system's keyboard and a storefront's, which overrides it |
| every call serialized | all but `Language` and `PlayerName` | a read lock is shared |
| `BackendPort` | `BackendSocket` | v2's sockets |
| pump on the last update of a frame | `Tasks.Pump`, scheduled by the game | v2's tracks are the application's |
| wall time | the time the pump is given | the same shape as `sfx.Tasks.Flush` |
| upload and close in `Stop` | in `Destroy` | it is the first point no unlock can follow |
| `closed` state | gone | no job runs after `Destroy` |
| `ErrInvalidConfig`, a negative interval taken as the default, `WithStoreInterval` | panics; a plain `Config` | v2's composition errors |
| noplatform, an Extension | the `storefront/headless` plugin | v2's implementations of a socket are plugins |

`Store` and `StoreInterval` keep v1's names, though the glossary's word is *Upload*.

### Kept from v1 against Steam's advice

`StoreInterval` defaults to 5 s, where [ISteamUserStats](https://partner.steamgames.com/doc/api/ISteamUserStats) says of `StoreStats` that "Call frequency should be on the order of minutes, rather than seconds", and that it is "required to display the achievement unlock notification dialog". Uploads happen only when something changed, so most intervals make none. Changing the default is for after the port.
