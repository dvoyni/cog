# kernel v2: design

The v1 kernel lives in [`_legacy/kernel`](https://github.com/dvoyni/cog/tree/v1-final/_legacy/kernel). v2 keeps its resource model and lock
semantics and changes three things: several kernels run under one supervisor,
Ports and Adapters become sockets, which are no resources, and jobs replace
commands and resource-holding subscribers.

## Alloc-free

Once a kernel is spawned, the kernel allocates nothing: not to publish, not to
schedule, not to run a job. Every API shape is chosen to keep that true, and a
shape that cannot is wrong.

- **Events travel by value.** A pointer passed through a function value
  escapes, whatever the event's size, so a handler takes the event and returns
  it (see Events).
- **Task arg and result are pointer-free**, so a job's arg and result can be
  kept without boxing (see Pointer-free data).
- **The Executor is handed by pointer** and is valid only during the
  publication it was handed for, so the kernel can reuse it.
- **Dependencies are a concrete `JobHandle`**, not an interface. Converting a
  `Job[T]` to an interface allocates once it escapes (measured: 1 per
  conversion), so `Job[T].Handle()` is explicit.
- **`deps ...JobHandle`** is never kept past the call, so the variadic slice
  stays on the caller's stack.
- **`Broadcast`** allocates nothing, so an event published into other
  kernels is never boxed into an `any`.
- **Exempt:** `Spawn`, quitting, plugin `Init`/`Start`/`Stop`/`Destroy`,
  and `Kernel.Describe` and its `String` are cold paths and allocate freely
  (see Description). Logging is too: `LogWarn`/`LogDebug` take
  `...any`, and boxing those args allocates at the call site, so they do not
  belong on a per-frame path.

The kernel's own tests should assert `testing.AllocsPerRun == 0` for
`Publish`, the `Executor` methods and job execution.

## Shape

```
Supervisor ── lifetime, GetKernel and Broadcast, LogHandler
  ├─ Kernel 1  ── resources · tasks · handlers
  └─ Kernel 2  ── resources · tasks · handlers
```

| Type         | Role                                                              |
|--------------|-------------------------------------------------------------------|
| `Supervisor` | Spawns and quits kernels, runs pinned jobs on the main thread, terminates the application (`Spawn`, `GetKernel`, `QuitKernel`, `Broadcast`, `TickMainThread`, `WaitMainThread`, `Terminate`, `Done`); owns the one `LogHandler`. |
| `Kernel`     | Runtime handle given to handlers, tasks and the main loop: `ID`, `Quit`, `Terminate`, `Publish`, `Notify`, `Logger`, `Describe`. It quits itself or terminates the application, manages no other kernel, and schedules nothing directly. |
| `Logger`     | A kernel's way to the `LogHandler`, from `Kernel.Logger()`, or `Configurator.Logger()` for a value a plugin makes in `Init`: `LogErr`, `LogWarn`, `LogDebug`, their `Once` forms and `ForgetLogOnce`. |
| `Signal`     | Reusable completion signal for code outside the kernel; armed by `Kernel.Notify`, read through `C()`. |
| `Executor`   | One publication's work batch, handed to its handlers: `Schedule`, `ScheduleAfter`, `Join`, `Publish`. |
| `Configurator` | Registration surface given to each plugin once: `ID`, `Logger`, `InitResource`, `Resource`, `DeclareExclusiveSocket`, `DeclareSocket`, `BindSocket`, `AttachSocket`, `RegisterTask`, `RegisterTask0`…`RegisterTask8`, `PinToMainThread`, `RunInBackground`, `Subscribe`, `OrderSubscriptions`. |
| `ExclusiveSocket[T]`, `Socket[T]` | Interfaces: the one handle to a socket, from its declaration. `ExclusiveSocket.Get()` answers what its last binding answered, `Socket.GetAll()` the values attached to it in plugin order, and `Socket.Entries()` the same values in the same order as `SocketEntry[T]`s, each with the `Plugin` that attached its `Value`, from `Start` on. One private socket type implements both. |
| `Fill[T]` | A function answering a binding that fills an exclusive socket with a value, panicking when the socket was bound before. |
| `Access`     | Handed to a task's constructor: `Read[T]`, `Write[T]` and `Use(task)` declare its locks and return what the body uses. |
| `*Task[A, B]`| Registered code with pointer-free arg `A` and pointer-free result `B`; returned by `RegisterTask`. |
| `Job[T]`     | One scheduled run answering `T`; what `ScheduleAfter` feeds from. |
| `JobHandle`  | Untyped job handle, `Job[T].Handle()`; what dependencies are declared with. |
| `Plugin`     | Interface: `Name()`, `Dependencies()`, `Init(configurator, config)`, `Start(kernel)`, `Stop(kernel)`, `Destroy()`. |

## Supervisor

- Kernels' resources are disjoint, so their locks never conflict. Nothing a
  job holds can be reached from another kernel.
- There is no `Run`. `main` spawns kernels, then lends the main thread to
  pinned jobs by calling `TickMainThread` until `Done` closes (see The main
  thread and pacing).

### Spawn, quit and terminate

Kernels come and go on demand. Only the `Supervisor` spawns, and only it
reaches another kernel: a kernel does not manage kernels. A plugin that needs
to is given the `*Supervisor` in its config, and every Supervisor method is
safe from its jobs and handlers. A kernel can still end itself or the
application, as the supervisor would:

| | One kernel | The application |
|---|---|---|
| From the kernel | `Kernel.Quit()` | `Kernel.Terminate()` |
| From the supervisor | `Supervisor.QuitKernel(id)` | `Supervisor.Terminate()` |

**Quit** always means one kernel, and **terminate** always the application.
The kernel's two forward to the supervisor's, so a plugin that only ends its
own kernel or the application needs no supervisor in its config.

- **Spawn** runs every plugin's `Init`, then every `Start`, on the calling
  goroutine. The kernel is running when it returns. If any of them fails, the
  plugins already started are stopped in reverse, the jobs they scheduled
  finish, the plugins already initialized are destroyed in reverse, and
  nothing is left behind. Registration is paid on every spawn.
- **A pinned job waits for its kernel to be live.** One a `Start` or a `Stop`
  schedules while `Spawn` runs goes to the main thread as `Spawn` returns. A
  `Spawn` that fails, or that `Terminate` refuses, runs those jobs itself on its
  own goroutine as it waits for them: main spawns its kernels before it
  ticks, so the main thread is often the one waiting on `Spawn`, and a pinned
  job of a timer's first beat would otherwise wait on it for good.
- **Quit** never waits, so a kernel can quit itself from its own job. The
  kernel stops being reachable, calls `Stop` on its plugins in reverse, finishes
  the jobs it already has (including those `Stop` scheduled), calls `Destroy`
  on its plugins in reverse, then is removed. The supervisor and its other
  kernels run on, and are not told.
- **Failure is the LogHandler's call.** The kernel never ends itself over an
  error. `LogErr` is told, and a LogHandler that wants the failing kernel gone
  calls `QuitKernel(source)`, or `Terminate` if the game cannot live without
  it.
- **Terminate** is the only end. It quits every live kernel, refuses further
  spawns, and closes `Done` once all are gone. It never waits either, so a
  kernel's own job may terminate. Running out of kernels does not end the
  application, since a game may quit its last kernel just to spawn the next.

A kernel's config is given to `Spawn`, its constructor:
`Spawn(config map[PluginName]any, workerCount, plugins...) (KernelID, error)`.
Plugins cannot change it. `workerCount` is how many goroutines run the kernel's jobs, chosen
by the caller: `runtime.GOMAXPROCS(0)` keeps every CPU busy, and 1 runs the
kernel sequentially (see Sequential kernels). Below 1 is a composition error
and panics.

**Kernels are named by ID.** `Spawn` answers a `KernelID` from a counter the
supervisor increments atomically, so it is unique for the process's life and
never reused. `GetKernel`, `QuitKernel` and every log line take it. An
ID kept past its kernel's quit names no kernel, rather than whichever was
spawned next. A plugin that needs another kernel's ID is given it in its
config, as it is given the supervisor.

### Interop

Kernels reach each other only by publishing into one another:
`Supervisor.GetKernel(id).Publish(event)` for one kernel,
`Supervisor.Broadcast(event)` for every live kernel in spawn order. The event
is copied in and published like any other: the target's handlers run on the
publisher's goroutine, and the jobs they schedule run in the target kernel.
There is no reply: a reply is another publish going back, and a handler
replying that way recurses, so an exchange between kernels needs a condition
that ends it.

Neither allocates. An event nothing in the target subscribes to is dropped
silently.

## Plugins

`Plugin` is an interface with `Name()`, `Dependencies()`,
`Init(configurator, config)`, `Start(kernel)`, `Stop(kernel)` and
`Destroy()`:

- **Name** is a `PluginName`, unique among one kernel's plugins; two plugins
  of one name are a composition error and panic in `Spawn`. It keys the
  plugin's part of the config.
- **Order** is the order of the plugins passed to `Spawn`. A plugin
  that needs another's resource during registration is listed after it and calls
  `Configurator.Resource[T]`. `Start` runs in that order, `Stop` in reverse.
- **Dependencies** names the plugins whose resources a plugin's `Init` needs;
  nil is none. Before any `Init`, `Spawn` checks each is listed before the
  plugin naming it, and never sorts: one listed later or not at all, the
  plugin itself, or a name given twice is a composition error and panics,
  naming both plugins. Socket bindings resolve after every `Init` and are not
  dependencies. See [ADR 0007](adr/0007-plugins-declare-dependencies-checked-not-sorted.md).
- **Init and Destroy are a pair,** as Start and Stop are. Whatever `Init`
  acquires, such as an implementation it installs with `InitResource`,
  `Destroy` releases. `Destroy` runs after the kernel's last job, for every
  plugin whose `Init` succeeded, started or not.
- **Config** is a `map[PluginName]any` per kernel, given to `Spawn`. Each
  plugin's `Init` is handed only its own part, the value under its `Name`, a
  pointer to its `Config`, or nil if there is none.
- **A plugin's constructor takes no parameters:** `NewPlugin()`. All a
  plugin can be configured with is a plain `Config` struct of values in its
  package, given as a pointer, `&metronome.Config{...}`, its config part.
  `Init` reads it in one line, `kernel.PluginConfigOrDefault(config,
  &Config{...})`: the pointer given, or else the default passed, or a zero
  `Config` when none is. A part of another type, a `Config` by value
  included, is a composition error and panics. The pointer spares each
  plugin the nil check; the plugin never writes through it. No functional
  options: nothing outside `Init` reaches into the plugin.
- **Config arguments** set any plugin's config value from the command line,
  with no rebuild, for a player, a tester or CI:
  `--config <plugin>/<field path>=<value>`, or `-config`, given once per
  value, anywhere before a `--`. No game opts in: `Spawn` reads them from
  `os.Args` itself, whether or not the game parses its flags, and the kernel
  registers the `config` flag on `flag.CommandLine`, so the game's
  `flag.Parse` and `go test -args` accept it. A game that defines a `config`
  flag of its own panics at start, as package `flag` does on any name defined
  twice. A game parsing a `FlagSet` of its own declares `config` there.
  - **The key** is the plugin's `PluginName`, then the path of the field,
    each step joined by `/`: `host/MainWindow/Size/Width=1280`. The plugin is
    the longest of the spawn's plugin names that opens the key, so
    `gfx/recording/Field` is `gfx/recording`'s. Each step names a field as
    `encoding/json` matches a key: by its `json` tag or its Go name, exactly
    or else ignoring case. The field names are the documentation: no plugin
    lists them anew.
  - **The value** is JSON (`2`, `true`, `[1,2]`, `{"Width":1280}`,
    `"123"`), or else a JSON string (`wayland`, `C:/saves`). It is decoded
    into the field by `encoding/json`, unknown fields refused, a slice or a
    map replaced whole, a struct given an object a field at a time, so the
    fields the object leaves out keep theirs. A `time.Duration` takes
    `time.ParseDuration`'s text, `300ms`, a number still meaning
    nanoseconds. An enum takes a number, or its name where it unmarshals
    text: `host.LinuxWindowSystem` and `gfx.Backend` do.
  - **The seam** is `PluginConfigOrDefault`, the one place that knows the
    plugin's `Config` type: `Init` is handed the arguments naming it beside
    its part, and `PluginConfigOrDefault` answers a copy of the part, the
    default or a zero `Config` with their fields set, so a plugin absent
    from the config map takes them too, and the caller's `Config` is never
    written. A pointer on a field's path is pointed at a copy.
  - **A failure** fails the spawn, naming the plugin, the key and the value:
    a field that does not exist, a value that does not fit it, or arguments
    naming a plugin whose `Init` never calls `PluginConfigOrDefault`. The
    plugin is destroyed with those initialized before it. An argument with
    no `=` fails every spawn. One naming no plugin of the spawn is logged as
    a warning and the spawn goes on, since another kernel of the process, or
    another test, may have that plugin.
- **A plugin is never a resource,** so nothing reaches its lifecycle
  methods. What it offers others is an interface it implements, bound to
  the socket that needs it; such small interfaces live in the declaring
  plugin package's `sockets.go`, its resources in `resources.go`. mcp's
  socket type is the exception: it lives in `plugins/mcp/capability`, which
  imports neither of the protocol libraries the broker in `plugins/mcp`
  does, so a provider binding it imports neither
  ([mcp's socket](https://github.com/dvoyni/cog/issues/1083)).
- **Sockets bind plugins to each other, and are no resources.** v1's Ports
  and Adapters, renamed. A plugin that needs an implementation declares a
  socket of `T` in `Init`, `DeclareExclusiveSocket[T](optional)` for one
  implementation or `DeclareSocket[T](optional)` for any number of values.
  A plugin binds an exclusive socket with `BindSocket[T](bind)` and attaches
  values to a socket of any number with `AttachSocket[T](value)` (below)
  ([ADR 0008](adr/0008-bindings-chain-in-plugin-order.md)).
  - The handle the declaration answers is the only way to its values: a
    socket takes no lock and has no lookup, so no task reaches an
    implementation but through what the declaring plugin offers, in the
    resources it installs.
  - Bindings and attachments resolve after every plugin's `Init` and before
    any `Start`, so the declarer may be listed anywhere; only the order of
    the plugins binding one exclusive socket among themselves matters. `Get`
    in `Init` panics; a plugin keeps the handle and reads it from `Start`
    on, or when its resource is used.
  - A socket is identified by `T`, named with the suffix `Socket`:
    `platform.WriteFSSocket`, `platform.ReadMountSocket`. Two
    sockets of one interface need two named types. Declaring one twice, an
    exclusive socket with no binding or a socket of any number with nothing
    attached when it is not optional, and a socket's refusals below are
    composition errors, and `Spawn` panics naming the socket and the
    plugins. No socket has a default implementation: a game lists the
    plugin that implements it, a headless one included.
  - **An exclusive socket is bound,**
    `BindSocket[T](func(replaced T, bound, declared bool) T)`. Once every
    `Init` has run, the kernel calls each binding of the socket in plugin
    order: the first is handed the zero `T` with `bound` unset, each later
    one the answer of the one before with `bound` set. The declarer gets the
    last answer, so a binding may fill the socket, delegate to what it
    replaces, fall back on it, or drop it. One mechanism serves
    implementations, adapters and tests alike: host fills platform's
    windows, steamworkshop's URL opener, listed after host, shows web pages
    in Steam's overlay and hands every other URL to host's, and rendertest's
    harness puts itself in front of gfx's instance, the recording one or
    wgpunative's, to answer and check what each shader reflects
    ([an override is handed what it replaces](https://github.com/dvoyni/cog/issues/1255)).
    - **Filling, the common case, takes a helper,**
      `kernel.Fill[T](value)`, a binding that answers `value` and panics
      when the socket was bound before, since a sole implementation refuses
      another: host binds
      `BindSocket(kernel.Fill[platform.WindowsSocket](win32Windows{plugin: p}))`.
    - **Order matters among the plugins binding one socket,** and only
      there: a binding that wraps another is listed after it. Two window
      systems listed together, or a wrapper listed before what it wraps and
      fills, fail at `Spawn`.
    - **A binding that panics is a composition error** naming the socket,
      the plugin, the plugins bound before it and the panic's value:
      `kernel: plugin "platform/headless" binding platform.WindowsSocket panicked: the socket is already bound, by "host"`.
    - A binding of a socket nobody declares is called with `declared`
      unset, and its answer dropped, so a plugin offering an implementation
      does not force its declarer into the game.
    - A nil binding, a binding of a socket that takes any number, and a
      declared socket's binding answering nil are composition errors.
    - A binding reaches the implementation it replaces, which the socket
      otherwise keeps to its declarer.
  - **A socket of any number is attached to,** `AttachSocket[T](value)`.
    Any plugin attaches values, the game's included: render's and canvas's
    read mounts of their assets, a game's own, each mcp provider's
    capabilities. Values attached to a socket nobody declares are dropped,
    so listing the declaring plugin is the gate: a game that lists ecs and
    not mcp runs, and a game that lists mcp gets ecs's tools
    ([mcp's socket: what a provider binds, where it lives, and a game that lists no mcp](https://github.com/dvoyni/cog/issues/1083)).
    Attaching to an exclusive socket, or a nil value, is a composition
    error.
  - A declarer that must know who attached each value reads
    `Socket.Entries()`, beside `GetAll`: the same values, in plugin order,
    each a `SocketEntry[T]` holding the `Value` and the `Plugin`, the
    `PluginName` of the plugin that attached it. Like `GetAll`, it panics in
    `Init`. mcp's broker names each tool `<plugin>_<name>` from it, so no
    provider chooses or forges its prefix, and the kernel's unique plugin
    names keep tools apart across plugins
    ([mcp's socket](https://github.com/dvoyni/cog/issues/1083)).
  - The description lists an exclusive socket's bindings in their order,
    `bound by host, steamworkshop`, and a socket's attachments by plugin.

## Tasks and jobs

A **Task** is registered code that touches resources. A **Job** is one run of
a task. Tasks are the only code that holds locks, and jobs are only ever
scheduled from inside a publication (see Executor).

```go
type DamageArg struct{ Target EntityID; Amount int32 }
type Dead struct{ Target EntityID; Dead bool }

// in Init:
c.damage = configurator.RegisterTask(func(access *kernel.Access) kernel.TaskBody[DamageArg, Dead] {
	health := access.Write[Health]()
	pos := access.Read[Position]()
	return func(k *kernel.Kernel, arg DamageArg) Dead { /* health.Get(), health.Set(...), pos.Get() */ }
})
c.announce = configurator.RegisterTask(func(access *kernel.Access) kernel.TaskBody[Dead, kernel.NoResult] {
	return func(k *kernel.Kernel, d Dead) kernel.NoResult { /* ... */ }
})
```

- **Requesting a handle is declaring the lock.** `RegisterTask` runs the
  constructor once. Each `access.Read[T]()` or `access.Write[T]()` both
  declares the lock and returns the handle the body uses, so the two cannot
  drift apart. A write supersedes a read of the same resource. The body is a
  `TaskBody[A, B]`, `func(k *Kernel, arg A) B`, closing over its handles. A
  task that locks nothing requests no handle, takes nothing `NoArg`, answers
  nothing `NoResult`.
- **A plain function as a task.** `RegisterTask0` … `RegisterTask8` take a
  function of the form kernel, arg, zero to eight parameters, result. Each
  parameter is a `Parameter`, a handle type whose zero value's
  `Declare(access)` declares its locks and returns it bound; `Read` and
  `Write` are parameters, and other packages build their own on `Access`.
  The constructor is written for you, so this is the common form; a task that
  needs `Use` or setup of its own is written with `RegisterTask`.
- **Calling another task inline.** `access.Use(task)` folds `task`'s locks
  into this task's and returns the direct call, which the body runs inside its
  own job with those locks already held: no scheduling, no allocation, the
  result returned directly. Pinning does not apply to such a call.
- **Composition errors panic.** A resource not yet initialized, an arg or
  result that is not pointer-free, a nil constructor or body, or a task
  of another kernel passed to `Use` panics at registration, so the mistake
  surfaces in `Spawn` rather than at the first run. `A` and `B` have no size
  limit.
- **A task is a pointer, not a type.** `RegisterTask` returns a `*Task[A, B]`
  belonging to that kernel. A plugin keeps it, usually in a field of its own
  struct. One plugin value per kernel keeps each kernel's tasks apart.
- **Running allocates nothing.** The body is created once, at registration,
  so its captures are allocated once; scheduling and running a job allocate
  nothing.
- **Typed jobs, untyped dependencies.** Scheduling returns a `Job[B]`, typed
  by the task's result. Dependencies are declared with `JobHandle`, which
  `Job[B].Handle()` gives, so any job can wait on any other while only a
  matching job can feed one. `JobHandle` is a concrete struct, not an
  interface, because boxing a `Job[B]` allocates. A `JobHandle` kept past its
  job reads as finished.
- **Concurrency is the lock set's.** Jobs of one task run at once when it
  declares only reads, and one at a time when it declares a write.
  Many writers to different parts of one resource are better batched into one
  job than split across many.
- **No order between conflicting jobs.** Jobs whose locks conflict run one at
  a time, in no guaranteed order. The one promise is against starvation: a
  waiting writer reserves what it writes, so no job that became ready after it
  locks those resources first. Work that must happen in an order says so with
  a dependency.
- **Jobs always complete.** There is no failed job. A body that panics is
  recovered, its panic and stack go to `LogErr`, and the job finishes with the
  zero result, so its dependents, and the jobs fed by its result, still run.
- **Pinning.** `Configurator.PinToMainThread(task)` makes the task's jobs run
  on the main thread, for window and GPU calls a
  platform allows on one thread only. A pinned job waits for dependencies and
  locks like any other, and can feed and be depended on; only where it runs
  changes. The main thread runs them when `main` calls
  `Supervisor.TickMainThread` (see The main thread and pacing).
- **Background tasks.** `Configurator.RunInBackground(task)` has a worker
  take the task's ready jobs only when no other job is ready, in the order
  they became ready, for long work beside a game's frames
  ([canvas: Preload's conversion jobs take every kernel worker, so frames drawn during a preload fall to 8â€“20 fps](https://github.com/dvoyni/cog/issues/1141)).
  Workers otherwise take ready jobs first come, first served, so a burst of
  long jobs queued every job of the frames after it. A background job waits
  for dependencies like any other, and asks for its locks only once a worker
  takes it, so it holds and reserves none while it waits: a backlog of them
  holding their locks would keep a frame's job writing what they read
  waiting for the whole backlog. It can feed and be depended on. One
  already running is not stopped, so a job that becomes ready while every
  worker runs one waits for one to end.
  Holding a worker back from them was weighed and left out: a kernel of two
  workers would run its background work at half the pace. A pinned task
  cannot run in the background, since the main thread has no workers to
  spare.

### Pointer-free data

Every task arg, task result and event must contain no pointers at any depth:
no pointers, slices, maps, strings, interfaces, channels or funcs.
`RegisterTask` checks a task's arg and result, and `Subscribe` checks its
event, and either fails registration otherwise. An event nothing
subscribes to is never delivered, so events published into another kernel
are covered too.

This buys:

- **The GC leaves the kernel alone.** Work in flight holds no pointers, so
  the GC never scans it, however much there is.
- **No leaks of locked state.** Nothing a task or handler passes on can point
  into a resource, so nothing it saw under a lock outlives the lock (a rule
  v1 could only state in a comment).
- **Values copy freely.** Every job fed by one result gets its own copy, and
  an event crosses into another kernel by plain copy.

Strings are not allowed. Text a task needs travels as a hash or an ID, with
the text itself kept in a resource; so does any other bulk data (paths,
buffers, lists).

## Executor

An `Executor` is one publication's work batch. `Kernel.Publish` hands one to
each handler in turn, and submits the whole batch once the last handler
returns. Nothing scheduled on it
starts before then, so every job of the batch is still pending while the
handlers build it.

```go
func (ex *Executor) Schedule[A, B any](task *Task[A, B], arg A, deps ...JobHandle) Job[B]
func (ex *Executor) ScheduleAfter[A, B any](task *Task[A, B], from Job[A], deps ...JobHandle) Job[B]
func (ex *Executor) Join(deps ...JobHandle) JobHandle
func (ex *Executor) Publish[E any](in JobHandle, event E) (E, JobHandle)
```

- **`Schedule`** adds a job with the arg given, to start once every job in
  `deps` has finished and the task's locks are free.
- **`ScheduleAfter`** is `Schedule` with `from`'s result as the arg. The job
  starts after `from` and `deps`, and every job scheduled after the same
  `from` gets its own copy of the result. The types line up by construction: a
  `Job[A]` can only feed a `Task[A, _]`. `from` must belong to the same batch,
  since a result does not outlive the batch it was produced in.
- **`Join`** adds an empty job that finishes once all of `deps` have. It is
  how several jobs travel on as one dependency.
- **`Publish`** on the executor is a nested publication into the same batch,
  so its handlers' jobs can depend on and feed jobs already scheduled. A
  handler publishing on its `*Kernel` instead starts a separate batch, which
  is correct but cannot feed this one.
- **Async only.** Nothing waits inline. That rules out v1's nested synchronous
  dispatch and the lock-closure folding it needed.
- **Why scheduling lives here.** The kernel has no `Run`. Every job is born in
  a publication's batch, which is what makes `ScheduleAfter` safe: a producer
  cannot finish before the consumer is attached. A task or a plugin's `Start`
  that wants work done publishes an event.

## Execution

- **Where jobs run is the kernel's business.** A job starts once its
  dependencies have finished and its locks are free; nothing is promised
  about which goroutine runs it, except for pinned jobs.
- **Workers.** Each kernel runs its jobs on its own `workerCount` goroutines,
  started before the first `Start` and ended once the kernel has drained. An
  idle worker parks and is woken when a job becomes ready.
- **Quit completes.** A kernel that quits is removed once its plugins'
  `Stop` has run and every job it has, including those `Stop` scheduled, has
  finished. From the moment the `Stop`s return, `Publish` publishes nothing,
  so the jobs left can only run out. That includes pinned jobs, so a kernel's
  quit waits on the main thread to tick them, except the teardown of a
  failed `Spawn`, which runs them itself.

### Sequential kernels

`Supervisor.Spawn(config, 1, plugins...)` spawns a kernel whose jobs all run
one at a time, on its one worker. It suits a kernel that wants sequential
execution, such as a server simulation, where parallelism comes from running
many kernels.

- A job still waits for its dependencies, and runs in the order it became
  ready, a background job only once no other is ready.
- Locks never contend, since nothing runs alongside a job.
- A task pinned to the main thread still runs there.
- **No kernel is tied to an OS thread.** Only the main thread is, for pinned
  jobs. A worker locked to its own thread was measured against one that is
  not: on mostly idle servers the locked one cost twice the CPU and three to
  four times the tick latency, because waking it means waking that one OS
  thread, and under full load it gained nothing.

### The main thread and pacing

`main` spawns kernels, then ticks the main thread until the application
ends.

```go
func init() { runtime.LockOSThread() } // keep main on the main thread

func main() {
	s := kernel.NewSupervisor(nil)
	// ... spawn kernels
	for s.WaitMainThread() {
		s.TickMainThread()
	}
}
```

- **Kernels pace themselves.** Nothing in `main` drives frames. A plugin with
  a timer runs its own goroutine and publishes its kernel's update event on
  each tick, so kernels run at different rates and none waits on another.
- **`Supervisor.TickMainThread()`** runs every pinned job
  (`Configurator.PinToMainThread`) pending so far, and returns. It never
  waits: with nothing pending it returns at once.
- **`Supervisor.WaitMainThread()`** blocks until a pinned job may be pending
  or `Done` closes, and answers false once `Done` has closed, so main idles
  without spinning a core between ticks. It may wake with nothing pending.
- **Platform loops become pinned tasks.** host's window work,
  event polling included, runs in platform's and input's pinned tasks and in
  pinned tasks of its own, and wgpunative's surface and device-lifetime work
  in the gfx tasks it pins. A pinned job must return: one that never does
  holds the main thread for good.
- **A kernel's quit cannot end the main thread,** because no kernel owns
  it. `Terminate` does, through `Done`.
- **Main ticks until `Done`.** A kernel quitting waits for its pinned
  jobs, so a main loop that stops ticking early leaves that quit, and so
  `Terminate`, waiting for good.

### Waiting from outside

Code outside the kernel, a test or a tool, reaches a kernel with
`Supervisor.GetKernel(id)` and learns when its jobs are done through a
reusable `Signal`:

```go
game := s.GetKernel(gameID) // the KernelID Spawn answered
sig := kernel.NewSignal() // once; allocates once
_, done := game.Publish(Hit{Target: 1, Damage: 3})
game.Notify(sig, done) // signals once done finishes, or now if it has
<-sig.C()
```

- **`Kernel.Notify(sig, job)`** signals `sig` once `job` has finished, or at
  once if it has, so no finish is missed however late it is called. A `JobHandle` belongs to one kernel, so `Notify` lives on that
  kernel and names none.
- **`Signal`** holds one value and is sent to without blocking, so a job is
  never held up by a slow reader, and one `Signal` reused many times
  allocates nothing.
- **Only outside code waits, and never the main thread.** A task or handler
  blocking on a `Signal` can deadlock the kernel. The main thread blocking on
  one can deadlock a pinned job the waited-on work depends on.
- **A `*Kernel` kept past its quit** stays safe to call: `Publish`
  publishes nothing and `Notify` signals at once.

## Events

- `Publish` is synchronous. Handlers run one by one, in their settled order,
  on the publishing goroutine, and `Publish` returns after the batch is
  submitted.
- **Order.** `Subscribe` returns a `Sub[E]`, and
  `Configurator.OrderSubscriptions(before, after)` declares that one handler
  runs before another. Once every plugin has registered, each event's
  handlers are sorted to satisfy every declaration, keeping subscription
  (plugin) order wherever none decides. A cycle fails registration. `Sub` is
  typed by its event, so only two subscriptions to the same event can be
  ordered. Any plugin holding both may order them. A plugin that lets others
  order around its handlers publishes its subscriptions in a resource.
- **The handler signature:**

  ```go
  type SubscriptionFunc[E any] func(k *Kernel, ex *Executor, in JobHandle, event E) (E, JobHandle)
  ```

  `in` is the previous handler's out dependency (the zero `JobHandle` for the
  first). A handler returns the event and its own out dependency: a job it
  scheduled, `ex.Join(...)` of several, or `in` unchanged. `Publish` answers
  the last handler's pair, so the publisher can order later work after
  everything the handlers started.
- **Value in, value out.** A handler changes the event by returning a changed
  copy, and the next handler receives that. A pointer would be simpler to
  write, but handing `&event` to a handler moves it to the heap at any size
  (measured: 1 alloc per publish, versus 0 by value). The cost is a copy of
  the event in and out of each handler, so events stay small.
- Handlers declare no locks and get no resource handles. A handler's work is
  to decide what to schedule, and to adjust the event.
- **Example:**

  ```go
  configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, e HitEvent) (HitEvent, kernel.JobHandle) {
  	hit := ex.Schedule(c.damage, DamageArg{Target: e.Target, Amount: e.Damage}, in)
  	said := ex.ScheduleAfter(c.announce, hit) // gets hit's Dead
  	return e, ex.Join(hit.Handle(), said.Handle())
  })
  ```

  An event is pointer-free, so it can be the arg: a `Task[HitEvent, B]`.
  The closure above captures `c`, but `Subscribe` runs at registration, so it is
  allocated once, not per publish.
- A task may publish. Its handlers run inline in the job while the job's
  locks are held, which is safe because handlers touch no resources.
- **A `JobHandle` means something only in its own kernel.** An event carrying
  one into another kernel arrives meaningless.

## Description

A kernel describes its own composition: `Kernel.Describe()` answers a plain
value, with a `String` that writes it as text. mcp's `mcp_architecture` tool
answers that text, and tests and a debug print may call it as mcp does
([kernel: a description of a kernel's composition, and mcp_architecture serving it](https://github.com/dvoyni/cog/issues/1091)).

- **Recorded at registration, fixed from `Start`.** The kernel records each
  part as plugins register in `Init`, a cold path the alloc-free exemption
  covers, and from `Start` on the description no longer changes. A caller
  outside any task, as mcp's tool is, reads it without taking a lock. Its
  slices are the kernel's own, which the caller must not change, as
  `Socket.GetAll`'s are. `Describe` and `String` are cold paths too, exempt from the alloc-free
  rule, so they belong in tools, tests and debug prints, not on a per-frame
  path.
- **What it holds,** each part in order:
  - **plugins**, as given to `Spawn`;
  - **resources**: each type, and the plugin that initialized it;
  - **sockets**: each type, its declaring plugin, whether it is exclusive,
    whether it is optional, and the plugins binding it or attaching to it,
    in plugin order;
  - **tasks**: each name, its registering plugin, the resources it reads and
    writes, and whether it is pinned to the main thread. The locks of the
    tasks it `Use`s and of its `Parameter`s, such as ecs's queries, are
    already folded in;
  - **events**: each type, its handlers in their settled order with each
    one's plugin and name, and the `OrderSubscriptions` declarations;
  - **contention** (below).
- **It does not tell which tasks a handler schedules.** That is code, not a
  declaration as v1's declared dispatch was. The description says so, so
  that nobody reads the absence as "none".

### Names

Every name in the description is one an agent can grep for.

- **Types are named by `kernel.TypeName`,** ported from v1 and public, as
  it was there: `reflect.Type.String()`
  with one rule added. A type is qualified by its package's short name,
  `render.Frame`. A named type declared in a package whose import path has an
  `internal` segment is named under its enclosing package, the segment before
  the last `internal`, since that is the name of the alias a caller writes:
  `plugins/render/internal/handle.Texture` reads `render.Texture`. The rule
  holds inside pointers, slices, arrays, maps, channels, functions and
  generic type arguments, whose import paths are shortened the same way.
- **Tasks and handlers are named from their function,** through
  `runtime.FuncForPC` at registration: a task registered with
  `RegisterTask0` … `RegisterTask8` from its body, one registered with
  `RegisterTask` from its constructor, and a handler from its
  `SubscriptionFunc`. `RegisterTask2(processEvents)` reads
  `input.processEvents`, and a closure reads as the compiler names it,
  `ui.(*Plugin).Init.func3`. A task's body is a named function wherever it
  can be, which keeps most names clean. `RegisterTask` takes no name.

### Contention

Two tasks contend when their lock sets conflict, one writing a resource the
other reads or writes, so that their jobs never run at the same time. v2 has
no phases, and which tasks run together depends on what is scheduled, so the
description reports the static fact:

- the resources, ranked by how many task pairs conflict on them, each with
  the tasks writing it and a count of the tasks reading it;
- the ten task pairs sharing the most conflicting resources, and a count of
  the rest;
- `contended`, false when no pair conflicts.

Its text says, as v1's did, that contention is how shared state works and
not a defect: it is read to find what serialises, not to report a bug.

## Errors and logging

There is one `LogHandler` per supervisor, given to `NewSupervisor`.
Every method takes the source `KernelID` first: `LogErr(source, err)`,
`LogWarn(source, msg, args...)`, `LogDebug(source, msg, args...)`.
`Kernel.Logger()` returns the kernel's `Logger`, whose methods fill in its
ID. The kernel formats nothing and writes nothing itself.

The LogHandler is the only place errors go, and it is also what decides what they
mean. There is no error handler and no verdict: the kernel forwards the error
and carries on. A LogHandler that wants a failing kernel gone calls
`Supervisor.QuitKernel(source)`, and one that wants the application gone calls
`Terminate` or panics. An application that wants the errors back implements a
LogHandler that keeps them. `LogWarn` and `LogDebug` are slog-style.

A job whose body panics is recovered, and the panic passed to `LogErr` with
its stack, wrapping the exported `ErrTaskPanicked`, so a LogHandler tells a
panic from an error a plugin logged with `errors.Is`, as v1's
`ErrPluginPanic` let it
([kernel: a LogHandler tells a task panic from a logged error](https://github.com/dvoyni/cog/issues/1127)).
That covers a handler panicking in a publication the body made,
though the batch that publication was building is lost. A panic anywhere
else, such as a handler run by a `Publish` from outside a job, is not the
kernel's to recover: a panic is a terminal state. A panic raised by `LogErr`
itself is not recovered again, so it ends the process. That is what
`StdLogger` does on purpose.

**Once forms.** `LogErrOnce`, `LogWarnOnce` and `LogDebugOnce` take a
string key and log only the first call under it, until `ForgetLogOnce(key)`
clears it, and answer whether they logged, so a caller can keep what it
said. They are for a
condition true every frame: worth saying once,
noise at the frame rate. The key names the condition, such as
`"sprite:missing:" + path`, and keys of different kernels never collide. A
constant key costs nothing to pass; one built at run time allocates, which
logging, being exempt from alloc-free, may do. A condition
that can be repaired must be forgotten, or it stays silent for the kernel's
life. Deduplication is the LogHandler's: the kernel only forwards.

A nil LogHandler means a new `StdLogger`: `LogErr` panics, `LogWarn` writes to
stderr, `LogDebug` to stdout, each prefixed `[kernel N]`, and the Once forms
keep their keys in a map. Every error is fatal under it, which suits
development.

Every method other than a getter (`ID`, `Done`, `Logger`,
`Configurator.Resource`, `Read.Get`) is named for what it does, starting with
a verb. Internally, paired verbs follow [the shared Go rules](https://github.com/dvoyni/rules/blob/main/GO-RULES.md).

## Implementation

How the kernel keeps its promises, and why it does so this way. The code
comments carry the detail; this is the shape.

- **Storage is pools of slots.** Jobs, successor edges, signal edges and each
  task's args live in `container.Pool`s: chunks that never move, addressed by
  `uint32` index, reused most recent first. A job slot carries a generation,
  advanced each time the slot is released, so a stale `JobHandle` reads as
  finished rather than naming the slot's next job.
- **The job graph owns waiting.** Only the job graph counts what a job
  still waits for (its dependencies and its batch's hold), so only it decides
  when a job is ready. It hands each ready job to the kernel, which routes it
  to the lock combiner, the workers or the main thread; finishing a job there
  sends its Signals, feeds its result and hands on its successors.
- **A job's successors are edge lists, not queues.** Each of a job's two
  lists (dependent jobs, armed `Signal`s) is one atomic `uint64`: the slot's
  generation in the high 32 bits, the head edge in the low 32. Linking is one
  compare-and-swap that succeeds only while the generation is the handle's
  and the list is not closed, so a dependent added after the job finished
  learns that at once, and a stale handle is refused. Finishing swaps in the
  closed marker and walks what it took. A mutex per job would guard the same
  invariant across several fields; packing it into one word makes it one
  compare-and-swap, and contention is per job and rare. Signal edges hold a
  pointer, so they have their own pool and the job and successor pools stay
  pointer-free.
- **Shared queues use a mutex.** Measured against lock-free versions, the
  mutex `container.Queue` and `Pool` lose little uncontended and avoid
  compare-and-swap storms under contention, without a tuned backoff.
- **A batch holds its jobs.** Every job starts waiting on one hold besides its
  dependencies; `submit` releases the batch's holds once the last handler
  returns, which is what keeps every job of a batch pending while handlers
  build it.
- **Locks are granted by a combiner.** A task's locks are two bit masks
  (reads, writes) over the kernel's resources, as long as its highest
  resource needs. A job whose dependencies have finished is queued for the
  lock combiner, which whichever goroutine wins a `TryLock` becomes: it
  unlocks the resources of finished jobs, then walks the waiting jobs oldest
  first, granting each whose locks are free and letting each that cannot run
  reserve what it writes. It looks at the queues again after unlocking, so no
  queued work is stranded. A job that locks nothing skips it.
- **Background jobs wait in a queue of their own, before the combiner.** A
  background job whose dependencies have finished goes to the runner's
  background queue instead of the lock combiner. A worker that finds the
  ready queue empty admits the oldest to the combiner, unless one admitted
  is still waiting for its locks, so a lock held long keeps back one
  background job, not the lot; once its locks are held it joins the ready
  queue. A busy kernel pays nothing more per job.
- **Workers park on a token channel.** A worker that finds nothing ready in
  either queue counts itself idle, looks once more, and parks; a job made
  ready while any worker is idle puts a token in a channel with a slot per
  worker, so no wake is lost and a busy kernel pays one atomic load per job
  for it.
- **Draining counts what is outstanding.** One counter covers every job not
  yet finished and every `Publish` still running. A `Publish` counts itself
  before checking whether the kernel is closed, so a drain never sees zero
  while a publication that passed the check still runs.

## Decided against

- **`Exclusive`.** v1 let a handler refuse to run alongside itself, to guard
  mutable state in its factory closure. A v2 task's state lives in the
  resources it locks, which already guards it, so v2 has no `Exclusive`.
- **Policing payloads between kernels.** An event published into another
  kernel is copied as it is and never looked inside. A field that means something only in the sending kernel, such as a
  `JobHandle`, arrives meaningless, and keeping such fields out is the
  sender's business.
- **Resources at runtime.** Resources are created only during registration,
  and none is added or removed while a kernel runs. A resource that has no
  value yet is created empty instead: `InitResource[gfx.Backend](nil)`, filled
  later by a task holding its `Write`.

## Deferred

- **Tracing the scheduler.** v1 could describe its handlers and lock sets,
  report contention, and trace the scheduler. The first two are the
  description (see Description); tracing is not yet carried over.
