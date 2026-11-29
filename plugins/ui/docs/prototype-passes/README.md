# Prototype: the layout passes

Throwaway code for [cog#981](https://github.com/dvoyni/cog/issues/981). No part
of cog.

**Question:** in what passes are sizes found, under the settled sizing,
container and visual rules?

## Verdict

Given 2026-11-29, all as recommended:

- **Three passes,** drawing apart.
- **A horizontal and a vertical take a shortfall from the largest first,** until
  it matches the next; `ShrinkX`/`Y` weights split only what is taken from
  equals, and 0 keeps an element out.
- **Two opposite relative edges give a parent nothing,** as v1. `WidthRel` and
  `HeightRel` still count the content's size.
- **A share rounds up,** and the sizes along a line or a grid's tracks are
  rounded together by largest remainder.
- **The four choices below stand.**

## Run

The module is outside the workspace, so from this folder:

```powershell
$env:GOWORK = 'off'
go run ./build              # writes demo.html: open it by double-click
go test -v ./cases          # the cases, v1's layout tests, allocations
go test -run '^$' -bench . -benchmem -count 5 -p 1 ./cases
```

`engine/` is in libs/ui's shape: it imports `libs/m` alone and is generic over
the ID, the measuring and drawing objects and the material. `cases/` declares the
screens, with a stand-in font 10 wide and 20 tall.

## The passes

A pass is one walk of the tree, entering a parent before its children and
leaving it after them. There are three.

| Pass | Going down | Coming up |
|---|---|---|
| 1 | what is known of a size before any width: set sizes, shares of those, a height a child will be stretched to | exact and minimum widths; heights with nothing wrapped; a grid's shape; a wrapping vertical's columns |
| 2 | final widths: shares, stretch, shrink, grid columns, a wrapping row's lines | exact and minimum heights, a visual being asked for its height at the width it got; baselines |
| 3 | final heights, places and clips | nothing |

Drawing is apart. A visual is asked once an element for `DefaultSize`,
`MinimumSize` and `HeightForWidth`, and for `Baseline` only where a row aligns on
it.

## What it showed

- **The map's cases hold:** the list (200 gives 200, 500 gives 300 and two
  lines), the wrapped tooltip with a maximum width alone, the anchor unmoved by
  it, relative caps, and an image keeping its aspect in a row whose height or the
  image's is set.
- **A ratio crosses from width to height always, and from height to width only
  where the height is known in pass 1.** A height changed in pass 3 leaves the
  width: a 40 × 40 image in a column too short for it ends 40 × 10.
- **A wrapping vertical's columns are settled in pass 1** and not revisited, so a
  text that narrows and grows can run past the bottom.
- **Split by weight, an image in an overfull row is squeezed to nothing.** Its
  minimum is zero and shrinking is on by default: a 32 icon before a long text in
  a list capped at 300 ended 0 × 0, which is why the largest now gives first.
  Under every rule tried, an image still gives where nothing beside it can wrap.
- **A relative-sized child sizes its parent by its content,** where v1 gave it
  nothing. `Fill()` keeps v1's way.

### Rules tried for a shortfall

Widths the two children of a row end with:

| Row | By weight | Weight × room | Largest first | Wrapping first |
|---|---|---|---|---|
| icon 32 + text 500 in 300, gap 8 | 0, 292 | 16, 276 | 32, 260 | 32, 260 |
| text 500 + text 300 in 400 | 300, 100 | 243, 157 | 200, 200 | 300, 100 |
| picture 200 + caption 100 in 250 | 175, 75 | 158, 92 | 150, 100 | 190, 60 |
| box set to 300 + text 500 in 400 | 100, 300 | 140, 260 | 200, 200 | 300, 100 |
| icon 32 + unwrapped text 120 in 120 | 0, 120 | 0, 120 | 0, 120 | 0, 120 |

### Chosen here, no settled rule saying, and confirmed

- An author's size beats the content's minimum.
- A visual with `HeightForWidth` cannot be shrunk below the height it gives.
- A relative gap is a share of the content box, as v1; relative padding of the
  whole box.
- A wrapping row's and an unshaped grid's minimum width is the widest child's
  minimum; a grid with `Columns` or `Rows` has the sum of its columns'.

## v1's layout tests

36 of 40 give v1's rectangles. The four others:

| Test | v1 | Here | From |
|---|---|---|---|
| A `HeightRel` image in a row sized by its siblings | 46 wide | 40 wide | no height from siblings |
| A `WidthRel` background in a content-sized overlay | 20 × 10 | 100 × 50 | a relative size counts its content |
| A grid with room to spare | equal shares | by content width | grid tracks |
| A child with no baseline in a baseline row | at the start | centred | alignment |

## Cost

Medians of 5, unpinned, Ryzen 9 7950X3D; [results.txt](results.txt). Two such
runs differed by up to a fifth. Text is the stand-in, so canvas's measuring is
not in these.

| Elements | Declare | Layout | Allocations |
|---|---|---|---|
| 48 | 0.9 µs | 6.3 µs | 0 |
| 408 | 7.8 µs | 56 µs | 0 |
| 4008 | 120 µs | 602 µs | 0 |

On v1's benchmark tree, a flat grid, three passes cost about what v1's whole tick
did: 114 µs against 122 µs for 1000 cells, 1.35 ms against 1.32 ms for 10,000.
Nothing here is tuned.

## Limits

No hit testing, drawing, layers or materials. Lengths are resolved afresh at each
use. Names are short, as throwaway code.
