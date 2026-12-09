# Cog Engine

[![test](https://github.com/dvoyni/cog/actions/workflows/test.yml/badge.svg?branch=main)](https://github.com/dvoyni/cog/actions/workflows/test.yml)
[![codecov](https://codecov.io/gh/dvoyni/cog/branch/main/graph/badge.svg)](https://codecov.io/gh/dvoyni/cog)
[![Latest release](https://img.shields.io/github/v/release/dvoyni/cog?sort=semver)](https://github.com/dvoyni/cog/releases)
[![Go Reference](https://pkg.go.dev/badge/github.com/dvoyni/cog.svg)](https://pkg.go.dev/github.com/dvoyni/cog)
[![Go version](https://img.shields.io/github/go-mod/go-version/dvoyni/cog)](go.mod)
[![Platforms](https://img.shields.io/badge/platforms-windows%20%7C%20macos%20%7C%20linux%20%7C%20android-blue)](plugins/host/README.md)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Cog is a Go engine for games, apps and backends, built for performance from
the ground up. One core runs a game client, its dedicated server, or a plain
service: you pick the plugins, and Cog runs them.

## Why Cog

- **Highly concurrent.** Work runs as jobs on a pool of workers that keeps
  every core busy, and jobs wait on each other only through the dependencies
  you declare. Nothing is serialized by default.
- **Automatic resource locking.** A task declares the state it reads and
  writes once, at registration, and the scheduler does the rest: readers run
  side by side, a writer runs alone, and no job ever touches state it didn't
  lock. No mutexes in your code and no data races.
- **Alloc-free on the hot path.** Once running, publishing events,
  scheduling jobs and running them allocate nothing, and the tests check it.
  Data in flight is pointer-free, so the garbage collector has nothing to
  scan and frames stay smooth.
- **Modular.** Everything is a plugin: the ECS, pacing and your own game code
  alike, and a renderer or a network layer plugs in the same way. A server
  spawns only the plugins it needs.
- **Extensible.** Plugins meet through resources and events, never through
  each other. Swap a backend by installing a different implementation of the
  same interface.
- **Deterministic when you need it.** Fixed-step simulation, replaceable time
  and a manual clock make tests and replays reproducible.
- **Performance oriented throughout.** A cache-friendly entity component
  system, pinned main-thread work for windows and GPUs, and benchmarks that
  guard the numbers.

Cog is written in Go 1.27, and its core depends only on the standard library.
Some plugins bring dependencies of their own, such as a graphics backend, and
only an application that uses them pulls them in.

## Ready for AI-era development

- **Your agent knows Cog.** What it needs is in the repository beside the
  code: rules in `AGENT-RULES.md`, each part's terms in `CONTEXT.md`, guides
  with examples, and designs that say why.
- **It checks its own work.** Tests run in a real kernel with no window or
  GPU, and a drawn frame can be captured as a picture or inspected as data.
- **Fast compilation, fast iterations.** Go rebuilds what changed in
  seconds, and on the desktop Cog needs no C compiler, so each round of edit,
  build and test an agent makes stays short.
- **Worktrees without overhead.** A fresh checkout has nothing to generate or
  download: the files plugins ship beside a game are plain files in the
  repository, and Go's build and module caches are shared between checkouts.
  Agents work side by side, each in a worktree of its own, from the first
  build on.
- **An MCP server out of the box.** List the [mcp](plugins/mcp/README.md)
  plugin, and an agent attaches to the running game over the Model Context
  Protocol, to look at it and drive it natively.

## Hello, world

Install [Go](https://go.dev/doc/install) 1.27 or later, and start a project:

```bash
mkdir hello
cd hello
go mod init hello
```

Save this as `main.go`:

```go
package main

import (
	"log"
	"runtime"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// hello is the application's own plugin.
type hello struct{}

func (*hello) Name() kernel.PluginName { return "hello" }

func (*hello) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, canvas.PluginName}
}

func (*hello) Init(configurator *kernel.Configurator, _ any) error {
	// Each frame, draw once canvas is ready for it.
	draw := configurator.RegisterTask1(draw)
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(draw, kernel.NoArg{}, event.Ready).Handle())
	})
	// Read the window's events each frame: closing the window, which platform
	// does unless a handler cancels the request, ends the application.
	tasks, _ := configurator.Resource[platform.Tasks]()
	processEvents := tasks.ProcessEvents
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat gfx.RenderEvent) (gfx.RenderEvent, kernel.JobHandle) {
		return beat, ex.Join(in, ex.Schedule(processEvents, kernel.NoArg{}).Handle())
	})
	return nil
}

func (*hello) Start(*kernel.Kernel) error { return nil }
func (*hello) Stop(*kernel.Kernel) error  { return nil }
func (*hello) Destroy() error             { return nil }

// draw is a task: taking the command list says what it locks.
func draw(k *kernel.Kernel, _ kernel.NoArg, list canvas.CommandList) kernel.NoResult {
	list.DrawText(canvas.Text{String: "Hello, world!", Size: 64, Pivot: canvas.PivotCenter})
	return kernel.NoResult{}
}

func init() { runtime.LockOSThread() } // windows live on the main thread

func main() {
	supervisor := kernel.NewSupervisor(nil)
	config := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{Tracks: []metronome.Track{
			metronome.NewTrack[gfx.RenderEvent]("render", metronome.Variable()),
		}},
		host.PluginName: &host.Config{
			MainWindow: platform.WindowEntry{Title: "Hello", Size: platform.Size{Width: 800, Height: 450}},
		},
	}
	if _, err := supervisor.Spawn(config, runtime.GOMAXPROCS(0),
		platform.NewPlugin(), metronome.NewPlugin(), input.NewPlugin(), gfx.NewPlugin(),
		host.NewPlugin(), wgpunative.NewPlugin(), render.NewPlugin(), canvas.NewPlugin(),
		&hello{},
	); err != nil {
		log.Fatal(err)
	}
	for supervisor.WaitMainThread() {
		supervisor.TickMainThread()
	}
}
```

Add Cog and run it:

```bash
go get github.com/dvoyni/cog@latest
go mod tidy
go run .
```

A window opens and says hello. Each frame is an event: `hello` subscribes to it
and schedules `draw`, a task that takes canvas's command list and so is run
with the locks it needs.

## What's next

**Start with your agent.** Open your project in it and ask for what you want to
build. Cog's docs come with the module, so put this in the project's
`AGENTS.md` first:

```
This project is built on Cog. Its docs are in its module's directory, which
`go list -m -f "{{.Dir}}" github.com/dvoyni/cog` prints. Before any work, read
there CONTEXT-MAP.md, kernel/docs/README.md, and the README.md of each plugin
you use, plugins/<plugin>/README.md, with the guide and design it links to.
```

**Or read on yourself.** Start with the [kernel guide](kernel/docs/README.md):
plugins, resources, tasks, events and jobs. Then take the plugins you need:

| Plugin | What it gives you | Read |
|---|---|---|
| metronome | Fixed-step and variable pacing | [overview](plugins/metronome/README.md), [guide](plugins/metronome/docs/README.md) |
| ecs | Entities, components and systems | [overview](plugins/ecs/README.md), [guide](plugins/ecs/docs/README.md) |
| mux | A game's true state, and what is shown catching up with it | [overview](plugins/mux/README.md), [guide](plugins/mux/docs/README.md) |
| platform | Windows and filesystems | [overview](plugins/platform/README.md), [guide](plugins/platform/docs/README.md) |
| input | Keyboard, mouse and gamepads | [overview](plugins/input/README.md), [guide](plugins/input/docs/README.md) |
| gamepad | The machine's gamepads, for input | [overview](plugins/gamepad/README.md) |
| gfx | The GPU, as a thin mirror of wgpu | [overview](plugins/gfx/README.md), [guide](plugins/gfx/docs/README.md) |
| host | Windows, keyboard and mouse on the desktop, in Go against each system's own API, with nothing shipped | [overview](plugins/host/README.md), [guide](plugins/host/docs/README.md) |
| wgpunative | The real GPU on the desktop over wgpu-native, beside host, and shipping a desktop game | [overview](plugins/wgpunative/README.md), [guide](plugins/wgpunative/docs/README.md) |
| render | Meshes, materials and passes | [overview](plugins/render/README.md), [guide](plugins/render/docs/README.md) |
| canvas | 2D: sprites, shapes, text and meshes | [overview](plugins/canvas/README.md), [guide](plugins/canvas/docs/README.md) |
| ui | A game's interface | [overview](plugins/ui/README.md), [guide](plugins/ui/docs/README.md) |
| sfx | Sound: clips, voices, buses and a listener | [overview](plugins/sfx/README.md), [guide](plugins/sfx/docs/README.md) |
| otosound | Sound on desktop, for sfx | [overview](plugins/otosound/README.md) |
| storefront | Achievements, stats and the player | [overview](plugins/storefront/README.md) |
| steamworkshop | Steam, for storefront | [overview](plugins/steamworkshop/README.md) |
| mcp | An agent attached to the running game | [overview](plugins/mcp/README.md) |

[CONTEXT-MAP.md](CONTEXT-MAP.md) shows how they relate.

## Utilities

Commands that ship with Cog, for a game built on it:

| Utility | What it does | Read |
|---|---|---|
| cogship | Builds a game to ship: its executable with every plugin's files beside it, a Windows one holding its icon and version, a macOS `.app` or an Android APK | [readme](libs/plugin/cmd/cogship/README.md) |

[CONTRIBUTING.md](CONTRIBUTING.md) shows how to help, and Cog is under the
[MIT licence](LICENSE).
