# kernel guide

How to use `github.com/dvoyni/cog/kernel`, with examples. For the reasons
behind each choice, see [design.md](design.md).

- [Concepts](#concepts)
- [Quick start](#quick-start)
- [Plugins](#plugins)
- [Resources](#resources)
- [Sockets](#sockets)
- [Tasks](#tasks)
- [Events and handlers](#events-and-handlers)
- [Scheduling with the Executor](#scheduling-with-the-executor)
- [The main thread](#the-main-thread)
- [Several kernels](#several-kernels)
- [Waiting from outside](#waiting-from-outside)
- [Describing a kernel](#describing-a-kernel)
- [Errors and logging](#errors-and-logging)
- [Rules](#rules)

## Concepts

```
Supervisor ── lifetime, GetKernel and Broadcast, LogHandler
  ├─ Kernel 1  ── resources · tasks · handlers
  └─ Kernel 2  ── resources · tasks · handlers
```

| Type | What it is |
|---|---|
| `Supervisor` | Spawns and quits kernels, runs main-thread jobs, terminates the application. Owns the one `LogHandler`. |
| `Kernel` | Runtime handle passed to handlers and tasks: `ID`, `Quit`, `Terminate`, `Publish`, `Notify`, `Logger`, `Describe`. |
| `Plugin` | Your code: `Init`, `Start`, `Stop`, `Destroy`. |
| `Configurator` | Handed to `Plugin.Init`: declares resources, sockets, tasks and subscriptions, and binds to other plugins' sockets. |
| `ExclusiveSocket[T]` / `Socket[T]` | The one handle to a socket a plugin declared: its binding, or its bindings, from `Start` on. |
| `Access` | Handed to a task's constructor: `Read[T]`, `Write[T]`, `Use(task)`. |
| `*Task[A, B]` | Registered code taking arg `A` and answering result `B`. |
| `Executor` | One publication's batch of work: `Schedule`, `ScheduleAfter`, `Join`, `Publish`. |
| `Job[T]` / `JobHandle` | One scheduled run of a task; the handle is what dependencies are declared with. |
| `Signal` | Lets code outside the kernel wait for a job. |

The flow is always the same: something publishes an event, the event's
handlers schedule jobs on an `Executor`, and the jobs run on the kernel's
workers once their dependencies have finished and their locks are free.

## Quick start

A complete program in two plugins. `clockPlugin` paces the kernel by
publishing a `Hit` on its own timer; `scorePlugin` adds each hit to a score,
logs the total, and ends the application after three rounds. `main` only
spawns and lends the main thread.

```go
package main

import (
	"fmt"
	"runtime"
	"time"

	"github.com/dvoyni/cog/kernel"
)

const (
	clockName kernel.PluginName = "clock"
	scoreName kernel.PluginName = "score"
)

// ClockConfig is clockPlugin's part of the kernel's config.
type ClockConfig struct {
	Period time.Duration
}

// ScoreConfig is scorePlugin's part of the kernel's config.
type ScoreConfig struct {
	Rounds int64
}

// Score is a resource: state the kernel owns and locks.
type Score struct{ Points int64 }

// Hit is an event. Events, task args and results are pointer-free.
type Hit struct{ Damage int32 }

// Total is a task result.
type Total struct{ Points int64 }

// clockPlugin paces the kernel: it publishes a Hit on every tick of its own
// timer.
type clockPlugin struct {
	config *ClockConfig
	stop   chan struct{}
}

func (p *clockPlugin) Name() kernel.PluginName { return clockName }

func (p *clockPlugin) Dependencies() []kernel.PluginName { return nil }

func (p *clockPlugin) Init(c *kernel.Configurator, config any) error {
	p.config = kernel.PluginConfigOrDefault[ClockConfig](config)
	return nil
}

func (p *clockPlugin) Start(k *kernel.Kernel) error {
	p.stop = make(chan struct{})
	go func() {
		ticker := time.NewTicker(p.config.Period)
		defer ticker.Stop()
		for {
			select {
			case <-ticker.C:
				k.Publish(Hit{Damage: 5})
			case <-p.stop:
				return
			}
		}
	}()
	return nil
}

func (p *clockPlugin) Stop(k *kernel.Kernel) error {
	close(p.stop)
	return nil
}

func (p *clockPlugin) Destroy() error { return nil }

// scorePlugin adds up hits, logs each total, and ends the application after
// the configured number of rounds.
type scorePlugin struct {
	config *ScoreConfig
	add    *kernel.Task[Hit, Total]
	report *kernel.Task[Total, kernel.NoResult]
}

func (p *scorePlugin) Name() kernel.PluginName { return scoreName }

func (p *scorePlugin) Dependencies() []kernel.PluginName { return nil }

func (p *scorePlugin) Init(c *kernel.Configurator, config any) error {
	p.config = kernel.PluginConfigOrDefault[ScoreConfig](config)
	c.InitResource(Score{})

	// Requesting Write[Score] declares the lock and returns the handle.
	p.add = c.RegisterTask(func(access *kernel.Access) kernel.TaskBody[Hit, Total] {
		score := access.Write[Score]()
		return func(k *kernel.Kernel, hit Hit) Total {
			s := score.Get()
			s.Points += int64(hit.Damage)
			score.Set(s)
			return Total{Points: s.Points}
		}
	})
	// Locks nothing: it only reports the result it is fed.
	p.report = c.RegisterTask(func(access *kernel.Access) kernel.TaskBody[Total, kernel.NoResult] {
		return func(k *kernel.Kernel, t Total) kernel.NoResult {
			k.Logger().LogDebug("score", "points", t.Points)
			if t.Points >= 5*p.config.Rounds {
				k.Terminate()
			}
			return kernel.NoResult{}
		}
	})

	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, hit Hit) (Hit, kernel.JobHandle) {
		added := ex.Schedule(p.add, hit, in)
		reported := ex.ScheduleAfter(p.report, added) // fed added's Total
		return hit, reported.Handle()
	})
	return nil
}

func (p *scorePlugin) Start(k *kernel.Kernel) error { return nil }
func (p *scorePlugin) Stop(k *kernel.Kernel) error  { return nil }
func (p *scorePlugin) Destroy() error               { return nil }

func init() { runtime.LockOSThread() } // keep main on the main thread

func main() {
	s := kernel.NewSupervisor(nil)
	config := map[kernel.PluginName]any{
		clockName: &ClockConfig{Period: 10 * time.Millisecond},
		scoreName: &ScoreConfig{Rounds: 3},
	}
	if _, err := s.Spawn(config, runtime.GOMAXPROCS(0), &clockPlugin{}, &scorePlugin{}); err != nil {
		panic(err)
	}
	for s.WaitMainThread() {
		s.TickMainThread()
	}
	fmt.Println("done")
}
```

Output:

```
[kernel 1] score points=5
[kernel 1] score points=10
[kernel 1] score points=15
done
```

## Plugins

```go
type Plugin interface {
	Name() PluginName
	Dependencies() []PluginName
	Init(configurator *Configurator, config any) error
	Start(kernel *Kernel) error
	Stop(kernel *Kernel) error
	Destroy() error
}
```

- **`Name`** is unique among one kernel's plugins; two plugins of one name
  panic in `Spawn`. It keys the plugin's part of the config.
- **Order** is the order of the plugins given to `Spawn`. `Init` and `Start`
  run in that order; `Stop` and `Destroy` run in reverse. A plugin that needs
  another's resource while registering is listed after it.
- **`Dependencies`** names the plugins whose resources `Init` needs; nil is
  none. `Spawn` checks, before any `Init`, that each is listed before the
  plugin, and panics naming both if one is later or missing, or if a plugin
  names itself or a name twice. It never reorders. A socket is no
  dependency: bindings resolve after every `Init`, whatever the order.
- **`Init`** declares everything: resources, sockets, tasks, subscriptions,
  and the bindings to other plugins' sockets. The `Configurator` is invalid
  once `Init` returns.
- **`Start`** runs once every plugin has initialized. The kernel's workers are
  already running, so `Start` may publish.
- **`Stop`** runs when the kernel quits. Jobs its publications schedule
  still run.
- **`Destroy`** runs after the kernel's last job, for every plugin whose
  `Init` succeeded, and releases whatever `Init` acquired.
- **Config** is a `map[PluginName]any` given to `Spawn`. Each plugin's `Init`
  is handed only its own part, a pointer to its `Config` under its `Name`, or
  nil if there is none. `Init` reads it with `kernel.PluginConfigOrDefault`,
  which answers the pointer given, or the default `Init` passes, or a zero
  `Config`, and panics on any other type, a `Config` by value included. A
  plugin's constructor takes no parameters, `NewPlugin()`.

```go
config := map[kernel.PluginName]any{
	physics.PluginName: &physics.Config{Gravity: -9.8},
	render.PluginName:  &render.Config{VSync: true},
}
id, err := s.Spawn(config, runtime.GOMAXPROCS(0), physics.NewPlugin(), render.NewPlugin())

// in render.Plugin:
func (p *Plugin) Name() kernel.PluginName { return PluginName }

func (p *Plugin) Init(c *kernel.Configurator, config any) error {
	p.config = kernel.PluginConfigOrDefault(config, &Config{VSync: true}) // render's part only
	// ...
}
```

If any `Init` or `Start` fails, the plugins already started are stopped, the
plugins already initialized are destroyed, and `Spawn` returns the error.

Keep tasks and subscriptions in fields of the plugin, and pass a new plugin
value to each `Spawn`. Registration runs again for every kernel.

## Resources

A resource is a value of any type the kernel owns, one per type per kernel.
It is created in `Init` and never added or removed while the kernel runs.

```go
c.InitResource(Health{Points: 10})
c.InitResource(Position{})
```

What a plugin offers other plugins' jobs is a resource it installs, such as
platform's `*WindowManager`. A plugin itself is never a resource, so no job
reaches its lifecycle methods. An implementation one plugin needs from
another goes through a [socket](#sockets).

A resource with no value yet is created empty and filled later by a task
holding its `Write`:

```go
c.InitResource[*Level](nil)
```

A plugin that must register against something an earlier plugin installed
names that plugin among its `Dependencies`, is listed after it, and reads it
with `Resource`:

```go
func (p *game) Dependencies() []kernel.PluginName { return []kernel.PluginName{platform.PluginName} }

// in its Init, once Spawn has checked platform is listed before it:
tasks, _ := c.Resource[platform.Tasks]()
```

Initializing the same type twice panics.

## Sockets

A socket binds plugins to each other. The plugin that needs an
implementation declares the socket of its type in `Init`, and the plugins
that implement it bind an exclusive socket, or attach to a socket of any
number, in theirs:

```go
// platform, which needs the windows and the files:
windows := c.DeclareExclusiveSocket[platform.WindowsSocket](true) // optional, at most one
mounts := c.DeclareSocket[platform.ReadMountSocket](true)         // optional, any number

// host, which implements the windows:
c.BindSocket(kernel.Fill[platform.WindowsSocket](implementation))
// a game, which ships its assets:
c.AttachSocket(platform.ReadMountSocket{FS: assets})
```

- **The declaration's handle is the only way to the socket's values.**
  `ExclusiveSocket.Get` answers what its bindings answered, or the zero `T`
  for an optional socket left unbound; `Socket.GetAll` answers the values
  attached, in plugin order. `Socket.Entries` answers the same values in the
  same order, each a `SocketEntry` with the `Value` and the `Plugin` that
  attached it, for a declarer that must know who attached what, as mcp's
  broker prefixes each tool with its plugin's name. A socket takes no lock
  and has no lookup, so no task reaches an implementation but through the
  resources the declaring plugin installs.
- **Bindings and attachments resolve after every `Init` and before any
  `Start`**, so the declarer may be listed anywhere; only the plugins
  binding one exclusive socket keep their order among themselves (below).
  `Get`, `GetAll` and `Entries` panic in `Init`: keep the handle, and read
  it from `Start` on, or when the resource is used.
- **A socket is its type**, named with the suffix `Socket`. Two sockets of
  one interface need two named types. Go infers `T` from the value, so a
  concrete value for an interface socket names `T`:
  `kernel.Fill[platform.WindowsSocket](implementation)`.
- **No socket has a default implementation:** a game lists the plugin that
  implements it, a headless one included.
- **Composition errors panic** at `Spawn`, naming the socket and the
  plugins: declaring one twice, an exclusive socket with no binding or a
  socket of any number with nothing attached when it is not optional, and
  the refusals below.

### Binding an exclusive socket

`BindSocket[T](func(replaced T, bound, declared bool) T)` binds an exclusive
socket. Once every `Init` has run, the kernel calls each binding of the
socket in plugin order, and the declaring plugin gets the last answer:

```go
// host, the sole implementation, refusing another:
c.BindSocket(kernel.Fill[platform.WindowsSocket](win32Windows{plugin: p}))

// steamworkshop's URL opener, listed after host, falling back to host's:
c.BindSocket(func(replaced platform.URLSocket, _, _ bool) platform.URLSocket {
	p.replacedURLOpener = replaced
	return urlOpener{plugin: p}
})

// rendertest's harness, which checks every shader gfx compiles:
c.BindSocket(func(replaced gfx.BackendSocket, _, _ bool) gfx.BackendSocket {
	return checkingInstance{BackendSocket: replaced}
})
```

- **It is handed what it replaces**: the zero value with `bound` unset for
  the first binding, the answer of the one before with `bound` set for each
  later one. It may fill the socket, delegate to what it replaces, fall
  back on it, or drop it.
- **Filling takes `kernel.Fill`**, a binding that answers its value and
  panics when the socket was bound before: two window systems listed
  together fail at `Spawn`.
- **Order matters among the plugins binding one socket,** and only there: a
  binding that wraps another is listed after it.
- **A binding that panics** is a composition error naming the socket, the
  plugin, the plugins bound before it and the panic's value:
  `kernel: plugin "platform/headless" binding platform.WindowsSocket panicked: the socket is already bound, by "host"`.
- **A socket nobody declares** does not panic: the binding is called with
  `declared` unset, and its answer dropped, so a plugin offering an
  implementation does not force its declarer into the game.
- **Composition errors panic** at `Spawn`: a nil binding, a binding of a
  socket taking any number of values, and a declared socket's binding
  answering nil.
- **The description shows the bindings in their order**: `bound by host,
  steamworkshop`.

### Attaching to a socket of any number

`AttachSocket[T](value)` adds a value to a socket declared with
`DeclareSocket`. Any plugin attaches values, the game's included:

```go
c.AttachSocket(capability.Func("world", "Lists the worlds...", world, capability.ReadOnly()))
```

- **A socket nobody declares drops the value**, so listing the declaring
  plugin is what turns it on: every mcp provider attaches its capabilities,
  and a game that does not list mcp still runs.
- **Composition errors panic**: a nil value, and an attachment to an
  exclusive socket.
- **The description shows the attachments by plugin**: `bound by render,
  canvas, game`.

## Tasks

A task is the only code that touches resources. `RegisterTask` runs its
constructor once; each handle it requests declares a lock, and the body
it returns closes over those handles.

A plain function whose parameters are handles registers without writing the
constructor: `RegisterTask0` … `RegisterTask8` declare each parameter.

```go
func heal(k *kernel.Kernel, amount int32, health kernel.Write[Health]) kernel.NoResult {
	h := health.Get()
	h.Points += amount
	health.Set(h)
	return kernel.NoResult{}
}

p.heal = c.RegisterTask1(heal)
```

A task that calls another directly with `Use` writes its constructor with
`RegisterTask`, since a parameter declared from its zero value cannot know
which task to use. Its handles are bound with the same `Declare` the
numbered forms call:

```go
p.healAll = c.RegisterTask(func(access *kernel.Access) kernel.TaskBody[int32, kernel.NoResult] {
	roster := kernel.Read[Roster]{}.Declare(access)
	heal := access.Use(p.heal)
	return func(k *kernel.Kernel, amount int32) kernel.NoResult {
		for range roster.Get().Count {
			heal(k, amount)
		}
		return kernel.NoResult{}
	}
})
```

```go
p.damage = c.RegisterTask(func(access *kernel.Access) kernel.TaskBody[int32, Damaged] {
	health := access.Write[Health]()
	return func(k *kernel.Kernel, amount int32) Damaged {
		h := health.Get()
		h.Points -= amount
		health.Set(h)
		return Damaged{Dead: h.Points <= 0}
	}
})
```

- `access.Read[T]()` returns a `Read[T]` with `Get`; `access.Write[T]()`
  returns a `Write[T]` with `Get` and `Set`. A write supersedes a read of the
  same resource.
- Jobs of a read-only task can run at once; a task that writes runs alone
  against whatever else locks the same resource.
- A task with no arg takes `kernel.NoArg`; one with no result answers
  `kernel.NoResult`.
- A body that panics is recovered and logged through `LogErr`. The job still
  finishes, with the zero result, so its dependents run.

### Calling a task inline

`access.Use(task)` folds the other task's locks into this one and returns a
direct call to its body. The call runs inside this task's job with the locks
already held: no scheduling, no allocation.

```go
p.hitTwice = c.RegisterTask(func(access *kernel.Access) kernel.TaskBody[int32, kernel.NoResult] {
	damage := access.Use(p.damage) // now also holds Write[Health]
	position := access.Read[Position]()
	return func(k *kernel.Kernel, amount int32) kernel.NoResult {
		_ = position.Get()
		damage(k, amount)
		damage(k, amount)
		return kernel.NoResult{}
	}
})
```

### Pinning to the main thread

Window and GPU calls that a platform allows on one thread only go in a
pinned task:

```go
p.draw = c.RegisterTask(func(access *kernel.Access) kernel.TaskBody[Frame, kernel.NoResult] {
	return func(k *kernel.Kernel, f Frame) kernel.NoResult { /* GPU calls */ return kernel.NoResult{} }
})
c.PinToMainThread(p.draw)
```

A pinned job waits for dependencies and locks like any other, and can feed
and be depended on. Only where it runs changes: on the main thread, when
`main` calls `TickMainThread`. A call through `Use` runs on its caller's
goroutine, pinned or not.

### Running in the background

Long work beside a game's frames, such as converting assets ahead of their
first draw, goes in a task run in the background, so the frames' jobs are
not queued behind it:

```go
p.convert = c.RegisterTask1(convert)
c.RunInBackground(p.convert)
```

A worker takes a background job only when no other job is ready, and the
background jobs in the order they became ready. A background job already
running is not stopped, so a job that becomes ready meanwhile may wait for
it to end. It waits for dependencies like any other, and asks for its locks
only once a worker takes it, so it holds none while it waits. It can feed
and be depended on. A pinned task cannot run in the background.

## Events and handlers

An event is any pointer-free type. A handler is subscribed in `Init`:

```go
type SubscriptionFunc[E any] func(k *Kernel, ex *Executor, in JobHandle, event E) (E, JobHandle)
```

- Handlers run one by one, synchronously, on the goroutine that called
  `Publish`. They hold no locks and get no resources; their work is to decide
  what to schedule.
- `in` is the previous handler's out dependency (zero for the first). A
  handler returns the event and its own out dependency: a job it scheduled,
  a `Join` of several, or `in` unchanged.
- A handler may change the event by returning a changed copy; the next
  handler receives that copy.
- `Publish` answers the last handler's event and out dependency, so the
  publisher can wait for everything the handlers started.

```go
_, done := k.Publish(Hit{Damage: 3})
```

An event nothing subscribes to is dropped.

### Ordering handlers

Handlers run in subscription order, which is plugin order. To change it,
keep the `Sub` that `Subscribe` returns and order two subscriptions of the
same event:

```go
p.simulate = c.Subscribe(p.onFrameSimulate)
p.render = c.Subscribe(p.onFrameRender)
c.OrderSubscriptions(p.simulate, p.render)
```

Any plugin holding both subscriptions may order them. A plugin that lets
others order around its handlers puts its `Sub`s in a resource. A cycle
panics at spawn.

## Scheduling with the Executor

An `Executor` is one publication's batch of work, handed to each of its
handlers. Nothing in it starts until the last handler returns.

```go
func (ex *Executor) Schedule[A, B any](task *Task[A, B], arg A, deps ...JobHandle) Job[B]
func (ex *Executor) ScheduleAfter[A, B any](task *Task[A, B], from Job[A], deps ...JobHandle) Job[B]
func (ex *Executor) Join(deps ...JobHandle) JobHandle
func (ex *Executor) Publish[E any](in JobHandle, event E) (E, JobHandle)
```

**Schedule** runs a task with an arg once `deps` have finished:

```go
moved := ex.Schedule(p.move, e.Delta, in)
```

**ScheduleAfter** runs a task with another job's result as its arg. The types
line up: a `Job[A]` can only feed a `Task[A, _]`. Every job fed by the same
`from` gets its own copy.

```go
hit := ex.Schedule(p.damage, e.Amount, in)        // Job[Damaged]
said := ex.ScheduleAfter(p.announce, hit)         // announce is *Task[Damaged, NoResult]
```

**Join** makes one dependency of several:

```go
a := ex.Schedule(p.hitTwice, 1, in)
b := ex.Schedule(p.damage, 2, in)
return e, ex.Join(a.Handle(), b.Handle())
```

**Publish** on the executor publishes a nested event into the same batch, so
its handlers' jobs can depend on and feed jobs already scheduled:

```go
c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, f Frame) (Frame, kernel.JobHandle) {
	_, presented := ex.Publish(in, Present{})
	return f, ex.Schedule(p.draw, f, presented).Handle()
})
```

Publishing on `k` from a handler instead starts a separate batch, which
cannot feed this one.

Notes:

- `Job[T].Handle()` turns a typed job into the `JobHandle` dependencies take.
- Jobs whose locks conflict run one at a time in no guaranteed order. Work
  that must happen in an order says so with a dependency.
- Scheduling only happens in a publication. A task or a plugin's `Start` that
  wants work done publishes an event.
- A task may publish; its handlers run inline in its job.

## The main thread

There is no `Run`. `main` spawns kernels and then lends the main thread to
pinned jobs until the application ends:

```go
func init() { runtime.LockOSThread() } // keep main on the main thread

func main() {
	s := kernel.NewSupervisor(nil)
	if _, err := s.Spawn(config, runtime.GOMAXPROCS(0), plugins...); err != nil {
		panic(err)
	}
	for s.WaitMainThread() {
		s.TickMainThread()
	}
}
```

- `TickMainThread` runs every pinned job pending so far and returns at once.
- `WaitMainThread` blocks until a pinned job may be pending, and answers
  false once `Terminate` has finished.
- **Kernels pace themselves.** Nothing in `main` drives frames: a plugin with
  a timer runs its own goroutine and publishes its kernel's frame event on
  each tick.
- Keep ticking until `Done`. A kernel quitting waits for its pinned jobs, so
  stopping early leaves `Quit`, `QuitKernel` and `Terminate` waiting for good.

## Several kernels

```go
gameID, _ := s.Spawn(gameConfig, runtime.GOMAXPROCS(0), gamePlugins...)
serverID, _ := s.Spawn(serverConfig, 1, serverPlugins...) // sequential
```

- **`workerCount`** is how many goroutines run the kernel's jobs.
  `runtime.GOMAXPROCS(0)` uses every CPU; `1` runs jobs one at a time, which
  suits a simulation that gets its parallelism from running many kernels.
- **Interop is publishing.** `s.GetKernel(id).Publish(event)` publishes into
  one kernel; `s.Broadcast(event)` into every live kernel in spawn order. The
  target's handlers run on the caller's goroutine and its jobs run in the
  target. There is no reply: a reply is another publish going back.
- **Quit stops one kernel; terminate ends the application.** Each is asked
  from inside a kernel or from the supervisor:

  | | One kernel | The application |
  |---|---|---|
  | From the kernel's own job or handler | `k.Quit()` | `k.Terminate()` |
  | From anywhere holding the supervisor | `s.QuitKernel(id)` | `s.Terminate()` |

  None of them waits, so a kernel's own job may call any of them. A quitting
  kernel's plugins stop, its remaining jobs finish, its plugins are
  destroyed, and the supervisor and its other kernels run on. Terminating
  quits every kernel, refuses further spawns, and closes `Done` once all are
  gone. Running out of kernels does not end the application: a game may quit
  its last kernel just to spawn the next.
- A `KernelID` is never reused, so an ID kept past its kernel names nothing:
  `GetKernel` answers nil for it. A `*Kernel` kept past its quit stays safe
  to call, and publishes nothing.
- A plugin that needs to spawn or quit other kernels, or to reach another
  kernel, is given the `*Supervisor` or the `KernelID` in its part of the
  config. One that only quits its own kernel or terminates needs neither.

```go
type NetConfig struct {
	Supervisor *kernel.Supervisor
	Server     kernel.KernelID
}

clientID, _ := s.Spawn(map[kernel.PluginName]any{
	"net": &NetConfig{Supervisor: s, Server: serverID},
}, runtime.GOMAXPROCS(0), &netPlugin{})

func (p *netPlugin) Init(c *kernel.Configurator, config any) error {
	p.config = kernel.PluginConfigOrDefault[NetConfig](config)
	// ...
}

// later, in a task:
p.config.Supervisor.GetKernel(p.config.Server).Publish(PlayerMoved{X: 1, Y: 2})
```

A `JobHandle` means something only in its own kernel; one carried in an event
into another kernel arrives meaningless.

## Waiting from outside

Code outside the kernel, such as a test or a tool, waits for a job with a
reusable `Signal`:

```go
game := s.GetKernel(gameID)
sig := kernel.NewSignal() // once; reuse it
_, done := game.Publish(Hit{Damage: 3})
game.Notify(sig, done) // signals once done finishes, or now if it has
<-sig.C()
```

Only outside code waits. A task or handler blocking on a `Signal` can
deadlock its kernel, and the main thread blocking on one can deadlock a
pinned job the work depends on.

## Describing a kernel

`k.Describe()` answers what a kernel is composed of: its plugins, resources,
sockets, tasks with the locks they hold, events with their handlers in the
order they run, and the contention between its tasks. Its `String` writes it
as text, for a test or a debug print:

```go
fmt.Print(s.GetKernel(gameID).Describe())
```

It is fixed from the first `Start` on, and reading it takes no lock. Types are
named by `kernel.TypeName`, `render.Frame`, and tasks and handlers by their
function, `input.processEvents`, or a closure's compiler name,
`ui.(*Plugin[...]).Init.func3`: one more reason to write a task's body as a
named function. It does not tell which tasks a handler schedules, which is
code. Its slices are the kernel's own; do not change them.

Its `Contention` tells which tasks can never run at the same time, one
writing a resource the other reads or writes: the resources ranked by how
many task pairs contend on them, each with the tasks writing it and how many
read it, the ten pairs sharing the most resources and how many more there
are, and `Contended`, false when no pair contends. Contention is how shared
state works, not a defect: read it to find what serialises.

## Errors and logging

There is one `LogHandler` per supervisor:

```go
type LogHandler interface {
	LogErr(source KernelID, err error)
	LogWarn(source KernelID, msg string, args ...any)
	LogDebug(source KernelID, msg string, args ...any)
}
```

`NewSupervisor(nil)` uses `StdLogger`: `LogErr` panics, `LogWarn` writes to
stderr and `LogDebug` to stdout, each line prefixed `[kernel N]`. Every error
is fatal under it, which suits development.

The kernel never judges an error; it forwards it and carries on. The
`LogHandler` decides what an error means. One that drops a failing kernel
instead of ending the process:

```go
type quitOnError struct {
	kernel.StdLogger
	supervisor *kernel.Supervisor
}

func (l *quitOnError) LogErr(source kernel.KernelID, err error) {
	l.StdLogger.LogWarn(source, "error", "err", err)
	l.supervisor.QuitKernel(source)
}

handler := &quitOnError{}
s := kernel.NewSupervisor(handler)
handler.supervisor = s
```

A task whose body panics is recovered, and the error logged for it wraps
`kernel.ErrTaskPanicked`, its message giving the task, the value it panicked
with and the stack. A handler tells it from an error a plugin logged with
`errors.Is`, as one that keeps running on errors but ends the process on a
panic does:

```go
type exitOnPanic struct {
	kernel.StdLogger
}

func (l *exitOnPanic) LogErr(source kernel.KernelID, err error) {
	if !errors.Is(err, kernel.ErrTaskPanicked) {
		l.StdLogger.LogWarn(source, "error", "err", err)
		return
	}
	l.StdLogger.LogErr(source, err) // panics, ending the process
}

s := kernel.NewSupervisor(&exitOnPanic{})
```

From inside a kernel, log through `k.Logger()`, which fills in the kernel's
ID. A value a plugin makes in `Init` that logs later, such as a resource of
its own, keeps `c.Logger()`, the same Logger. Args are slog-style key/value pairs:

```go
k.Logger().LogWarn("sprite missing", "id", spriteID)
```

For a condition that is true every frame, the `Once` forms log only the
first call under a key, until `ForgetLogOnce` clears it:

```go
log := k.Logger()
if !found {
	log.LogWarnOnce("sprite:missing", "sprite missing", "id", spriteID)
} else {
	log.ForgetLogOnce("sprite:missing")
}
```

Logging allocates (its `...any` args are boxed), so keep it off per-frame
paths except for the `Once` forms with constant keys.

## Rules

- **Pointer-free data.** Task args, task results and events contain no
  pointers, slices, maps, strings, interfaces, channels or funcs at any
  depth. Text and bulk data travel as an ID or hash, with the data itself in
  a resource. `RegisterTask` and `Subscribe` check this.
- **Composition errors panic.** Registering something invalid (a resource
  initialized twice, a non-pointer-free type, a nil body, a task of another
  kernel, an ordering cycle) or a bad `Spawn` argument panics, so the mistake
  surfaces at spawn. Runtime failures go to `LogErr`.
- **Alloc-free after spawn.** Publishing, scheduling and running jobs
  allocate nothing. Keep events small, since they are copied into and out of
  each handler. Spawn, quit, plugin lifecycle, `Describe` and logging
  are exempt.
- **Jobs always complete.** There is no failed job; a panicking body finishes
  with the zero result.
