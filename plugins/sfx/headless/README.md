# sfx/headless

`github.com/dvoyni/cog/plugins/sfx/headless` is the plugin binding
[sfx](..)'s socket to a backend that plays nothing, for tests and for runs no
one hears, such as a game's server, which lists it in place of
[otosound](../../otosound). Its device is ready, named `"headless"`, and at
zero latency; it accepts every flush's changes and every suspend and keeps
none of them, and
prepares a clip by reading its Ogg headers for its rate, channels, length and
loop region, decoding no samples, so a voice under it still ends when its clip
says it would. It imports [kernel](../../../kernel), sfx, sfx's `loopregion`
and [libs/m](../../../libs/m), and no decoder: `streamheader.go` reads the
headers itself.

```go
supervisor.Spawn(config, workerCount,
	platform.NewPlugin(),
	metronome.NewPlugin(),
	sfx.NewPlugin(),
	headless.NewPlugin(), // in place of otosound
	game,
)
```

## Config

`headless.PluginName: &headless.Config{...}`, read in `Init`; its zero value
is the default, and `Init` panics on a config that is not a `*Config`.

| Field | Zero means | What it sets |
|---|---|---|
| `SampleRate` | 48000 | the rate the device reports, so a test can assert a rate with no device; negative panics |
| `TakeBackend` | nothing is handed | called from `Init` with the `*Backend` bound, so a test reaches it |

## Kernel surface

- **Resources it installs:** none.
- **Resources it reads from other plugins:** none.
- **Tasks it offers:** none, so it has no `Tasks` resource.
- **Events it publishes:** none.
- **Events it subscribes to:** none, so it has no `Handlers` resource.
- **Sockets it declares:** none.
- **Sockets it binds:** `sfx.BackendSocket`, exclusive and not optional, by
  `BindSocket` with `kernel.Fill`, refusing one bound before, so a kernel
  listing it beside otosound panics in `Spawn` naming both.

It names no dependencies and is listed beside sfx, in either order: its
`Init` reads no other plugin's resource, and the binding resolves after every
`Init`. A test's plugin wrapping its backend is listed after it.

See sfx's [guide](../docs/README.md) and [design](../docs/design.md), whose
*The headless backend* is this plugin's.
