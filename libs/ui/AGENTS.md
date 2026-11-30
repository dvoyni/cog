# libs/ui rules

This module is the engine half of ui. Its spec and its glossary are the plugin's, `plugins/ui/docs/design.md` and `plugins/ui/CONTEXT.md`: read both before changing it.

## Code

- libs/ui imports `libs/m` and the standard library alone. What it needs of the kernel or of a plugin comes to it as plain values, or as a type parameter it only hands through, as what visuals measure and draw with does. (design, *Modules*)
- Declaring, laying out and drawing an unchanged screen allocates nothing once the tree has grown. `allocationgate_test.go` checks it, and a new constructor, setter or step of layout or drawing joins the screen `declareGateScreen` declares. A new constructor or setter also joins the random trees of `randomtree_test.go`.
- A change to the speed of declaring or laying out is compared with `go test -run '^$' -bench . -count 10 > new.txt` in `libs/ui` and `benchstat docs/benchmarks-baseline.txt new.txt`. (design, *Testing Decisions*)
- A setter reaches its element through `requireCurrent`, which refuses the zero `Element` and a stale one, and joins the table of `TestASetterOnTheZeroElementPanics`. One that takes a number takes it through `requireFinite`, or `makeMaximum` for a maximum, and joins `finiteNumberSetters` or `maximumSetters` in its place.
- What a new setter sets is written down by `Inspect`: a field of `InspectedDeclaration`, its line in `inspectedDeclarationFromDeclaredElement` and its call in `InspectedDeclaration.String`, told from not being set. `TestEverySetterIsInspected` finds one left out. What a new step of layout finds is a field of `InspectedSizes`, of `InspectedElement` or of a struct of its own there, in the screen's units, filled in for an element the last layout reached alone, and written as text. (design, *Inspection*)
- A mistake the caller can check panics, with a message beginning `ui: ` that names what was broken; one found while running is a report handed to the caller. (design, *Mistakes*)

## Tests

- A test reaches the module through its exported API, with no kernel, as the plugin will; what visuals measure and draw with are stand-ins private to the tests. (design, *Testing Decisions*)

## Docs

- A change to the public API is carried into its doc comments, `doc.go`, `README.md` and the ui design, and a new term into the glossary.
