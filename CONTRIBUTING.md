# Contributing to Cog

Thank you for helping. Please follow the [code of conduct](CODE_OF_CONDUCT.md).

## Before you start

- **A bug:** open an [issue](https://github.com/dvoyni/cog/issues) saying what
  you did, what happened and what should have, with your system and Go version.
- **A small fix:** send a pull request.
- **A feature or an API change:** open an issue first, so its design is agreed
  before you build it.

## Set up

Cog needs Go 1.27 or later:

```bash
git clone https://github.com/dvoyni/cog
```

It builds on forks of gogpu, wgpu, naga and goffi, which Go downloads. To build
from your own checkout of one, clone it into `../cog_locals` and copy
[go.work.example](go.work.example) to `go.work`, which git ignores.

## Find your way

- [CONTEXT-MAP.md](CONTEXT-MAP.md) lists the parts and how they relate. Each
  part's `CONTEXT.md` defines its terms; use them in names and docs.
- A plugin's `docs/README.md` is its guide, and `docs/design.md` says why it is
  as it is.
- [AGENT-RULES.md](AGENT-RULES.md) and [the shared rules](https://github.com/dvoyni/rules) are the coding
  rules, for people and AI agents alike. A part's own `AGENT-RULES.md` adds to them.
  To have your agent follow the shared ones, clone them into `../rules` and write
  `Before any work, read and follow ../rules/AGENTS.md.` in an `AGENTS.local.md`
  at the root, which git ignores.

## Make a change

- Keep it to one thing, formatted with `gofmt`.
- Test it. A bug's test fails without the fix.
- Keep a steady frame free of allocations where the part's `AGENT-RULES.md` asks it.
- Update the docs the change makes wrong.
- Changes to gogpu, wgpu, naga or goffi go to their own repositories, and reach
  Cog when its `go.mod` names their new commit.

Before you push:

```bash
go vet ./...
go test ./...
```

`go test -short ./...` skips the slow tests while you work. On Linux, without a
display the window and pixel tests skip too: run them with `xvfb-run -a`, with
Mesa's lavapipe (`mesa-vulkan-drivers`) where there is no GPU. A change to
platformnative or wgpunative also runs their tests on X11 under openbox, and on
Wayland under weston's headless backend and headless Mutter, as the window
system steps of [test.yml](.github/workflows/test.yml) do. A change to
concurrent code also runs under `go test -race`. With a `go.work`, run
them with `GOWORK=off` too: that is what CI builds. The nested `redist` module,
which `./...` leaves out, runs its own from `redist/`, and its library packages
once more with `-tags nolibraries`.

## Send it

- Open a pull request against `main`, saying what changed, why, and how you
  checked it, and naming its issue.
- A commit message is one short lowercase line saying what changed.
- CI runs the tests on Windows, Ubuntu and macOS once a change is on `main`,
  not on the pull request, and builds everything with `CGO_ENABLED=0` and `1`,
  linking the tests without cgo on Ubuntu and macOS too, so run them yourself.

Your contribution is licensed under Cog's [MIT licence](LICENSE).
