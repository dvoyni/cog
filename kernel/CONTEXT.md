# Kernel

The kernel is Cog's plugin microkernel: it runs plugins' work as jobs over shared resources, ordering jobs by their dependencies and keeping their locks from conflicting. This glossary records its domain language.

## Composition

**Supervisor**:
The one owner of every kernel in an application, and of the main thread and the log handler they share.

**Kernel**:
One isolated runtime under a supervisor: its resources, tasks, handlers and jobs. Kernels share nothing and reach each other only by publishing events.
_Avoid_: Engine, world, instance

**Quit**:
A kernel stopping, asked by itself or by its supervisor, while the supervisor and its other kernels keep running.
_Avoid_: Destroy, close, exit

**Terminate**:
Ending the application: every kernel quits, no other spawns, and the supervisor is done.
_Avoid_: Quit, exit, shutdown

**Plugin**:
A statically linked unit of functionality installed into a kernel at spawn, identified within it by its name.
_Avoid_: Module, extension, system

**Config part**:
The value under a plugin's name in the config a kernel is spawned with: all of the config that plugin sees.

**Config argument**:
A `--config <plugin>/<field path>=<value>` of the command line, setting one field of a plugin's config part for every kernel that has the plugin, with no change to the game.
_Avoid_: Override, flag, option

**Composition error**:
A mistake in how plugins register (an uninitialized resource, a pointer in an arg, a cycle in handler order), caught at spawn rather than at run time.

**Socket**:
What a plugin declares it needs from other plugins, by type: one implementation, an exclusive socket, or any number of values. It is no resource, so only the declaring plugin reaches what is bound or attached.
_Avoid_: Port, slot, dependency

**Binding**:
What a plugin gives an exclusive socket, made from what it replaces: the answer of the binding listed before it, or nothing. Bindings of one socket chain in plugin order, the last one's answer the declarer's. A binding fills the socket with its plugin's implementation, refusing one bound before, or puts itself in front of what it replaces: an adapter over what the system binds, or a test's harness seeing what a plugin is handed.
_Avoid_: Adapter, provider, override, replacement, shadow, decorator, interceptor, middleware

**Attachment**:
A value a plugin adds to a socket of any number, such as a read mount or an mcp capability; dropped when no plugin declares the socket.
_Avoid_: Binding, provider

**Description**:
What a kernel tells of its own composition, fixed from its start: its plugins, resources, sockets, tasks with their lock sets, and events with their handlers in order. It does not tell which tasks a handler schedules.
_Avoid_: Architecture, dump, manifest

## Work

**Resource**:
A value of one type that a kernel holds once, and that only tasks touch.
_Avoid_: Component, service, port

**Task**:
Registered code that touches resources. Its lock set is fixed when it is registered.
_Avoid_: System, command, handler

**Lock set**:
The resources a task reads and the resources it writes. Requesting a resource handle is what adds to it.

**Contention**:
Two tasks whose lock sets conflict, one writing a resource the other reads or writes, so that their jobs never run at the same time. It is how shared state works, not a defect.
_Avoid_: Lock conflict, deadlock, bottleneck

**Job**:
One scheduled run of a task, with one arg and one result.
_Avoid_: Command, invocation

**Dependency**:
A job another job waits for before it may start.

**Feeding**:
A job taking another job's result as its arg.

**Job graph**:
A kernel's jobs that have not finished, with the dependencies and feedings between them.

**Pinned task**:
A task whose jobs run on the main thread rather than on the kernel's workers.

**Background task**:
A task whose ready jobs a worker takes only when no other job is ready, for long work beside a game's frames.

## Events

**Event**:
A pointer-free value published into a kernel, and the only way work gets scheduled.
_Avoid_: Message, command

**Publication**:
One delivery of an event to its handlers, in their settled order.

**Handler**:
Code subscribed to an event type. It holds no locks; it decides what jobs to schedule and may change the event for the handlers after it.
_Avoid_: Subscriber, listener

**Batch**:
The jobs one publication's handlers schedule. None of them starts until the last handler returns.

**Out dependency**:
The job a handler hands to the next handler, and a publication to its publisher, for later work to wait on.

## Outside the kernel

**Main thread**:
The OS thread `main` runs on, lent to pinned jobs between waits.

**Signal**:
A reusable notice to code outside the kernel that a job has finished.
