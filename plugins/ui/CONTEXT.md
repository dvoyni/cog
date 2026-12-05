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

**Safe area**:
The part of a screen its window's safe area shows, platform's mapped through the tree's camera: what the system leaves uncovered. Roots lie inside it, but one that covers the screen, which lies on the whole of it. For a texture, and on desktop, it is the whole screen.
_Avoid_: Insets, content rect, safe zone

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

**Strip**:
A grid's column or row.
_Avoid_: Track, which is a scrollbar's; lane, which is ecs's

**Line**:
The children an element lays out one after another along its main axis: all of them, or, where the element wraps, one run of them.
_Avoid_: Row, wrap

**Edge**:
A distance that places an element from one side of its parent. An axis with an edge set is placed by it, not by alignment; one edge never changes the element's size, and two opposite edges give it one.
_Avoid_: Offset, margin, anchor

**Pivot**:
The point of an element that an edge places, given as a distance in from that side of the element.
_Avoid_: Anchor, origin

**Floating element**:
An element hung on another, its anchor, such as a tooltip or a badge: it takes no room in the anchor, gives it no size and shows past it.
_Avoid_: Popup, overlay

**Stretch**:
Making an element larger along an axis, into room its parent has to spare. Off unless asked for.
_Avoid_: Grow, flex

**Shrink**:
Making an element smaller along an axis, down to its minimum, so that it fits its parent. On unless turned off.
_Avoid_: Squeeze, compress

**Layout**:
How an element places its children: as a horizontal, a vertical, a grid or an overlay.
_Avoid_: Arrangement

**Main axis**:
The axis along which a horizontal or vertical element lays out its children. An overlay or a grid has none.
_Avoid_: Direction, flow axis

**Cross axis**:
The axis across the main one. Where there is no main axis, both axes are treated as this one.
_Avoid_: Secondary axis

**Alignment**:
Where children sit in the room their parent has to spare, and how that room is spread among them. A parent sets it on both axes; a child may set its own on the cross axis only.
_Avoid_: Arrangement, justification

**Scroll area**:
An element that shows its content through its own box and moves it along one or both axes.
_Avoid_: Scroll view, viewport

**Visible box**:
A scroll area's content box as it lies in the area, through which its content shows. It is the room of everything in the area.
_Avoid_: Viewport, window

**Out of sight**:
Of an element: showing nothing for where it lies, cut to nothing or with its box wholly outside what cuts it, as a row scrolled away. It is not drawn, not even what its visual would draw past its box.
_Avoid_: Culled, offscreen, hidden

**Scroll position**:
How far a scroll area has moved its content along each axis it scrolls.
_Avoid_: Offset, scroll offset

**Notch**:
One step of a mouse's wheel. A touchpad that its system reports as a wheel gives parts of one.
_Avoid_: Line, click, tick

**Glide**:
A scroll area's easing to where a notch, or the game bringing an element into view, sent it.
_Avoid_: Smooth scrolling, animation

**Coast**:
A scroll area's carrying on after a drag of its content is released, slowing to a stop.
_Avoid_: Inertia, momentum, fling

**Scrollbar**:
A track and a thumb that a scroll area shows over its edge, saying where it is and moving it.
_Avoid_: Slider

**Track**:
The part of a scrollbar its thumb moves along, and is brought to the pointer by a press on.
_Avoid_: Rail, groove

**Thumb**:
The part of a scrollbar that shows how much of the content is in view and where, and is dragged to move it.
_Avoid_: Handle, knob

**Target**:
The element a pointer's action goes to: the topmost one under the pointer where it has an ID, and otherwise its nearest ancestor that has one. An element that ignores hit tests is never a target.
_Avoid_: Hit element, control

**Hover**:
The pointer's being over a target that is not disabled, from its arriving until it leaves.
_Avoid_: Mouse over, rollover

**Dwell**:
How long the pointer, or focus, rests on something until its tooltip shows.
_Avoid_: Delay, hover time

**Fallback tooltip**:
The tooltip of something under the pointer that is no element, which the game finds itself.
_Avoid_: World tooltip

**Hold**:
An element's claim on a mouse button pressed on it, lasting until the button is released or the claim is lost.
_Avoid_: Capture, grab

**Click**:
A hold released over the element that holds it.
_Avoid_: Tap, activation

**Double click**:
A click soon after another on the same element, with no press between. It is a click too.
_Avoid_: Double tap

**Drag**:
A hold on an element that may be dragged, once the pointer has moved far enough from where it was pressed. It ends on release and is never also a click. A scroll area's content may be dragged too, which takes the button from what holds it.
_Avoid_: Swipe

**Long press**:
A hold kept within the drag threshold for the long-press time: the game is told, and its release is no click. It may still become a drag.
_Avoid_: Press and hold, tap and hold

**Drop target**:
The target under the pointer during a drag, on which its end drops what is dragged.
_Avoid_: Drop zone, receiver

**Part**:
A number ui adds beside an element's ID to tell apart the parts of one of its own widgets, such as a scrollbar and its thumb.
_Avoid_: Sub-ID, child ID

**Interaction**:
One thing ui tells the game happened to a target, such as a press, a click or the end of a drag.
_Avoid_: Event, callback, message

**Cancel**:
The loss of a hold without a release of the player's, as when its window loses focus. A drag's hold lost ends the drag.
_Avoid_: Abort, release

**Focus**:
The one element in a window that keys and gamepad buttons act on. It is not the window focus, which says which window the keys arrive in.
_Avoid_: Selection, highlight

**Focus in use**:
Focus that the player used last, rather than a pointer.
_Avoid_: Active focus, visible focus

**Navigation**:
Moving focus from one element to another with keys or a gamepad.
_Avoid_: Traversal

**Focus neighbour**:
The element an author names for focus to move to from another in a direction, in place of the nearest that way.
_Avoid_: Link, next element, which is the one that comes next in the tree

**In line**:
Where focus moves in a direction, an element whose side faces the focused one's, before those beside or below it.
_Avoid_: Aligned

**Focus keeper**:
An element that keeps navigation inside it while it is declared, as a dialog does, and gives focus back once it goes. Of several in a window one is the innermost.
_Avoid_: Modal, focus trap, scope

**Dismiss**:
The player asking to close or leave the innermost focus keeper.
_Avoid_: Back, cancel

**Adjust**:
A direction that a focused element takes for itself, to change what it shows, instead of letting focus move.
_Avoid_: Step, nudge

**Text field**:
An element that shows a string the game holds and lets the player edit it.
_Avoid_: Text box, input box, text area

**Multi-line field**:
A text field whose text wraps and can be broken into lines by the player, and which grows with them and then scrolls.
_Avoid_: Text area, memo

**Character**:
What a player takes as one sign of a field's text, such as a letter with its accents.
_Avoid_: Cluster, grapheme, rune

**Editing**:
What a text field is in while what is typed goes into it. A field can have focus without being edited.
_Avoid_: Typing mode, active

**Caret**:
The place in a field's text where what is typed goes.
_Avoid_: Cursor, which is the pointer's shape

**Selection**:
The stretch of a field's text that what is typed replaces.
_Avoid_: Highlight

**Mask**:
The sign each character of a field's text shows as, where the text is hidden.
_Avoid_: Password mode, obscured

**Submit**:
The player saying that a field's text is finished.
_Avoid_: Commit, confirm

**Inspection**:
The trees of one drawn frame written down, asked for ahead of it: what each element was declared as and what layout resolved it to, and ui's reports.
_Avoid_: Snapshot, layout dump

**Report**:
A mistake ui finds while running, logged once and then carried past.
_Avoid_: Warning, error, diagnostic
