# Spec: every implementation is a plugin that binds itself

Status: a spec, nothing built. Once built, what it decides moves into the
kernel's [design](design.md) and [README](README.md), with an ADR, and this
file goes.

## Problem

- **A game builds other packages' implementations and binds them in its own
  plugin:** steamworkshop's backend, keyboard and URL opener; storefront's
  and sfx's headless backends; and in tests platform's and input's headless
  doubles and gfx's recording instance. Which implementations a game runs on
  is then spread across its own code, not read from its list of plugins.
- **Three calls bind a socket, overlapping:** `BindSocket`,
  `BindSocketIfDeclared` and `OverrideSocket`, whose override is handed what
  it replaces and chains, which serves every case the other two serve.

## The rule

The root `AGENT-RULES.md` says it:

> Code that implements a socket is a plugin, listed by the game and
> configured by its `Config`, which binds itself in its `Init` to every
> socket it implements. A game's plugin binds only what it implements
> itself, such as its own `embed.FS` of assets, and for now the filesystems
> it chooses from `platform/filesystems`; never another implementation a
> package constructs for it.

## The kernel

### Declaring

Unchanged: `DeclareExclusiveSocket[T](optional)` for one implementation and
`DeclareSocket[T](optional)` for any number. A socket that is not optional
and has nothing bound or attached once every `Init` has run is a composition
error, and `Spawn` panics naming it. No socket has a default implementation:
a game lists the plugin that implements it, a headless one included.

### Binding an exclusive socket

```go
func (c *Configurator) BindSocket[T any](bind func(replaced T, bound, declared bool) T)
```

Today's `OverrideSocket`, renamed, with its semantics:

- Once every `Init` has run, the kernel calls each binding of the socket in
  plugin order. The first is handed the zero `T` with `bound` unset, each
  later one the answer of the one before with `bound` set. The declarer gets
  the last answer.
- **Order matters among the plugins binding one socket,** and only there: a
  binding that wraps another is listed after it. steamworkshop is listed
  after host, so its URL opener is handed host's.
- **A sole implementation refuses what came before.** A binding that panics
  is a composition error naming the socket, the plugin, the plugins bound
  before it and the panic's value:
  `kernel: plugin "platform/headless" binding platform.WindowsSocket panicked: the socket is already bound, by "host"`.
  Two window systems listed together, or a wrapper listed before what it
  wraps, fail at `Spawn`.
- **Filling, the common case, takes a helper:**

  ```go
  // Fill answers a binding that fills an exclusive socket with value and
  // panics when the socket was bound before, naming it.
  func Fill[T any](value T) func(replaced T, bound, declared bool) T
  ```

  so host binds `c.BindSocket(kernel.Fill[platform.WindowsSocket](win32Windows{plugin: p}))`.
- A binding of a socket nobody declares is called with `declared` unset and
  its answer dropped, so a plugin offering an implementation does not force
  its declarer into the game.
- A nil binding, a binding of a socket that takes any number, and a declared
  socket's binding answering nil are composition errors.

### Attaching to a socket of any number

```go
func (c *Configurator) AttachSocket[T any](value T)
```

Today's `BindSocket` on a socket declared with `DeclareSocket`. Any plugin
attaches values, the game's included: render's and canvas's read mounts of
their assets, a game's own, mcp's capabilities from each provider. Values
attached to a socket nobody declares are dropped, as `BindSocketIfDeclared`
drops them now, so a game listing ecs and no mcp still runs. Attaching to an
exclusive socket, or a nil value, is a composition error.

### Gone

`BindSocketIfDeclared`, `OverrideSocket`, and `BindSocket` taking a value.
The description lists an exclusive socket's bindings in their order, `bound
by host, steamworkshop`, and a socket's attachments by plugin, as now.

## Headless implementations are plugins

Each double stays in its package, which becomes a plugin named for its path,
built with `NewPlugin()`. A test reaches the double through its `Config`,
which hands it back from `Init`, as `cmd/declarebindings`' plugin hands its
declarations back through `Config.TakeDeclaration`.

| Plugin | Binds | Its `Config` | Listed by |
|---|---|---|---|
| `platform/headless` | `WindowsSocket`, `OnScreenKeyboardSocket` | `Windows WindowsOptions`, `TakeWindows`, `TakeOnScreenKeyboard` | tests, a game with no window |
| `input/headless` | `KeyboardMouseSocket`, `GamepadSocket` | `TakeKeyboardMouse`, `TakeGamepads` | tests |
| `sfx/headless` | sfx's `BackendSocket` | `SampleRate`, `TakeBackend` | tests, a silent server in place of otosound |
| `storefront/headless` | storefront's `BackendSocket` | `TakeBackend` | tests, a game on no storefront |
| `gfx/recording` | gfx's `BackendSocket` | `TakeInstance` | tests, a server drawing nothing |

- **The harnesses** (rendertest, canvastest, sfxtest, uitest) list these
  plugins and take their doubles through `Config`, so the tests built on them
  change nothing but what the harnesses' own APIs change.
- **rendertest's checking device** is a binding listed after
  `gfx/recording` or wgpunative, as it overrides today.

## steamworkshop is a plugin

- `steamworkshop.NewPlugin()`, named `steamworkshop`, its `Config` the
  `AppID` and `ResetStats` that `NewBackend` takes today.
- **`Init` opens Steam,** as `NewBackend` does today, before any plugin's
  `Start` creates the graphics device, so the overlay hooks it. It fails
  with `ErrRelaunching` when Steam starts the game again, and `Spawn` with
  it.
- **It binds** storefront's `BackendSocket` with `kernel.Fill`, and platform's
  `OnScreenKeyboardSocket` and `URLSocket` wrapping what came before: the URL
  opener hands what the overlay does not take to host's.
- **Listed after host**, whose URL opener it wraps.
- `NewBackend`, `NewOnScreenKeyboard` and `NewURLOpener` go;
  `cmd/steamcheck` lists the plugin.

## Out of scope

- **Filesystems as plugins:** a game's plugin still makes its write FS from
  `platform/filesystems` and binds it, and attaches its read mounts.
- **The recording backend reflecting WGSL itself** through
  `libs/wgsl/reflection`, in place of binding declarations and
  `cmd/declarebindings`: a ticket of its own.

## Tickets

1. kernel: `BindSocket` chained, `kernel.Fill`, `AttachSocket`;
   `BindSocketIfDeclared` and `OverrideSocket` gone; every call site moved;
   the description, design, README and an ADR.
2. `storefront/headless` a plugin. Blocked by 1.
3. `sfx/headless` a plugin, sfxtest listing it. Blocked by 1.
4. `input/headless` a plugin, uitest listing it. Blocked by 1.
5. `platform/headless` a plugin, every harness listing it. Blocked by 1.
6. `gfx/recording` a plugin, rendertest and canvastest listing it. Blocked by 1.
7. steamworkshop a plugin, `cmd/steamcheck` listing it. Blocked by 1, and by 2
   for its tests on no Steam.

Then the redist rework's steamworkshop ticket, in
[`libs/plugin/docs/design.md`](../../libs/plugin/docs/design.md), is unblocked.
