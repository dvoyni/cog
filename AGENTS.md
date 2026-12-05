# cog

Before any work, if there is an `AGENTS.local.md` beside this file, read and follow it. In a git worktree, where what git ignores is missing, look for it at the root of the main checkout, the first that `git worktree list` names.

Read and follow `AGENT-RULES.md`, beside this file: this folder's rules.

The kernel, each plugin and each library has its own `AGENTS.md`, saying what it is, and an `AGENT-RULES.md` beside it for the rules that hold only there: before working in one, read and follow both.

## Layout

- The repository is one Go module, `github.com/dvoyni/cog`, its `go.mod` at the root, with no `go.work` committed. A build carries only the packages it imports, so a plugin needs no module to stay out of a game that does not use it. Our forks name themselves in their own `go.mod` and are required at commits pushed to them, with no `replace`, so a project that requires cog writes nothing for them: `dvoyni/gogpu`, `dvoyni/wgpu`, `dvoyni/naga` and `dvoyni/goffi`, until upstream has what cog needs of them, and `dvoyni/oggvorbis`, which upstream will not take. A branch for a PR to an upstream keeps the upstream's module path and imports. A `go.work` that git ignores, copied from `go.work.example`, builds from local checkouts of gogpu, wgpu, naga and goffi in `../cog_locals`, the folder beside the main checkout, instead: a fork change reaches cog's other users once it is pushed and the version `go.mod` requires moved to it, so a change that needs one is checked with `GOWORK=off` as well.
- The one exception is the nested module `github.com/dvoyni/cog/redist`, in `redist/`: the native libraries the desktop plugins load, gzipped in plain git and embedded per system, a package per library, with the loader that finds them, so that only a game using those plugins downloads them. cog's `go.mod` requires it at a tagged version, `redist/vX.Y.Z`, and a change to it is released by pushing a new tag and moving the require to it. Until the first tag, `redist/v0.1.0`, is pushed, cog's `go.mod` carries `replace github.com/dvoyni/cog/redist => ./redist` beside the require, so the tree builds before anything is published: the release step that pushes that tag removes the replace in the same change. Its tests run from `redist/`, which the root's `./...` leaves out.
- A plugin lives under `plugins/`, each in a package of its own named for its path: render is `plugins/render`, `github.com/dvoyni/cog/plugins/render`.
- A library, code that is no plugin and that plugins import, lives under `libs/`, each in a package of its own, not among the plugins: the math library is `libs/m`, `github.com/dvoyni/cog/libs/m`.
- The kernel, which runs the plugins and is neither, stays at the repository's root, in `kernel/`.
