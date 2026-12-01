# Contributing to Cog

Thank you for helping. Please follow the [code of conduct](CODE_OF_CONDUCT.md).

## Before you start

- **A bug:** open an [issue](https://github.com/dvoyni/cog/issues) saying what
  you did, what happened and what should have, with your system and Go version.
- **A small fix:** send a pull request.
- **A feature or an API change:** open an issue first, so its design is agreed
  before you build it.

## Set up

Cog needs Go 1.27 or later, and its submodules:

```bash
git clone --recurse-submodules https://github.com/dvoyni/cog
```

The submodules are fetched over SSH. With no SSH key on GitHub, fetch them over
HTTPS:

```bash
git -c url."https://github.com/".insteadOf=git@github.com: clone --recurse-submodules https://github.com/dvoyni/cog
```

## Find your way

- [CONTEXT-MAP.md](CONTEXT-MAP.md) lists the parts and how they relate. Each
  part's `CONTEXT.md` defines its terms; use them in names and docs.
- A plugin's `docs/README.md` is its guide, and `docs/design.md` says why it is
  as it is.
- [AGENTS.md](AGENTS.md) and [the shared rules](submodules/rules) are the coding
  rules, for people and AI agents alike. A part's own `AGENTS.md` adds to them.

## Make a change

- Keep it to one thing, formatted with `gofmt`.
- Test it. A bug's test fails without the fix.
- Keep a steady frame free of allocations where the part's `AGENTS.md` asks it.
- Update the docs the change makes wrong.
- Changes to gogpu, wgpu or goffi go to their own repositories.

Before you push:

```bash
go vet ./...
go test ./...
```

`go test -short ./...` skips the slow tests while you work. On Linux, without a
display the window and pixel tests skip too: run them with `xvfb-run -a`. A
change to concurrent code also runs under `go test -race`.

## Send it

- Open a pull request against `main`, saying what changed, why, and how you
  checked it, and naming its issue.
- A commit message is one short lowercase line saying what changed.
- CI runs the tests once a change is on `main`, not on the pull request, so run
  them yourself.

Your contribution is licensed under Cog's [MIT licence](LICENSE).
