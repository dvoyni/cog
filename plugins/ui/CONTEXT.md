# UI

UI is a game's interface, declared each update as trees of elements that are sized, placed, drawn and given input. This glossary records its domain language.

## Language

**Element**:
One part of the interface as declared in an update, with its sizing, what it shows, its children and its input. It is drawn until the next update's declaration replaces it.
_Avoid_: Widget, control, node

**Tree**:
The elements one declarer makes, with those among them it adds to the screen as roots.
_Avoid_: Frame, builder, hierarchy

**Screen**:
The view of the camera a tree is seen through, on which its roots are placed.
_Avoid_: Viewport, canvas

**Visual**:
What gives an element its own look and the size that look asks for, such as an image, a label, a colour panel or one a game writes. One visual serves many elements, each with its own params.
_Avoid_: Widget, skin, drawable, renderer

**Content box**:
An element's box inside its padding, where its children lie, and its text or picture.
_Avoid_: Inner rectangle, client area

**Visual state**:
A condition an element is in that can change its look, such as hovered or disabled, or one the game defines. It never changes the element's size.
_Avoid_: Status, style

**Exact size**:
An element's size, minimum or maximum along an axis as a length, given by its author or, where the author gave none, by what it shows and what it holds. A parent is sized from its children's exact sizes.
_Avoid_: Preferred size, natural size, pixel size

**Relative size**:
An element's size, minimum or maximum along an axis as a share of its parent's, or of its cell in a grid, which sets the element up once that size is known. Where none is given, the exact one stands.
_Avoid_: Percentage size

**Cell**:
The room a grid gives one child: one column wide and one row tall.
_Avoid_: Slot, tile

**Line**:
One run of a wrapping element's children along its main axis.
_Avoid_: Row, wrap

**Edge**:
A distance that places an element from one side of its parent. An axis with an edge set is placed by it, not by alignment; one edge never changes the element's size, and two opposite edges give it one.
_Avoid_: Offset, margin, anchor

**Stretch**:
Making an element larger along an axis, into room its parent has to spare. Off unless asked for.
_Avoid_: Grow, flex

**Shrink**:
Making an element smaller along an axis, down to its minimum, so that it fits its parent. On unless turned off.
_Avoid_: Squeeze, compress

**Main axis**:
The axis along which a horizontal or vertical element lays out its children. An overlay or a grid has none.
_Avoid_: Direction, flow axis

**Cross axis**:
The axis across the main one. Where there is no main axis, both axes are treated as this one.
_Avoid_: Secondary axis

**Alignment**:
Where children sit in the room their parent has to spare, and how that room is spread among them. A parent sets it on both axes; a child may set its own on the cross axis only.
_Avoid_: Arrangement, justification

**Inspection**:
The trees of one drawn frame written down, asked for ahead of it: what each element was declared as and what layout resolved it to, and ui's reports.
_Avoid_: Snapshot, layout dump

**Report**:
A mistake ui finds while running, logged once and then carried past.
_Avoid_: Warning, error, diagnostic
