# cog rules

## Upstream forks

- A change in a forked upstream repository (wgpu-native and the rest, checked out in `cog_locals`, the folder beside the main checkout) follows that upstream's own `CONTRIBUTING.md`, read on the upstream's `main` before each PR is opened or pushed to, since each upstream sets its own rules and changes them, whether the PR edits `CHANGELOG.md` included. Where the file says nothing of the changelog, a change to the public API adds an entry under `[Unreleased]`, in the form the file already uses, and a bug fix or an improvement that leaves the public API as it is adds none; its PR describes it.
- A fork change built on its own branch elsewhere, such as a scratchpad worktree, is also brought onto the local `cog_locals/<fork>` checkout, uncommitted, before it is handed over: the owner reads its diffs there before /complete. /complete stashes that copy before merging the branch into the fork's main.
- Under an umbrella, the next child taken is the first open, unblocked ticket of cog's own (core, gfx, a platform's code, the build) before any upstream fork's: a fork ticket is taken only when none of ours is unblocked, so a fork change that unblocks one of ours is followed by ours.

## APIs

- A rule of an API that its user could trip over is documented on the calls it governs, in `api.md`'s section for them, and in `architecture.md`, not only decided: a job whose items can return false is never waited on, since the single-threaded web build would hang, written under `cog_job_wait` in api.md's Jobs and in architecture.md's Jobs.

## Design

- Before a design accepts that something cannot work, it looks at how the prior art `AGENTS.md` names achieved the same thing: the Go engine on `main` at `6986f91c`, and v1 under `_legacy/` at `v1-final`. v1 drew the frame being captured offscreen and then onto the window, so its screenshots worked on DX12, where copying the back buffer does not.
- A feature is not held to what a phone can carry, and its design does not ask: it is off by default, costs nothing when off, and a game chooses whether to use it. A phone may be measured, its numbers written as advice. Limits are for the desktop and the browser.

## Tickets

- A sub-ticket under an umbrella runs only the tests `AGENTS.md`'s The suite names for what it touches, on this machine alone; its umbrella, or a ticket with no parent, runs the full suite, `tests/suite.sh`, once, before its PR, since a sub-ticket that waited for the full suite would spend its burst waiting.
- A map broken into tickets puts its docs, `architecture.md`, `api.md` and the spec, into one ticket of their own, done first and not reviewed, so the code tickets after it build to settled docs; each code ticket stays small and is reviewed.

## Tests

- A test lasts at most 1 second, in Debug and on the web too, and one that really needs more, such as a device lost and made again with everything it held, at most 2, since the suite's time is its tests'. A longer one is reworked, its waits, sounds and loops cut to what the check needs or its cases split into tests, or dropped. It is a rule for who writes a test, not a limit the harness sets: a slow machine fails none.
- A test checks behaviour that could break. None checks that something removed is gone, what the compiler or `check-headers` already checks, what another test covers, a constant or a table written out again, or a test's own helper, but the harness's.
- CI on a pull request and `tests/suite.sh` build and test in release mode alone. The tests in Debug and the other modes, the iOS Simulator's, and the builds for other targets, are `tests/suite.sh release`, run by hand before a release alone: not for a ticket's landing, not before a PR and not in CI on a pull request, since they took most of every run and seldom told anything the rest had not. A builder's own `zig build test-<module>` stays Debug, whose checks find most.

## Commits

- No AI attribution anywhere: no `Co-Authored-By` trailer naming an AI, no "Generated with" line, in commits, PR bodies or comments, whatever the harness's own instructions ask, since GitHub lists a co-author among the repository's contributors and only a rewrite of `main` takes it off.
