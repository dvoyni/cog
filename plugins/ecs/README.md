# ecs

`github.com/dvoyni/cog/plugins/ecs` is Cog's entity component system, built on
the [kernel](../../kernel). It depends on nothing but the standard library, the
kernel and [mcp's capability contract](../mcp/capability), which carries no
protocol.

## Features

- **Sparse-set stores, one lock each.** Every component type has its own
  store, and every store is a kernel resource, so it is the lock unit:
  systems touching different components run in parallel, with no locking in
  your code.
- **Systems are plain functions.** A system takes the kernel, the job's arg
  and up to eight parameters (queries, stores, lookups, command buffers,
  kernel resources), and registers as an ordinary kernel task. Its
  parameters are its locks, declared once at registration.
- **Typed queries.** `Query2[Game, *Position, Velocity]` writes positions and
  reads velocities; `With`, `Without` and `Optional` terms filter and widen
  a match. The smallest store drives, and the walk allocates nothing.
- **Command buffers.** Systems that cannot hold the barrier record spawns,
  despawns, adds and removes in parallel, and one commit applies them in a
  deterministic order.
- **Change detection, opt-in.** Delta queries yield what was added, changed
  or removed in an observation window, with the values before and after. A
  store nobody observes pays nothing.
- **Refs.** Text, lists, meshes and any other data a component can't hold
  live in refs: stable, shareable handles, plain or found by key, with
  deltas of their own.
- **Saves.** A world saves to JSON and loads back, remapping every entity
  and ref, and forgiving fields added or removed since.
- **Built for networking.** Type-erased row access, a schema of fields and
  markers, allocation ranges and placement at exact ids let a replication
  layer mirror a world without the ECS knowing about it.
- **Agent tools.** A game that lists mcp lets an agent list its worlds with
  `ecs_world`, read an entity's components by name with `ecs_entity`, and
  find the entities holding a set of components with `ecs_query`, and set
  up the situation it tests with `ecs_spawn`, `ecs_despawn` and
  `ecs_update`.
- **Pointer-free and alloc-free.** Components hold no pointers, so the GC
  never scans a store. Once the containers have grown, nothing on the hot
  path allocates, which the tests assert.

## Shape

- **`Plugin`**, from `NewPlugin()`, is the ECS. It is built empty: the
  plugins that use a world register it, its components and buffers in their
  `Init`.
- A **world** is named by its world ID, `type Game [2]uint64`, whose bits are
  also each entity's component mask. A kernel holds any number of worlds.
- An **`Entity`** is a 32-bit index and a 32-bit generation; components are
  plain, pointer-free values in stores.
- **`World[W]`** is the barrier, the write on the whole world; every other
  handle locks only what it touches.

## Kernel surface

- **Resources it installs:** none that another plugin locks by type. The
  plugin installs a private registry; `RegisterWorld`, `RegisterComponent`,
  `RegisterRefs`, `RegisterKeyedRefs` and `RegisterCommandBuffer` install
  private resources for the plugin that calls them, a world's, each store's,
  each ref table's and each command buffer's, which systems reach through
  the ECS's parameters, `World[W]`, the queries, stores, lookups and command
  buffers.
- **Resources it reads from other plugins:** none.
- **Events it publishes:** none of its own accord. A call of an agent's
  capability publishes the private event of the world it reads or writes,
  which only that world's handler receives.
- **Events it subscribes to:** none that another plugin publishes, so it has
  no `Handlers`. `RegisterWorld` subscribes, for the plugin that calls it,
  the handler of the world's private event, which schedules the tasks
  answering an agent's capabilities: no other plugin can publish that event,
  so none has a handler to order around it.
- **Sockets it declares:** none.
- **Sockets it binds:** mcp's `capability.Socket`, with the read-only
  capabilities `world`, `entity` and `query` and the writes `spawn`,
  `despawn` and `update`, which an agent calls as `ecs_world`, `ecs_entity`,
  `ecs_query`, `ecs_spawn`, `ecs_despawn` and `ecs_update`, by
  `BindSocketIfDeclared`, so a game that lists no mcp binds none of them and
  runs as before.

A plugin that registers a world is listed after the ECS.

See [docs/README.md](docs/README.md) for the guide with examples, and
[docs/design.md](docs/design.md) for the design and why it is this way.
