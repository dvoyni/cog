# cog

Before any work, if there is an `AGENTS.local.md` beside this file, read and follow it. In a git worktree, where what git ignores is missing, look for it at the root of the main checkout, the first that `git worktree list` names.

The kernel, each plugin and each library has its own `AGENTS.md` for rules that hold only there: before working in one, read and follow it too.

## Layout

- The repository is one Go module, `github.com/dvoyni/cog`, its `go.mod` at the root, with no `go.work` committed. A build carries only the packages it imports, so a plugin needs no module to stay out of a game that does not use it. Our forks of gogpu, wgpu and goffi are `replace` lines there, each at a commit pushed to the fork; those of the Vorbis decoder, which upstream will not take, name themselves and are required as `dvoyni/oggvorbis` and `dvoyni/vorbis`. A `go.work` that git ignores, copied from `go.work.example`, builds from local checkouts of gogpu, wgpu and goffi in `../cog_locals`, the folder beside the main checkout, instead: a fork change reaches cog's other users once it is pushed and its line in `go.mod` moved to it, so a change that needs one is checked with `GOWORK=off` as well.
- A plugin lives under `plugins/`, each in a package of its own named for its path: render is `plugins/render`, `github.com/dvoyni/cog/plugins/render`.
- A library, code that is no plugin and that plugins import, lives under `libs/`, each in a package of its own, not among the plugins: the math library is `libs/m`, `github.com/dvoyni/cog/libs/m`.
- The kernel, which runs the plugins and is neither, stays at the repository's root, in `kernel/`.

## Plugins

- A plugin's constructor takes no parameters: `NewPlugin()`. What it can be configured with is a plain `Config` struct of values in its package, given as a pointer, its part of the kernel's config, as `kernel/AGENTS.md` says. No functional options. (kernel/docs/design.md, *Plugins*)
- A plugin is never a resource: no one may reach its lifecycle methods. What it offers others is an interface it implements, bound with `configurator.BindSocket[I](p)` to the socket the plugin that needs it declares; such small interfaces live in the declaring plugin package's `sockets.go`, beside nothing else; its resources are in `resources.go`. (kernel/docs/design.md, *Plugins*)
- The tasks a plugin offers others to schedule are the fields of one `Tasks` resource in its package, the first type in its `resources.go`: `platform.Tasks{ProcessEvents}`, read with `configurator.Resource[platform.Tasks]()`.
- A resource is never kept outside the function that reached it: not in a plugin's field, another resource or a closure. A plugin that needs what a resource offers between calls makes its own values from it in `Init`, as gfx makes its stopwatches from `metronome.Clock`, and keeps those, never the resource.
- A task's body is a named function over its handles wherever it can be, registered as `RegisterTask2(processEvents)`; state it keeps between runs is a resource, private when no one else may lock it, not a variable its closure captures. A body that must hand something to code outside the kernel stays a closure: rendertest's harness hands its test the window its open task opened.
- The body of every task a plugin registers is in the plugin package's `tasks.go`, whether its `Tasks` resource holds it or the plugin schedules it alone, not in the file of the type it works on or beside `Init`: mux's `step`, the body of `Tasks.Step`, is in `tasks.go`, not `timeline.go`, and render's `writeLoads` and `endFrame` are in `tasks.go`, not `plugin.go`.
- A task reaches a resource through `kernel.Read[T]` and `kernel.Write[T]`; one thing is done one way. A custom `kernel.Parameter` type is for the rare case it improves much, as ecs's queries do.
- A count or size a plugin's behaviour is tuned by is a field of its `Config`, its zero value meaning a stated default, not a constant left for a later measurement to set: render's pools free what goes unused for `Config.TemporaryIdleFrames` frames, zero meaning 10.
- A behaviour a plugin applies by default that a game may not want can be turned off by a bool of its `Config`, named for what `true` gives, so that its zero value is the default: ui places elements on whole pixels unless `Config.FloatingPointPosition` is set.
- A package's handle types are collected in one file, `handles.go`, beside the base type they embed, not each in a file named after it; a package naming handles of another by public aliases collects the aliases there too: render's `Texture` alias is in `plugins/render/handles.go`, and `handle.Texture` beside `handle` in `plugins/render/internal/handle/handles.go`, as gfx's are in `plugins/gfx/handles.go`.
- A plugin's `plugin.go` holds the plugin alone, its type, `Config` and lifecycle methods: the event handlers it subscribes in `Init`, named functions such as render's `recordFrame` and `deliverCapture`, are in `tasks.go` beside the task bodies they schedule, not after `Destroy`.
- A resource type, and the writing side `resources.go` pairs with it, is a private type in a file named after it, and `resources.go` names it with a public alias beside the other resources: `type Timeline[M any, D comparable] = timeline[M, D]`, its methods in `timeline.go`, not `Timeline` declared with its methods in `resources.go` and `timelineSide` in `timeline.go`.
- A plugin's own type implements `kernel.Plugin` alone, and holds the state its sockets share. Each socket it binds is implemented by a private type of its own, in its own file, which keeps its methods and a back reference to the plugin, bound in `Init`, so no one holding the plugin reaches a socket's methods: gogpu binds `instance{plugin: p}` (`instance.go`), `windowSystem{plugin: p}` (`windowsystem.go`) and `inputSource{plugin: p}` (`inputsource.go`), not `BindSocket[I](p)`. It narrows "What it offers others is an interface it implements".
- A filesystem, or any other layer a plugin's socket takes, is an adapter, not a plugin: a constructor in a subpackage of the declaring plugin that the application's own plugin calls and binds, so an application mixes them freely. `platform/filesystems.NewDiskWriteFS(directory)` is bound beside an `embed.FS` read mount by the game's plugin, not a `disk` plugin binding every layer from its `Config`. One that brings dependencies of its own is a package beside the plugins, not a subpackage of the declaring one: `plugins/storefrontsteam`, with purego and Steam's libraries.

## Upstream forks

- A change in a forked upstream repository (gogpu, naga, wgpu and the rest in `../cog_locals`) follows that upstream's own `CONTRIBUTING.md`, read on the upstream's `main` before each PR is opened or pushed to, since each upstream sets its own rules and changes them, whether the PR edits `CHANGELOG.md` included: wgpu's maintainer writes the `[Unreleased]` entry when merging, so a wgpu PR leaves `CHANGELOG.md` as it is and gives the user-visible summary in its description. Where the file says nothing of the changelog, a change to the public API adds an entry under `[Unreleased]`, in the form the file already uses, and a bug fix or an improvement that leaves the public API as it is adds none; its PR describes it.
- A fork change built on its own branch elsewhere, such as a scratchpad worktree, is also brought onto the local `../cog_locals/<fork>` checkout, uncommitted, before it is handed over: the owner reads its diffs there before /complete. /complete stashes that copy before merging the branch into the fork's main.
- Under an umbrella, the next child taken is the first open, unblocked ticket of cog's own (gfx, platform, a plugin) before any upstream fork's: a fork ticket is taken only when none of ours is unblocked, so a fork change that unblocks one of ours is followed by ours.

## APIs

- A rule of an API that its user could trip over is documented on the calls it governs and in the design, not only decided: a render material changed by one task while another records draws of it may not show in those draws, written on the material's setters and in render's design.
- A layout property that works along an axis is set for each screen axis, by an X and a Y call, not in terms of the parent's direction or as one call covering both: ui's `StretchX`, `ShrinkY`, `AlignX` and `ChildrenAlignmentY`, not a `Grow` along the parent's direction and a `Stretch` across it, or one `Align`.
- A layout property acts alike on every kind of content, not differently kind by kind: ui's padding insets an image as it insets a label's text.

## Design

- Before a design accepts that something cannot work, it looks at how v1 in `_legacy` achieved the same thing: v1 drew the frame being captured offscreen and then onto the window, so its screenshots worked on DX12, where copying the back buffer does not.
