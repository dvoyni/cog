# storefront/headless

`github.com/dvoyni/cog/plugins/storefront/headless` is the plugin that binds
[storefront's](..) `BackendSocket` to a backend over no storefront, for tests
and for a game that ships on none: every unlock, stat and upload succeeds and
goes nowhere, it answers no language and no player name, and opens no store
page. It records nothing, imports kernel and storefront alone, and has no
build tags, so a web build lists it.

## Shape

- **`Plugin`**, from `NewPlugin()`, named **`PluginName`**,
  `"storefront/headless"`. **`Config`** is its part of the kernel's config,
  below.
- **`Backend`** is the backend it binds, which only the plugin makes.

## Config

`headless.PluginName: &headless.Config{...}`, read in `Init`, and optional. A
config of another type than `*Config` panics.

| Field | Zero means | What it sets |
|---|---|---|
| `TakeBackend` | nobody is handed the backend | a function the plugin hands its `Backend` to, from its `Init`, so that whoever set it, such as a test, reaches it |

## Listing it

A game on no storefront lists it beside storefront, and binds no backend
itself:

```go
if _, err := supervisor.Spawn(config, runtime.GOMAXPROCS(0),
	storefront.NewPlugin(),
	headless.NewPlugin(), // the backend, over no storefront
	&game{},
); err != nil {
	return err
}
```

A test takes the backend through its `Config`:

```go
func spawnHeadless(t *testing.T, supervisor *kernel.Supervisor, game kernel.Plugin) *headless.Backend {
	var backend *headless.Backend
	config := map[kernel.PluginName]any{
		headless.PluginName: &headless.Config{TakeBackend: func(taken *headless.Backend) { backend = taken }},
	}
	if _, err := supervisor.Spawn(config, 2, storefront.NewPlugin(), headless.NewPlugin(), game); err != nil {
		t.Fatal(err)
	}
	return backend
}
```

## Kernel surface

- **Resources it installs:** none.
- **Resources it reads from other plugins:** none.
- **Events it publishes:** none.
- **Events it subscribes to:** none, so it has no `Handlers` resource.
- **Sockets it declares:** none.
- **Sockets it binds:** storefront's `BackendSocket`, with `kernel.Fill`, so
  another backend bound before it fails the spawn. Listed with no storefront,
  its binding is dropped.

It names no dependencies, and may be listed anywhere: the socket is bound once
every `Init` has run. storefront closes the backend; the plugin's `Destroy`
does nothing.
