# UI

UI is a game's interface, declared each frame as a tree of elements that are sized, placed, drawn and given input. This glossary records its domain language.

## Language

**Element**:
One part of the interface as declared for a frame, with its sizing, what it shows, its children and its input. It lasts that frame.
_Avoid_: Widget, control, node

**Exact size**:
An element's size, minimum or maximum along an axis in logical pixels, given by its author or, where the author gave none, by what it shows and what it holds. A parent is sized from its children's exact sizes.
_Avoid_: Preferred size, natural size, pixel size

**Relative size**:
An element's size, minimum or maximum along an axis as a share of its parent's, which sets the element up once the parent's size is known. Where none is given, the exact one stands.
_Avoid_: Percentage size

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
