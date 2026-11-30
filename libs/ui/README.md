# ui

`github.com/dvoyni/cog/libs/ui` is the layout engine of Cog's user interface. It
is its own Go module (Go 1.27) and depends on nothing but the standard library
and [libs/m](../m).

## Features

- **A tree of elements**, declared anew each update: horizontals, verticals,
  overlays, grids and spacers, with roots added on canvas layers.
- **Grids** with their columns or rows set, filled row by row or column by
  column, or choosing their shape from what is set on them. Columns and rows are
  as large as what is in them, narrow by their room above their minimum and grow
  by their content, and a child's shares are of its cell. A grid with both counts
  set leaves out the children past them.
- **Sizes from what is set or held.** Width, height, padding and gaps; an
  element with no set size takes its visual's or its children's, within a
  minimum and a maximum.
- **Measured visuals.** A stateless visual with typed params and no
  registration says what size its look asks for, and may say how small it can
  be, how tall it is at a width, as wrapped text, and where its baseline lies.
  Visuals are not drawn yet.
- **Aspect ratios.** The visual's or the author's ratio of width to height fills
  the axis nothing else sizes.
- **Stretch and shrink.** Spare room goes to what stretches, by weight, and a
  shortfall comes from what shrinks, the largest first. Sizes are whole pixels,
  those along a line rounded together.
- **Relative sizes.** Sizes, minimums, maximums, padding and gaps as shares,
  applied after the parent is sized from exact values.
- **Alignment.** Start, centre, end, stretch, space between, space around and
  baseline, set by a parent on each axis and by a child across the main one.
- **Edges and pivots.** A root or an overlay's child is placed by its distance
  from its parent's sides, and two opposite edges size it; `Fill` covers the
  parent.
- **Out of layout.** `IgnoreLayout` takes an element out of its parent's line
  and size, and places it in the parent's whole box.
- **Changed layouts.** `Layout` changes how an element places its children,
  whatever declared it.
- **Wrapping.** `Wrap` breaks a horizontal into lines at the width it gets, and
  a vertical of a set height into columns, each line stretching and aligning its
  own children.
- **Floating elements.** `WithFloating` hangs a tooltip or a badge on an anchor
  without resizing it, and `StayOnScreen` slides an element back onto the
  screen.
- **Layers and clips.** `Layer` counts from the root's layer, later in the tree
  is on top, and an element is clipped only where it sticks out, unless
  `IgnoreClip` frees it.
- **Whole pixels.** Positions and sizes are whole framebuffer pixels at any
  scale, with a switch to turn that off.
- **Rectangles by your IDs.** Layout gives each element its rectangle, layer,
  clip and place in the order of drawing, read back by an ID of your own type.
- **Checked calls.** An element given a second parent, or used after its tree's
  reset, panics, as does a setter given NaN or an infinite length.
- **Zero allocations** to declare and lay out an unchanged screen, which the
  tests assert.

Drawing and the rest of [the design](../../plugins/ui/docs/design.md) are not
built.

## Shape

- **`Tree[I, M, D, T]`** holds the preallocated elements, from `NewTree`. `I` is
  the ID type; `M`, `D` and `T` are what visuals measure with, draw with and are
  painted by, which the library only hands on.
- **`Element`** is a checked reference to one element. Its setters chain:
  `Width`, `Height`, their `Min` and `Max` forms, `StretchX` and `StretchY`,
  `ShrinkX` and `ShrinkY`, `IgnoreChildrenSize`, `Padding` and its side forms,
  `GapX`, `GapY`, the `Rel` form of each size, padding and gap, `Columns`,
  `Rows`, the edges
  `Left`, `Right`, `Top` and `Bottom` and their `Pivot` calls, each with its
  `Rel` form, `Fill`, `IgnoreLayout`, `StayOnScreen`, `Layer`, `IgnoreClip`,
  `AlignX`, `AlignY`, `ChildrenAlignmentX`, `ChildrenAlignmentY`, `ID`,
  `Children`, `Visual`, `IgnoreVisualSize`, `PreserveAspectRatio`,
  `AspectRatio`, `Layout` and `Wrap`.
- **`WithFloating(anchor, floating)`** hangs one element on another.
- **`Layout`** is what the call of that name takes: `LayoutNone`, an overlay's,
  `LayoutHorizontal`, `LayoutVertical` and `LayoutGrid`.
- **`Alignment`** is what the four alignment calls take: `AlignStart` and the
  six beside it, with v1's `AlignLeft`, `AlignTop` and their like.
- **`Visual[M, P]`** is a visual with params of type `P`, measured with the
  tree's `M`: `DefaultSize`. **`MinimumSizeVisual`**, **`HeightForWidthVisual`**
  and **`BaselineVisual`** are what one may implement beside it.
- The tree's constructors are `Horizontal`, `Vertical`, `Overlay`, `Grid`,
  `Spacer`, `Visual` and `NewElement`; `Add` names the roots, `LayOut` places
  them, `Measure` answers an element's size on its own, `Rect` answers where an
  element landed and `Reset` takes the elements back.
- `SetPixelsPerUnit` and `SetFloatingPointPosition` say what pixels `LayOut`
  and `Measure` put things on; `Layer`, `Clip` and `DrawOrder` answer how an
  element is drawn.

The package documentation has the example. The vocabulary is in
[`CONTEXT.md`](../../plugins/ui/CONTEXT.md).
