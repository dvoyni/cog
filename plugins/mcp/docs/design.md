# mcp: design

The design of `github.com/dvoyni/cog/plugins/mcp`, the plugin through which an
agent attaches to a running game, looks at it and drives it, over the Model
Context Protocol. It is v1's `mcp` Bundle and its broker carried over and
reshaped onto the v2 kernel, mapped in
[its wayfinder map](https://github.com/dvoyni/cog/issues/1082); each section
links the ticket that holds its decisions. The vocabulary is in
[`CONTEXT.md`](../CONTEXT.md). What each plugin offers an agent is in that
plugin's own design, listed under *The capabilities*.

Status: being built. The broker, the `capability` contract and
`mcp_architecture` are built, and of the providers' capabilities,
`input_state`, `sfx_voices`, `metronome_time`, `render_inspection`,
`canvas_inspection` and `ui_inspection`, with `capability.InspectionResponse`, the text files'
`capability.PrepareTextFile` and `capability.WriteTextFile`, and
`capability.JoinInspectionLayers`, as the [README](../README.md) gives. Not yet
in the code:

- the other capabilities under *The capabilities*;
- `plugins/mcp/cmd/mcpcheck` and its end-to-end test.

## Problem Statement

An agent working on a game, a coding assistant fixing a layout bug or checking
a change by eye, cannot see the game it is changing. It reads the source and
guesses what is on screen, which window is where, what the player's keys do and
what the world holds. It cannot pause the game to look at one moment, press a
button the way a player would, or read the frame that shows the bug.

v1 answered this with a broker plugin and providers across its plugins. v2 has
none of what v1 built it on: no Commands or Executioner, no Ports that bind to
nothing, no single tick, no kernel description, and plugins that changed shape
(gfx's capture moved under render, the snapshots became inspections, sound
became sfx).

## Solution

A game lists `mcp`, and an agent attaches to it over HTTP at
`127.0.0.1:7654/mcp`. Every plugin that has something to offer an agent binds
its capabilities to mcp's socket, whether or not mcp is listed: listing mcp is
the whole switch. mcp renders each capability as a tool named after the plugin
that bound it, and knows nothing of what any of them does. A game's own plugin
offers capabilities the same way.

The agent can pause and step the game's tracks, capture a window, read the
nested inspection of a frame from ui down to render, send input as a player
would, read and edit the ecs worlds, list what is playing, and read the kernel's
description of its own composition.

The behaviour is v1's. Only what v2 forces is changed, and *What changed from
v1, and why* lists it.

## User Stories

### Attaching

1. As a game developer, I want to list one plugin to let an agent into my game, so that nothing else in the game changes.
2. As a game developer, I want a game without that plugin to run exactly as before, though its plugins still offer capabilities, so that a shipped build has no agent interface.
3. As a game developer, I want the game to log the URL an agent attaches to, so that I can paste it into my client.
4. As a game developer, I want the address to be fixed by default and set in config, so that a committed client config keeps working across runs.
5. As a game developer, I want a second instance on a taken address to fail to start, naming the address, so that I do not attach to the wrong game.
6. As an agent, I want my client's own retries to find the game once it is up, and a restarted game to answer my next call, so that a restart costs one reconnect.

### Calling

7. As an agent, I want every tool named after the plugin that offers it, so that I can tell where to look in the source.
8. As an agent, I want every tool's schema to say exactly what it accepts, so that a typo is refused before it reaches the game.
9. As an agent, I want "not now" answered in words that name the likely cause, so that I can pick something else to do.
10. As an agent, I want a call that cannot finish to answer within a bounded time, so that I do not burn my session waiting.
11. As an agent, I want a call made while the game shuts down to say so, so that I stop calling.
12. As an agent, I want two calls at once to work, ordered only where they touch the same state, so that I can look while I act.
13. As an agent, I want the tools that only look marked read-only, so that my client can approve them without asking.

### Offering capabilities

14. As a plugin author, I want to offer a capability with one binding in `Init`, so that offering one costs a line.
15. As a plugin author, I want a capability that reads state to be a kernel task with the locks it declares, so that it is as safe as any task.
16. As a plugin author, I want a capability that must wait for a later frame or beat to arm a request and wait for its answer outside the kernel, so that it never blocks a job.
17. As a plugin author, I want to import nothing that carries the protocol, so that my plugin's build stays small.
18. As a plugin author, I want a malformed capability to panic at spawn, naming it, so that I see the mistake at once.
19. As a game developer, I want my own plugin to offer capabilities exactly as cog's do, so that an agent can ask my game's own questions.
20. As a plugin author, I want to test my capabilities without a client, on the harness my plugin already has, so that the tests stay where my plugin is.

### The composition

21. As an agent, I want to read what the kernel is composed of, which task locks what and which tasks never run together, so that I can tell why one waits for another.

## Implementation Decisions

### The packages

([mcp's socket: what a provider binds, where it lives, and a game that lists no mcp](https://github.com/dvoyni/cog/issues/1083))

- **`plugins/mcp`** is the broker: `NewPlugin()`, `Config`, the server and the
  broker's own capability. It alone imports `github.com/modelcontextprotocol/go-sdk`
  and `github.com/google/jsonschema-go`.
- **`plugins/mcp/capability`** is the contract every provider imports: the
  socket type, `capability.Socket`, its constructors `capability.Task` and
  `capability.Func`, the option `capability.ReadOnly()`, `capability.Unavailable`,
  `capability.TextValued`, the per-call slot a `Func` waits on,
  `capability.InspectionResponse` with `capability.JoinInspectionLayers`, the
  text files' `capability.PrepareTextFile` and `capability.WriteTextFile`, and
  `capability.Caller`, the helper providers test with. It imports neither library, and Go does not import a
  parent package with its child. This narrows the root `AGENTS.md` rule that a
  socket's interface lives in the declaring plugin's `sockets.go`: here it lives
  in a subpackage, so that the socket costs a provider no protocol.
- An imports test, as v1's was, checks that no package but `plugins/mcp` imports
  either library.

### The socket and the gate

([mcp's socket: what a provider binds, where it lives, and a game that lists no mcp](https://github.com/dvoyni/cog/issues/1083))

- **One binding per capability.** The bound type is the capability itself,
  `capability.Socket`, a struct only its constructors fill. There is no
  `Provider` interface: a *provider* is a plugin that binds capabilities.
- **Providers bind with `BindSocketIfDeclared`,** a kernel call that binds as
  `BindSocket` does but drops the binding when no plugin declares the socket. A
  game that lists ecs and not mcp runs; one that lists mcp gets ecs's tools.
  A game's plugin that always lists mcp may use `BindSocket`.

  ```go
  configurator.BindSocketIfDeclared(capability.Func("world", "Lists the worlds...", world, capability.ReadOnly()))
  ```
- **mcp declares the socket optional** with `DeclareSocket`, and binds its own
  capability to it, so a kernel with no providers still serves that one tool.
- **Tool names** are `<plugin>_<name>`, the plugin read from the kernel's
  `Socket.Entries()`, which answers each binding with the plugin that bound it.
  No provider chooses or forges its prefix, and the kernel's unique plugin names
  keep tools apart across plugins, but for names that join alike, such as
  plugin `a_b`'s `c` and plugin `a`'s `b_c`, which panic at `Start` as two of
  one name do.
- **Capabilities are fixed from `Start`** to the kernel's end. One with nothing
  to offer says so inside its answer, empty rather than absent.
- **A malformed capability panics.** The constructor panics on a name that is
  not a lowercase identifier, or a request or response that is not a struct or
  is a `TextValued` one, which crosses as a string, whether or not mcp is
  listed. The broker panics at `Start` on two capabilities
  of one name from one plugin, naming both.

### Two forms of capability

([mcp on the kernel: how a capability called from outside reaches resources and answers](https://github.com/dvoyni/cog/issues/1084))

```go
capability.Task[Req, Resp](configurator, name, description,
	func(access *kernel.Access) func(k *kernel.Kernel, req Req) (Resp, error) { ... }, opts...)

capability.Func[Req, Resp](name, description,
	func(ctx context.Context, k *kernel.Kernel, req Req) (Resp, error) { ... }, opts...)
```

- **`capability.Task`** replaces v1's `Command`. It registers a kernel task from
  the constructor, which requests its handles from `*kernel.Access`, and a
  private event whose handler schedules it. A call publishes the event, arms a
  `Signal` on the job with `Notify`, and waits. In a game without mcp nothing
  publishes the event, so the task costs nothing.
- **`capability.Func`** replaces v1's `Func`, for a capability that arms a
  request and waits for the beat that serves it. It runs on the broker's
  goroutine, may publish, `Notify` and wait, touches no resource, and keeps what
  it needs between calls itself. `ctx` ends at the broker's timeout or when the
  agent hangs up; `k` is the kernel the broker serves.
- **The slot.** A request and its response hold strings and lists, so neither
  is a task arg or result. Each call has a slot holding the request and room for
  the response, and only the slot's index enters the kernel. A task copies its
  response out under its lock and never aliases a resource's memory, which
  `capability.Task`'s doc says. The slot is public for `Func`: `Answer(resp, err)`
  from a task, never blocking, and `Wait(ctx)` from the body. A `Func` arms by
  publishing an event of its own plugin's, whose task records the request and its
  slot in a private resource; the task serving the beat answers it.
- **A call allocates,** an agent's call being a cold path, and nothing allocates
  while no agent calls.
- **`Req` and `Resp` are structs,** rendered to schemas by the broker. A type
  implementing `TextValued` crosses as a string with the values it accepts.
- **Giving up.** On the timeout or a hang-up a job already running runs to
  completion and its answer is dropped, and a `Task`'s job that had not yet
  started runs no body; a slot is never reused while a job may still write it. A
  pending request whose call gave up is dropped by its plugin at its next beat. A
  frame-bound wait is always bounded by `ctx`, and its `Unavailable` names the
  likely causes, as v1's did: "no frame was rendered within 2s: the game may be
  paused, minimised, or not rendering".
- **Concurrency is the kernel's lock sets.** Read-only capabilities run
  together; one that writes runs alone. The broker adds no serialization.
- **Failures.** `Unavailable` is "not now", in words the agent acts on; any
  other error is a tool error. A task that panics is recovered by the kernel and
  leaves its slot unanswered, its call answering `capability.ErrUnanswered`; a
  `Func` that panics is recovered by the broker and
  logged. Either is a tool error pointing at the game's log.

### The server

([mcp's server: transport, Config, lifecycle and its own tool](https://github.com/dvoyni/cog/issues/1085))

- **Streamable HTTP alone,** on go-sdk v1.9.0 and protocol revision 2026-07-28:
  stateless, answering JSON, the agent's hang-up propagated to a call's `ctx`,
  localhost protection on, the SDK's 4 MiB body cap, and an Origin check the
  broker adds by wrapping its handler, which the revision requires and the SDK no
  longer does.
- **No stdio.** A client launches a stdio server as its subprocess, so it would
  own the game's lifetime, and the game's stdout, where `LogDebug` writes, would
  become protocol.
- **`Config`,** given as a pointer under `PluginName`, each zero meaning its
  default:

  ```go
  type Config struct {
  	Addr    string        // zero: "127.0.0.1:7654"
  	Path    string        // zero: "/mcp"
  	Timeout time.Duration // zero: 30s; bounds the wait, not the work
  }
  ```

  No enable flag, no auth and no log level: listing mcp is the gate.
  `127.0.0.1`, never `localhost`.

### Lifecycle

([mcp's server: transport, Config, lifecycle and its own tool](https://github.com/dvoyni/cog/issues/1085))

- **`Init`** reads `Config` and declares the socket.
- **`Start`** reads `Entries()`, validates every capability, renders the tools
  and listens. A failed bind fails `Start`, so the spawn fails, naming the
  address. It logs the URL, `mcp: http://127.0.0.1:7654/mcp`, through `LogDebug`,
  and nothing more: nothing in cog names a client.
- **`Stop`** stops accepting calls, cancels every call in flight, so a waiting
  `Func` and a `Task` call alike answer `Unavailable` ("the game is shutting
  down"), and waits for the handlers to return. A `Task`'s job in flight runs
  on, since jobs still run while `Stop` runs, and its answer is dropped.
- **`Destroy`** has nothing left to do.
- A call may arrive before plugins listed after mcp have started, since
  publishing works during `Start`. v1 had the same window and stated it; so does
  this design.
- **Several kernels.** One server per kernel that lists mcp, each at its own
  `Addr`. Two live kernels on one address fail the second spawn. A kernel
  destroyed and its successor spawned rebind the address, and the agent's next
  call reaches the new one; its tool list refreshes when the client reconnects.

### The capabilities

Each plugin's design specifies its own.

| Tool | Plugin | Form | Read-only | Ticket |
|---|---|---|---|---|
| `mcp_architecture` | mcp | `Func` | yes | [kernel: a description of a kernel's composition, and mcp_architecture serving it](https://github.com/dvoyni/cog/issues/1091) |
| `metronome_time` | [metronome](../../metronome/docs/design.md) | `Func` | no | [mcp: pause, step and hold, v1's app_time, on metronome's tracks](https://github.com/dvoyni/cog/issues/1086) |
| `render_capture`, `render_inspection` | [render](../../render/docs/design.md) | `Func` | yes | [mcp: capture and the frame, v1's gfx tools, on gfx and render](https://github.com/dvoyni/cog/issues/1087) |
| `canvas_inspection` | [canvas](../../canvas/docs/design.md) | `Func` | yes | [mcp: canvas and ui snapshots on v2's beats](https://github.com/dvoyni/cog/issues/1088) |
| `ui_inspection` | [ui](../../ui/docs/design.md) | `Func` | yes | the same |
| `input_send`, `input_state` | [input](../../input/docs/design.md) | `Func`, `Task` | no, yes | [mcp: input's, ecs's and sfx's capabilities on v2](https://github.com/dvoyni/cog/issues/1089) |
| `ecs_world`, `ecs_entity`, `ecs_query` | [ecs](../../ecs/docs/design.md) | `Func`, over each world's own tasks | yes | the same |
| `ecs_spawn`, `ecs_despawn`, `ecs_update` | ecs | `Func`, the same | no | the same |
| `sfx_voices` | [sfx](../../sfx/docs/design.md) | `Task` | yes | the same |

Rules the tools share:

- **The agent reaches the game** through synthetic input, or through ecs's
  write tools. No tool takes a command or task by name.
- **Every file path is the agent's,** absolute; directories are created and an
  existing file is overwritten. No tool checks a path's extension: what is
  written is the tool's to say, not the file name's, so a capture is PNG and
  a text answer text at any name, or none. A text answer's path is checked,
  and its directories made, by `capability.PrepareTextFile` before the
  capability does any work for the call, and the file written by
  `capability.WriteTextFile`, each answering `Unavailable` naming why it
  cannot.
- **Inspections answer text.** Each plugin's inspection has a `String`,
  render's new for this. ui's inspection holds canvas's of the same frame, which
  holds render's, so one call answers one moment: a tool answers its own layer's
  text followed by the layers it holds, each under a heading,
  `# <plugin> inspection`, joined by `capability.JoinInspectionLayers`. The answer,
  `{tick, interpolatedTick, path, text}`, is `capability.InspectionResponse`,
  shared by the three.
- **Pairing a moment:** a capture and an inspection show one moment when their
  `interpolatedTick`s match, and an update-beat state pairs with them when its
  tick equals that `interpolatedTick`. There is no hold.

### `mcp_architecture`

([kernel: a description of a kernel's composition, and mcp_architecture serving it](https://github.com/dvoyni/cog/issues/1091))

The broker's own capability: a read-only `capability.Func` whose body calls
`k.Describe()` directly. Everything in the kernel's description is fixed from
`Start`, so it takes no lock and needs no deadline, and it has no filter. It
answers the description's text, `{path, text}`, written to `path` when one is
given, absolute and of any name. What the description holds is the
kernel's design, *Description*.

## Testing Decisions

([mcp: how the broker and its providers are tested, and the check by hand](https://github.com/dvoyni/cog/issues/1090))

A test checks what an agent or a plugin author sees: a tool's name, schema,
answer and refusal, never the broker's internals.

- **The broker** is tested on a spawned kernel with fake providers, through the
  SDK's own client over its in-memory transport: the tool listing with prefixed
  names, schemas and read-only annotations; a `Task` and a `Func` answering;
  `Unavailable`, other errors and both kinds of panic; the timeout and a
  hang-up, and a late answer dropped; a kernel stopping mid-call; a malformed
  capability and a duplicate name panicking; `BindSocketIfDeclared` with mcp
  listed and without.
- **Over `httptest`,** what only HTTP has: the Origin check, localhost
  protection, statelessness, and a taken address failing the spawn.
- **The imports test** keeps both libraries in `plugins/mcp` alone.
- **Each provider tests its own tools without the broker,** through a public
  helper in `plugins/mcp/capability` that finds a capability bound in a kernel by
  its plugin and name and calls it with a request, on the harness the provider
  already has: `rendertest`, `canvastest`, `uitest`, `sfxtest`, and ecs's,
  input's and metronome's kernels, headless. The helper is `capability.Caller`:
  a plugin of the test's makes it in `Init` with `capability.NewCaller`, which
  declares mcp's socket in the broker's place, and the test calls
  `caller.Call[Resp](k, plugin, name, request)`.
- **Allocation gates.** Each provider's gate also runs with mcp listed and
  nothing called, and still answers zero.
- **Race tests,** run in WSL: the broker's calls, input's queue, metronome's
  pause state and sfx's ring of endings.
- **`plugins/mcp/cmd/mcpcheck`** is the check by hand, a command of its own as
  `storefrontsteam/cmd/steamcheck` is. It opens a window with ui, canvas, sfx, an
  ecs world, input and metronome with named tracks, and lists mcp; its plugin is
  a package of its own beside `main`, with `NewPlugin`, a `Config` and a README.
  Its README gives numbered steps: start it, attach a client to the URL it logs,
  then ask for each tool in turn, each step saying what should come back.
- **An end-to-end test** in mcpcheck's package spawns that composition headless,
  over the recording backend and input's and sfx's headless sources, and calls
  every tool once over HTTP.

Prior art: storefront's tests through a kernel over a fake backend, the
harnesses above, and the allocation gates of canvas and ecs.

## Out of Scope

- **Stdio,** and any transport but streamable HTTP.
- **Tools v1 did not have,** among them any for platform, mux, render beyond
  capture and inspection, storefront, gamepad and gogpu.
- **What v1 ruled out:** sessions, authentication and exposure in a shipped
  build, an enable flag, pushing anything to a connected agent, tools listed or
  withdrawn while running, dispatching a command by its name, a generic batch
  tool, a ui debug overlay, and a CLI in place of MCP.
- **A hold** pairing several snapshots on one tick: v2's nested inspections and
  beats make it unneeded.
- **Filters** on inspections: the text goes to a file the agent searches.

## Further Notes

### What changed from v1, and why

- **Ports and Adapters became one non-exclusive socket,** and a binding with no
  declarer is dropped by `BindSocketIfDeclared`, since v2 panics where v1 bound to
  nothing.
- **The contract is a subpackage, `capability`,** since v2 fixes the plugin's
  package at `plugins/mcp`.
- **`Provider` is gone:** a socket that takes any number of bindings already
  collects, so each capability is its own binding.
- **`Command` became `Task`,** a kernel task with its locks, and `Func` takes a
  `ctx` and a `*kernel.Kernel` in place of an `Executioner`. Requests and answers
  cross the kernel through a per-call slot, since args are pointer-free.
- **The broker is named `mcp`,** so its tool is `mcp_architecture`, serving the
  kernel's new description rather than v1's `Describe`.
- **The server adds an Origin check** the newest protocol revision requires, on
  go-sdk v1.9.0, and logs only its URL.
- **v1's `app_time`** became `metronome_time` over named tracks; `gfx_capture`
  and `gfx_frame` became render's capture and inspection; `canvas_draws` and
  `ui_layout` became inspections answering text; `sound_voices` became
  `sfx_voices`; ecs's tools take a world.
