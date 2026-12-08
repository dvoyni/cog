# gfx/recording

`github.com/dvoyni/cog/plugins/gfx/recording` is gfx's recording adapter: a
plugin, named `gfx/recording`, that binds gfx's backend to an `Instance`
recording every call gfx makes instead of drawing. A test lists it in place
of wgpunative and asserts on what reached the backend; a server that draws
nothing lists it so the plugins it runs that need gfx run with no GPU. It
reflects each shader module's WGSL through `libs/wgsl/reflection`, as
wgpunative does, so a module's bindings, entry points and vertex inputs are
what its WGSL declares, and invalid WGSL fails with naga's error.

```go
var instance *recording.Instance
configs := map[kernel.PluginName]any{
	recording.PluginName: &recording.Config{TakeInstance: func(taken *recording.Instance) { instance = taken }},
}
supervisor.Spawn(configs, workerCount,
	platform.NewPlugin(),
	metronome.NewPlugin(),
	gfx.NewPlugin(),
	recording.NewPlugin(), // binds gfx.BackendSocket
	game.NewPlugin(),
)
```

`Config.TakeInstance` is handed the instance from the plugin's `Init`,
before gfx's `Start` requests the adapter: a test turns timestamps on with
`EnableTimestamps` there, since it panics once the adapter is requested,
queues answers with `AnswerNext` and turns the recording off with
`DisableRecording` there or later, and reads `Recording()` once the kernel
has settled. Nothing outside the package makes an `Instance`.

gfx's guide, [Testing with the recording adapter](../docs/README.md#testing-with-the-recording-adapter),
says what it records, checks and answers; gfx's [design](../docs/design.md#the-recording-adapter)
why.

## Kernel surface

- **Resources it installs:** none.
- **Resources it reads from other plugins:** none.
- **Events it publishes:** none.
- **Events it subscribes to:** none.
- **Sockets it declares:** none.
- **Sockets it binds:** `gfx.BackendSocket`, with `kernel.Fill`, to its
  `Instance`: a kernel listing wgpunative or another backend beside it
  fails at `Spawn`, naming both.

It names no dependency: it reads nothing of gfx's, and its binding resolves
after every `Init`, so it may be listed anywhere. A plugin wrapping gfx's
backend, such as rendertest's checking device, is listed after it.
