# kernel

`github.com/dvoyni/cog/kernel` is Cog's plugin microkernel. It depends on
nothing but the standard library.

## Features

- **Job scheduler.** Each kernel runs its jobs on its own pool of workers,
  sized at spawn: `runtime.GOMAXPROCS(0)` to use every CPU, or 1 for a
  sequential kernel. Idle workers park until a job is ready. Tasks pinned to
  the main thread run there, for window and GPU calls, and a worker takes a
  job of a task run in the background only when no other job is ready, for
  long work beside a game's frames. A job always
  completes: a panicking body is recovered, logged wrapping
  `ErrTaskPanicked`, and finishes with the zero result.
- **Job ordering.** A job waits on any other job through `JobHandle`
  dependencies, takes another job's result as its arg (`ScheduleAfter`, typed
  so only a matching job can feed it), and several jobs combine into one
  dependency with `Join`. Each event handler receives the previous handler's
  out dependency and returns its own, and `OrderSubscriptions` fixes the
  order handlers run in.
- **Resource lock management.** A task declares its locks by requesting
  resource handles (`Read[T]`, `Write[T]`) once, at registration, so the
  locks and the code that uses them cannot drift apart. A job starts only
  once all its locks are free and holds them for its whole run. Readers of a
  resource run together; a writer runs alone against anything else that
  locks it. A waiting writer reserves what it writes, so
  readers cannot starve it. `Use` calls another task inline with its locks
  already held.
- **Zero allocations on the hot path.** Once a kernel is spawned, publishing
  an event, scheduling jobs and running them allocate nothing, which the
  tests assert. Task args, results and events are pointer-free, so the GC
  never scans work in flight.
- **Description.** `Kernel.Describe` tells a kernel's composition: its
  plugins, resources, sockets, tasks with their lock sets, events with
  their handlers in order, and which tasks contend, as a value and as text.

## Shape

- A **Supervisor** runs one or more **Kernels** in one application. Kernels
  share nothing, and reach each other only by publishing events.
- A kernel **quits** alone, the supervisor and its other kernels running on,
  or **terminates** the application, quitting every kernel: from inside, with
  `Kernel.Quit` and `Kernel.Terminate`; from the supervisor, with
  `QuitKernel(id)` and `Terminate`. None waits, so a kernel's own job may
  call any of them.
- **Plugins** register **resources**, **tasks** and **event handlers** against
  a kernel, and are started and stopped with it. Each has a `Name`, and the
  kernel's config is a `map[PluginName]any` of which each plugin gets only
  its own part.
- **Config arguments** set a plugin's config value from the command line,
  with no change to the game: `--config host/LinuxWindowSystem=wayland`,
  given once per value, for every kernel that has the plugin. Every game
  takes them: the kernel registers the `config` flag on `flag.CommandLine`,
  so a game that defines a `config` flag of its own panics at start.
- **Sockets** bind plugins to each other: a plugin declares the socket of an
  implementation it needs, and the plugins implementing it bind to it with
  `BindSocket`, each binding of an exclusive socket handed the one before
  in plugin order, the common one made by `kernel.Fill`; or attach values to
  a socket of any number with `AttachSocket`. A socket is no resource, so no
  task reaches an implementation but through the declaring plugin's
  resources.
- A **task** is the only code that touches resources. Its constructor
  requests resource handles, and those requests are its locks.
- Handlers schedule **jobs** (runs of tasks) when an event is published.

See [docs/README.md](docs/README.md) for the guide with examples, and
[docs/design.md](docs/design.md) for the design and why it is this way.
