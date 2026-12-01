# ui rules

This module binds [libs/ui](../../libs/ui/AGENTS.md), the engine, to cog: read its rules too before changing what an element or an interaction does, which is built there. Here are the kernel wiring, the cameras, the built-in visuals over canvas and the translation of input. (design, *Modules*)

## Code

- Nothing an update and a frame of a steady screen do allocates once warm, nor while the pointer moves, a drag, a glide or a coast goes on, focus moves, a field is edited or a caret blinks. What may allocate is outside the gate by nature: typing, a first use, a text canvas has not laid out, a report's first time and an inspection. `allocationgate_test.go` checks it over uitest's `Step`, and a new constructor, visual or call on a tree joins `declareGateScreen`, and a new thing the player does the updates of the gate it belongs to, with a count that shows it happened.
- A change to the speed of an update or a frame is compared with `go test -run '^$' -bench . -count 10 -cpu 1 > new.txt` in `plugins/ui` and `benchstat docs/benchmarks-baseline.txt new.txt`. With more than one processor the same binary measures twice as slow once it has run for some seconds, on Windows at least, whatever the change. (design, *Testing Decisions*)
- A game reaches libs/ui through this package alone: a type or constant of libs/ui that a game's code must name is aliased here, its type parameters filled in. (design, *Modules*)
- A mistake the caller can check panics, with a message beginning `ui: `; one found while running is a `Report` of a `ReportKind` of its own, logged once through `reporter` and carried past, named on the call that raises it and in the guide's *Reports*. (design, *Mistakes*)
- A key that moves the caret or changes a field's text is an entry of the tables in `editingaction.go`, by which it is also held off from the bindings while a field is edited, and joins `TestTheKeysThatEditAreTheSameOnEverySystem`. (design, *Text fields*)

## Tests

- A test drives ui as a game does, through `uitest` in a real kernel, and asserts what the game is told, `Rect` and the inspections, or what reached canvas: ui has no pixel tests. What layout and interaction do on their own is tested in libs/ui. (design, *Testing Decisions*)
- Whatever jobs share is tested under `go test -race`, most of it in `concurrency_test.go`: several tasks declaring while others read interactions, lay out and draw. Counts of allocations are not checked there.
- A feature a player sees has a screen of `cmd/uidemo`, with a case in its `plugin_test.go` and a part of `docs/handcheck.md`.

## Docs

- A change to the public API is carried into its doc comments, `doc.go`, `README.md`, the guide `docs/README.md`, whose every example compiles, `docs/design.md`, and `CONTEXT.md` for a new term.
