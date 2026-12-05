# ui

`github.com/dvoyni/cog/libs/ui` is the layout engine of Cog's user interface.
It depends on nothing but the standard library and [libs/m](../m).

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
  be, how tall it is at a width, as wrapped text, and where its baseline lies. It
  draws itself, told its element's box and content box, and what to measure with.
- **Materials** for pictures and fills, and for text, set on an element and covering what
  is inside it.
- **Visual states.** An element is in its parent's states, as `State` changes them, and
  `StateParams` gives its visual other params for one. A floating element takes none of
  its anchor's, and no state changes a size.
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
- **Safe area.** `SetSafeArea` gives a tree the part of its screen nothing
  covers, and the roots are laid out inside it, but those that are
  `CoverScreen`, as a background is, which take the whole screen.
- **Floating elements.** `WithFloating` hangs a tooltip or a badge on an anchor
  without resizing it, and `StayOnScreen` slides an element back onto the
  screen, inside the safe area unless its root covers the screen.
- **Layers and clips.** `Layer` counts from the root's layer, later in the tree
  is on top, and an element is clipped only where it sticks out, unless
  `IgnoreClip` frees it. One wholly cut away, as a row scrolled out of sight,
  is not drawn.
- **Whole pixels.** Positions and sizes are whole framebuffer pixels at any
  scale, with a switch to turn that off.
- **Rectangles by your IDs.** Layout gives each element its rectangle, layer,
  clip and place in the order of drawing, read back by an ID of your own type.
- **Scroll areas.** Any element with an ID moves what it holds through it, along either axis,
  its content never shrunk there and cut to it. Where each is scrolled to is kept by its ID,
  while it is not declared too, and moved by `ScrollTo` and `ScrollIntoView`.
- **Scrolled by the wheel and a touchpad,** from the topmost element under the pointer upwards
  to the first area that has somewhere to go that way. Notches glide, and so does what
  `ScrollIntoView` shows.
- **Content dragged and coasting,** where `DragScroll` asks for it, as on a touch screen: the left
  button drags the innermost area that can still move that way, from a button in it too, and the
  content released as it moves slows down to a stop, or is stopped by a press that does nothing
  else.
- **Scrollbars** of two elements of the caller's, a track and a thumb, over an area's edge while
  there is something to scroll: the thumb is as much of the track as shows of the content, and
  is dragged, or brought to the pointer by a press on the track.
- **Pressed and clicked by your IDs.** An `Interface` takes what the player did, as plain
  values, applies it to the trees laid out last, several of them in any number of windows,
  and answers what happened to which element. The topmost element takes the pointer, by
  layers and clips, and one that holds a button looks pressed with what is inside it.
- **Hovered by your IDs.** The pointer's arriving at an element, staying and leaving are told
  of, and what is under it in the trees just laid out looks hovered with what is inside it.
- **Dragged and double-clicked by your IDs.** A draggable element's drag is told of in every
  update, with its movement and what it is over, until its release, and a hold lost without
  one, or with one its caller made up, as with its window's focus, ends with one cancel.
- **The cursor's shape** over an element and what is inside it, the holder's while a button
  is held, answered for the caller to show.
- **Focus by window.** An element made focusable takes its window's focus when the caller
  asks, and navigation moves it: by direction to the nearest in line, by named neighbours,
  and to the next and the previous in the tree. An action held repeats. A focused element
  that goes passes focus to the nearest, and the focused look hides while the pointer is in
  use. What has focus is pressed by navigation as by the left button, and a click moves focus
  where something has it. What focus moves onto is brought into view, as what a dialog gives it
  is and what its look is shown on.
- **Adjusted by navigation.** An adjustable element that has focus is told of the directions
  along its axes, which then move focus nowhere, as a slider's do.
- **Scrolled by navigation.** A stick and the page actions scroll the area around focus, and
  the directions a focused area with nothing inside that focus could move onto.
- **Dialogs.** An element that keeps focus inside takes it as it appears, navigation stays
  inside it, it is told when the player dismisses it, and what had focus before has it again
  once it goes. Several stack.
- **Text fields.** A field shows a text of the caller's and tells of what the player makes of
  it, from a press or navigation's, until it is submitted, cancelled or left. Editing is apart
  from focus, a character is one as the player sees it, the line is moved to keep the caret in
  view, and the caret blinks. The caret is moved, and the text selected and removed, by character,
  word and line, arrows being mirrored where a paragraph reads right to left. The pointer places the
  caret and selects, by a drag, with Shift, and by two and three clicks. A multi-line field wraps, has
  its lines broken, and grows up to a maximum height and then scrolls. A field may hide its text and
  limit what it takes, and the caller edits it as the player does. A field's visual answers what it is
  edited by.
- **Drawn while the next is declared.** A tree laid out is drawn any number of
  times while the next screen is declared in another, its own elements refusing to
  be changed.
- **Inspections.** A tree laid out is written down as a value and as an indented tree of
  text: what each element was declared as, told from what was not set, and what layout
  made of it, with the sizes it found on the way.
- **Checked calls.** An element given a second parent, or used once its
  declaration has ended or its tree was reset, panics, as does a setter given NaN
  or an infinite length.
- **Zero allocations** to apply input to, declare, lay out and draw an unchanged screen, whatever
  the player does on it but type, which the tests assert.

Why it works as it does is in [the design](../../plugins/ui/docs/design.md).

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
  `Rel` form, `Fill`, `IgnoreLayout`, `StayOnScreen`, `CoverScreen`, `Layer`, `IgnoreClip`, `IgnoreHitTest`,
  `Draggable`, `Cursor`, `AlignX`, `AlignY`, `ChildrenAlignmentX`, `ChildrenAlignmentY`, `ID`,
  `Children`, `Visual`, `State`, `StateParams`, `TextStateParams`, `Multiline`, `SubmitOnEnter`,
  `Mask`, `MaxLength`, `AllowRunes`,
  `Caret`, `CaretWidth`, `Selection`,
  `IgnoreVisualSize`, `PreserveAspectRatio`, `AspectRatio`, `Layout`, `Wrap`, `Material`, `TextMaterial`,
  `Focusable`, `FocusUp`, `FocusDown`, `FocusLeft`, `FocusRight`, `AdjustableX`,
  `AdjustableY`, `KeepFocusInside`, `FocusFirst`, `ScrollX`, `ScrollY`, `DragScroll`, `ScrollbarX`
  and `ScrollbarY`.
- **`WithFloating(anchor, floating)`** hangs one element on another.
- **`Layout`** is what the call of that name takes: `LayoutNone`, an overlay's,
  `LayoutHorizontal`, `LayoutVertical` and `LayoutGrid`.
- **`Alignment`** is what the four alignment calls take: `AlignStart` and the
  six beside it, with v1's `AlignLeft`, `AlignTop` and their like.
- **`Visual[M, D, T, P]`** is a visual with params of type `P`, measured with the
  tree's `M` by `DefaultSize` and drawn with its `D` by `Draw`, which is told the
  **`DrawnElement`**. **`MinimumSizeVisual`**, **`HeightForWidthVisual`** and
  **`BaselineVisual`** are what one may implement beside it, and a
  **`TextFieldVisual`** is one that shows a text field's text.
- **`VisualStateFlags`** are the visual states, which `State` and `StateParams` take and
  a `DrawnElement` tells: `VisualStateFlagDisabled` and the five above it, and from
  `VisualStateFlagUserDefinedBase` up the game's own.
- The tree's constructors are `Horizontal`, `Vertical`, `Overlay`, `Grid`,
  `Spacer`, `Button`, `TextField`, `Visual` and `NewElement`; `Add` names the roots, `SetSafeArea`
  the part of the screen they lie inside, `LayOut` places them, `Measure` answers an element's size on its own, `Rect` answers where an
  element landed, `Draw` draws them, on the layers `AppendVisualLayers` answers,
  `EndDeclaration` keeps a tree as it was laid out and `Reset` takes the elements
  back. `StartEditing`, `StopEditing`, `SetSelection`, `InsertText` and `DeleteBackward` ask of a
  text field what the next `ApplyInput` does.
- **`Interface[I, W, M, D, T]`** is what of an interface lasts between updates, `W` being
  what its caller names a window by: `ApplyInput` takes the **`PlacedTrees`** last laid
  out, each **`PlacedTree`** saying where it lies in its window, and an **`Input`** of
  **`InputEvent`**s, and answers **`Interaction`**s, each of an **`InteractionKind`**, a
  **`PointerButton`** and the **`Part`** of the element it is on. `SettleVisualStates` puts trees just laid out in the states of their
  input, and answers the **`WindowCursorShape`** they give each window's pointer, of a
  **`CursorShape`**. `IsPointerTaken` answers whether the interface has a pointer. `SetDragThreshold`,
  `SetDoubleClickTime` and `SetLongPressTime` say what makes a drag, a double click and a long
  press.
  `SettleFocus` finds where focus is in trees just laid out, given **`FocusRequest`**s, and
  leaves it in a **`SettledFocus`** for `TakeFocus`; `Focused` answers what has it, `FocusInUse`
  what has it where navigation was used after the pointer, and **`NavigationAction`** is what
  moves it, adjusts, presses and scrolls what has it and dismisses what keeps it inside, of which a
  key does while a text field is edited only what `ActsWhileTyping`.
  `SetAlwaysShowFocus`, `SetFocusRepeatDelay` and `SetFocusRepeatInterval` say when its look shows and how what is held repeats, and
  `SetScrollStep`, `SetScrollGlide`, `SetScrollCoast` and `SetInstantScroll` how far a notch
  scrolls, and how long it glides and content that was dragged coasts.
  `KeepEditedFieldClear` keeps the text field edited in a window clear of what covers part of it,
  as an on-screen keyboard does, by its scroll areas and then by moving its root up.
  `SettleTextFields` finds how the text fields edited show it in trees just laid out, `Editing`
  answers which is, `AppendEditedWindows` in which windows one is and `Selection` what is selected in
  one, **`EditingAction`** is what a key does in one, `SetWordJumpToStart` how a word is gone
  through, `SetLineMoveToTextEnd` where a move past the last line goes,
  `SetTextDragScrollTime` how fast a drag past its side selects on, and `SetCaretBlinkTime` and
  `SetSteadyCaret` say how its caret blinks.
  `PlacedTrees.FindTarget` answers the **`Target`** at a point.
- **`ScrollPositions[I]`** are where the scroll areas are and glide to while trees are laid out,
  between `Interface`'s `ReadScrollPositions` and `KeepScrollPositions`: `Tree.SetScrollPositions` has a
  tree laid out by them, and `PlacedTrees.SettleScrollPositions` settles what `Tree.ScrollTo` and
  `Tree.ScrollIntoView` asked for. `Tree.ScrollPosition` answers where one is and how far it can
  go.
- **`ErrScrollAreaWithoutID`** and **`ErrFocusKeeperWithoutID`** are what `Tree.AppendReports`
  answers of an element that scrolls, and of one that is to keep focus inside it, and has no ID.
- **`InspectedTree[I, T]`** is what `Tree.Inspect` answers: the screen, its safe area and an
  **`InspectedElement`** for each element, with its **`InspectedDeclaration`** and its
  **`InspectedSizes`**, a scroll area's **`InspectedScrollArea`**, and the **`InspectedEdit`** of
  a text field being edited.
- `SetPixelsPerUnit` and `SetFloatingPointPosition` say what pixels `LayOut`
  and `Measure` put things on; `Layer`, `Clip` and `DrawOrder` answer how an
  element is drawn, and `CaretRect` where an edited field's caret is.

The package documentation has the example. The vocabulary is in
[`CONTEXT.md`](../../plugins/ui/CONTEXT.md).
