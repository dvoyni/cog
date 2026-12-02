# mcp

`github.com/dvoyni/cog/plugins/mcp` is the plugin through which an agent
attaches to a running game, looks at it and drives it, over the Model Context
Protocol. It is the **broker**: it declares a socket, collects every
**capability** the plugins of its kernel bind to it, and serves each to the
agent as a tool, knowing nothing of what any of them does. It imports
[kernel](../../kernel), the protocol's Go SDK,
`github.com/modelcontextprotocol/go-sdk`, and its schema library,
`github.com/google/jsonschema-go`. A plugin that offers capabilities, a
**provider**, imports the contract in [`mcp/capability`](capability) alone,
which imports kernel and the standard library and carries no protocol.

## Features

- **Listing mcp is the whole switch.** Every provider binds its capabilities
  whether or not mcp is listed, and a game that does not list it runs as
  before, with no server and no port. There is no enable flag.
- **Tools named after their plugin.** A capability `voices` bound by sfx is
  the tool `sfx_voices`: the prefix is the plugin that bound it, which no
  provider chooses, so an agent knows where to look in the source.
- **Schemas from the types.** A tool's input and output schemas are its
  request's and response's Go types, a `capability.TextValued` type a string
  of the values it accepts, so arguments a schema refuses never reach the
  game.
- **Read-only tools marked,** so an agent's client may approve their calls
  without asking.
- **Two forms of capability.** A `capability.Task` runs one kernel job per
  call, under the locks it declares, so it is as safe as any task. A
  `capability.Func` runs outside the kernel, for a capability that arms a
  request and waits for the beat that serves it, crossing the kernel through
  a `capability.Slot`.
- **Every call answers in bounded time.** A call gives up at
  `Config.Timeout`, when the agent hangs up and when mcp stops, each
  answering `Unavailable` in words that name why (*Reports*).
- **Concurrency is the kernel's.** Two calls at once run as their jobs' locks
  allow: those that only read together, one that writes alone. mcp adds no
  serialization of its own.
- **The kernel's own composition.** mcp's one tool of its own,
  `mcp_architecture`, answers the kernel's description: its plugins,
  resources, sockets, tasks with the locks they end up holding, events with
  their handlers in order, and which tasks never run together, as text
  or written to any absolute path the agent names.
- **Local only.** It listens on `127.0.0.1`, refuses a browser page of
  another origin and a request naming another host, and keeps no session.
- **Tested without a client.** A provider calls its own capabilities through
  a `capability.Caller` on the harness it already has, with no broker and no
  protocol.

## Shape

- **`Plugin`**, from `NewPlugin()`, is mcp, named **`PluginName`**, `"mcp"`.
  **`Config`** is its part of the kernel's config, below.
- In **`capability`**, the contract every provider imports:
  - **`Socket`** is one capability, the type of mcp's socket: its name,
    description, request and response types and whether it is read-only,
    and `Call`, which calls it. It is a struct only `Task` and `Func` fill.
  - **`Task[Req, Resp](configurator, name, description, constructor,
    options...)`** makes a capability that runs one job of a task it
    registers per call, under the locks the constructor requests from
    `*kernel.Access`.
  - **`Func[Req, Resp](name, description, body, options...)`** makes a
    capability whose body runs on the broker's goroutine, given a `ctx` that
    ends when the call gives up and the kernel, to publish, `Notify` and
    wait. It touches no resource.
  - **`Slot[Req, Resp]`**, made by **`MakeSlot(request)`**, is one call's
    crossing of the kernel, pointer-free so an event or a task's arg carries
    it: `Request` answers the request and whether the call still waits,
    `Answer(response, err)` answers it without blocking, a late or second
    answer dropped, and `Wait(ctx)` waits for the answer or for `ctx`'s
    cause. Its index is never given to another slot.
  - **`ReadOnly()`**, an **`Option`**, states that the capability leaves the
    game as it is.
  - **`Unavailable{Reason}`** is the answer "not now", which the agent reads;
    **`ErrUnanswered`** is a call's answer when its task panicked or the game
    stopped before answering.
  - **`TextValued`** is a type of a request or response that crosses as a
    string: a text marshaller that answers the strings it accepts, and a
    pattern for others when it has one.
  - **`InspectionResponse`** is the answer the inspection capabilities share,
    `render_inspection`, `canvas_inspection` and `ui_inspection`: the inspected
    frame's `Tick` and `InterpolatedTick`, and its `Text` inline or the `Path`
    of the file it was written to. **`JoinInspectionLayers(layers...)`**
    writes the text of an inspection holding the layers below it, each an
    **`InspectionLayer`** of a plugin's name and text, under the heading
    `# <plugin> inspection`.
  - **`PrepareTextFile(path)`** checks the path an agent names for a
    capability's text, absolute and of any name, and creates its
    directories, before the capability does any work for the call;
    **`WriteTextFile(path, text)`** writes it, overwriting a file there. Each
    answers `Unavailable` naming why it cannot.
  - **`Caller`**, from **`NewCaller(configurator)`**, calls the capabilities
    bound in a kernel that lists no mcp, for a provider's tests.

A capability's name is a lowercase identifier, `[a-z][a-z0-9_]*`, and its
request and response are structs, since a tool's arguments and answer are
objects: a one-value answer is a one-field struct. Anything else panics in
the constructor, naming the capability, whether or not mcp is listed. The
tools are fixed from mcp's `Start` to the kernel's end; a capability with
nothing to offer says so in its answer, empty rather than absent.

## Config

`mcp.PluginName: &mcp.Config{...}`, read in `Init`. A config of another type
than `*Config` panics.

| Field | Zero means | What it sets |
|---|---|---|
| `Addr` | `"127.0.0.1:7654"` | the host and port the server listens on |
| `Path` | `"/mcp"` | the HTTP path the server answers at |
| `Timeout` | 30 s | how long a call waits for its capability's answer, not how long the capability works |

`127.0.0.1` is written as it is, never `localhost`, whose IPv4 and IPv6 forms a
client may resolve apart. The default port is fixed, so a client's committed
config keeps working across runs.

## Kernel surface

- **Resources it installs:** none.
- **Resources it reads from other plugins:** none.
- **Tasks it offers:** none. A provider's `capability.Task` registers its task
  in the provider's own `Init`.
- **Events it publishes:** none of its own: a `Task`'s call publishes a
  private event of `capability`'s, subscribed in the provider's `Init`, and a
  `Func`'s body publishes its provider's events.
- **Events it subscribes to:** none, so it has no `Handlers` resource.
- **Sockets it declares:** `capability.Socket`, optional and taking any number
  of bindings, one per capability: bound by every provider with
  `BindSocketIfDeclared`, which drops the binding in a kernel that lists no
  mcp. A game's plugin that always lists mcp may bind with `BindSocket`.
- **Sockets it binds:** its own `capability.Socket`, with `mcp_architecture`,
  a read-only `capability.Func`, by `BindSocket`, so a kernel where no
  provider binds a capability still serves that tool.

mcp names no dependencies, and a provider binds to its socket whether it is
listed before mcp or after. A call may arrive as soon as mcp's `Start`
returns, before the plugins listed after it have started: list mcp last for
its calls to find every plugin started. One server serves each kernel that
lists mcp, at the address its `Config` names.

## Reports

| What happens | What is logged | What the agent reads |
|---|---|---|
| mcp starts | `LogDebug`, from `Start`: `mcp: http://127.0.0.1:7654/mcp`, and nothing else | |
| The address is taken | nothing: `Start` fails, so the spawn does, naming the address | |
| A call reaches `Config.Timeout` | nothing | `Unavailable`: the game did not answer within the timeout: it may be paused, or another call may hold what this one needs |
| The agent hangs up | nothing | `Unavailable`: the agent hung up |
| mcp stops with a call in flight | nothing | `Unavailable`: the game is shutting down |
| A capability answers `Unavailable` | nothing | its `Reason`, as a tool error |
| A capability answers another error | nothing | its text, as a tool error |
| A `Task`'s body panics | `LogErr`, by the kernel, as for any task | `ErrUnanswered`, as a tool error pointing at the game's log |
| A `Func`'s body panics | `LogErr`, from the call, with the panic and its stack | a tool error pointing at the game's log |

A call that gives up leaves a job already running to run on, its answer
dropped, and a `Task`'s job not yet started runs no body. `Stop` ends a
`Func`'s call and a `Task`'s alike, then waits for their handlers to return
before the plugins listed before mcp stop.

## Wiring

A game lists mcp among its plugins, last, with a `Config` only to move it off
its defaults:

```go
config := map[kernel.PluginName]any{
	mcp.PluginName: &mcp.Config{Addr: "127.0.0.1:7655"},
}
_, err := supervisor.Spawn(config, runtime.GOMAXPROCS(0),
	metronome.NewPlugin(), ecs.NewPlugin(), newGame(),
	mcp.NewPlugin(),
)
```

A build that ships to players leaves it out, and has no agent interface.

### Attaching an agent

Start the game, then attach a client to the URL it logs, over streamable
HTTP. A client that reads a project's `.mcp.json` finds it with no step at
all once the project commits one:

```json
{ "mcpServers": { "cog": { "type": "http", "url": "http://127.0.0.1:7654/mcp" } } }
```

A client started before the game may mark the server failed; a restarted
game answers the next call, and the client lists its tools again when it
reconnects.

### Offering a capability: a task

A capability that reads or writes state is a `capability.Task`, bound in the
provider's `Init`. Its constructor requests the handles its body uses, as a
task's does, and the body copies what it reads into the response, never
answering a resource's own slice, map or pointer, since the agent reads the
response once the locks are released:

```go
// ScoresRequest asks for every player's score.
type ScoresRequest struct{}

// ScoresResponse is the scores capability's answer.
type ScoresResponse struct {
	Scores map[string]int
}

func (p *game) Init(c *kernel.Configurator, _ any) error {
	c.InitResource(scoreboard{})
	c.BindSocketIfDeclared(capability.Task(c, "scores",
		"Lists every player's score, by the player's name.",
		makeListScores, capability.ReadOnly()))
	return nil
}

// makeListScores requests the scoreboard and answers the body that copies the
// scores out of it.
func makeListScores(access *kernel.Access) func(k *kernel.Kernel, request ScoresRequest) (ScoresResponse, error) {
	board := access.Read[scoreboard]()
	return func(k *kernel.Kernel, _ ScoresRequest) (ScoresResponse, error) {
		return ScoresResponse{Scores: maps.Clone(board.Get().scoreByPlayer)}, nil
	}
}
```

An agent calls it as `game_scores`, after the game's plugin name. In a game
that does not list mcp, nothing publishes the event that schedules its task,
so it costs nothing.

### Offering a capability: arming and waiting

A capability that must wait for a later beat, such as the next frame, is a
`capability.Func`. Its body arms: it makes a slot holding the request,
publishes an event of its own plugin's carrying it, and waits. The event's
task keeps the slot in a private resource, and the task serving the beat
answers it. The body bounds its wait for the beat by a deadline of its own,
whose `Unavailable` names the likely causes:

```go
// FrameRequest asks for the number of the next frame drawn.
type FrameRequest struct{}

// FrameResponse is the frame capability's answer.
type FrameResponse struct {
	Frame int64
}

// frameArmEvent arms a call of the frame capability.
type frameArmEvent struct {
	slot capability.Slot[FrameRequest, FrameResponse]
}

// pendingFrames is the game's private resource of the calls waiting for the
// next frame.
type pendingFrames struct {
	slots []capability.Slot[FrameRequest, FrameResponse]
}

func (p *game) Init(c *kernel.Configurator, _ any) error {
	c.InitResource(pendingFrames{})
	arm := c.RegisterTask1(armFrame)
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event frameArmEvent) (frameArmEvent, kernel.JobHandle) {
		return event, ex.Schedule(arm, event.slot, in).Handle()
	})
	c.BindSocketIfDeclared(capability.Func("frame", "Answers the number of the next frame drawn.",
		awaitFrame, capability.ReadOnly()))
	return nil
}

// awaitFrame arms a call for the next frame and waits for its answer.
func awaitFrame(ctx context.Context, k *kernel.Kernel, request FrameRequest) (FrameResponse, error) {
	slot := capability.MakeSlot[FrameRequest, FrameResponse](request)
	k.Publish(frameArmEvent{slot: slot})
	ctx, cancel := context.WithTimeoutCause(ctx, 2*time.Second, capability.Unavailable{
		Reason: "no frame was rendered within 2s: the game may be paused, minimised, or not rendering"})
	defer cancel()
	return slot.Wait(ctx)
}

// armFrame keeps slot until the next frame answers it.
func armFrame(_ *kernel.Kernel, slot capability.Slot[FrameRequest, FrameResponse], pending kernel.Write[pendingFrames]) kernel.NoResult {
	pending.Set(pendingFrames{slots: append(pending.Get().slots, slot)})
	return kernel.NoResult{}
}

// answerFrames, scheduled on each frame, answers every call waiting for it,
// and drops the slots of those that gave up.
func answerFrames(_ *kernel.Kernel, frame int64, pending kernel.Write[pendingFrames]) kernel.NoResult {
	slots := pending.Get().slots
	for _, slot := range slots {
		slot.Answer(FrameResponse{Frame: frame}, nil)
	}
	pending.Set(pendingFrames{slots: slots[:0]})
	return kernel.NoResult{}
}
```

So `answerFrames` needs no check of its own; a task that would do work for
the answer first asks `Request`.

### Testing a capability

A provider tests its capabilities without mcp, on the harness it already
has: a plugin of the test's makes a `capability.Caller` in its `Init`, which
declares mcp's socket in the broker's place, and the test calls through it
once the kernel is spawned:

```go
func (p *agent) Init(c *kernel.Configurator, _ any) error {
	p.caller = capability.NewCaller(c)
	return nil
}
```

```go
response, err := agent.caller.Call[ScoresResponse](k, "game", "scores", ScoresRequest{})
```

`Call` calls a `Func` as it calls a `Task`, with no deadline: a `Func`'s body
bounds its own wait. sfx's `agenttool_test.go` tests `sfx_voices` this way.

See [docs/design.md](docs/design.md) for the design and why it is this way,
and [CONTEXT.md](CONTEXT.md) for its words.
