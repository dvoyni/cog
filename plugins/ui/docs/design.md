# ui: design

`github.com/dvoyni/cog/libs/ui` is a layout and interaction engine that knows no
plugin, and `github.com/dvoyni/cog/plugins/ui` binds it to cog. Together they
are v1's `bundles/ui` carried onto the v2 kernel.

Status: built, every section, by the tickets of the map
[ui: v1's UI carried onto the v2 kernel](https://github.com/dvoyni/cog/issues/975),
whose closed tickets hold the reasoning; each section links the one it comes
from. *Agent tool*, designed under the map
[mcp: v1's agent interface, a broker plugin and every provider's capabilities, carried onto the v2 kernel](https://github.com/dvoyni/cog/issues/1082),
is built.
What it comes to is listed in the READMEs of
[`libs/ui`](../../../libs/ui/README.md) and [`plugins/ui`](../README.md), and the
vocabulary is in [`CONTEXT.md`](../CONTEXT.md). Two throwaway prototypes sit
beside this document, [declaring](prototype-declaring/README.md) and
[the layout passes](prototype-passes/README.md), with research on
[v1's ties to v1's plugins](research/v1-port.md) and
[how other engines size](research/sizing-engines.md).

## Problem Statement

v1's UI works, but an element cannot be both widened by its content and limited
by its parent. A list with a maximum width of 300 whose items differ in width
cannot be as wide as its widest item up to that limit, with every item that
wide and the long ones wrapping and growing taller. v1 measures in one pass that
knows nothing of the parent, resolves relative sizes and caps against zero
there, and never asks a visual for its height at the width it gets.

v1 is also written against v1's plugins, and has no scrolling, keyboard or
gamepad focus, or text fields.

## Solution

The model stays: a game declares, each update, a tree of elements, each one a
layout, a visual, children and input. Declaring and laying out an unchanged
screen allocates nothing.

An element has **exact** sizes, which size its parent, and **relative** sizes,
which then set it up from its parent, and sizes are found in three passes. The
acceptance case holds: with a longest item of 200 the list and its items are 200
wide; with one of 500 the list is 300, the items are 300, and the long one wraps
and grows its row and the list.

A screen, in the shape the declaring prototype chose and the names settled
since:

```go
func declareInventory(tree ui.Tree[GameID], items []Item) {
	list := tree.Vertical().ID(listID).ScrollY().MaxHeight(400).
		MaxWidth(300).ChildrenAlignmentX(ui.AlignStretch)
	for index := range items {
		list.Children(declareSlot(tree, index, &items[index]))
	}
	tree.Add(1000, tree.Vertical(declareHeader(tree), list).Padding(8).GapY(4))
}
```

## User Stories

### Declaring

1. As a game developer, I want to declare my interface each update as a tree built by calls on what holds it, so that what is on screen follows my state with nothing to keep in step.
2. As a game developer, I want an unchanged screen to allocate nothing to declare and lay out, so that the interface costs no garbage collection.
3. As a game developer, I want to identify elements with my own comparable type, so that making an ID allocates nothing and means what my game means.
4. As a game developer, I want ui never to make an ID of its own, so that every ID I read back is one I gave.
5. As a game developer, I want to add children in a loop, so that lists follow my data.
6. As a game developer, I want using an element from an earlier update to panic, so that a stale reference is not silently another element.
7. As a game developer, I want several tasks to declare trees of their own at once, so that parts of the interface never wait for each other.
8. As a game developer, I want a click handled and its result shown in the same update, with no ordering line of mine, so that the interface does not lag.
9. As a game developer, I want to measure an element with its images and text counted, so that I can place things around it.
10. As a game developer, I want ui to draw with no camera set up by me, so that a first screen takes no ceremony.
11. As a game developer, I want to give a tree a camera of my own, so that I can draw into a split screen or a texture.

### Sizing and placement

12. As a game developer, I want a list capped at 300 to be as wide as its widest item up to 300, with every item that wide, so that it widens with content and stays limited.
13. As a game developer, I want wrapped text to grow its row and its list, so that nothing is cut off.
14. As a game developer, I want a tooltip to size itself from a maximum width alone, so that I set no wrap width by hand.
15. As a game developer, I want adding a tooltip never to resize its anchor, so that hovering does not shift the screen.
16. As a game developer, I want exact, minimum and maximum sizes, each also as a share of the parent, so that one element fits many screens.
17. As a game developer, I want to say whether an element may stretch or shrink on each axis, so that room goes where I mean it to.
18. As a game developer, I want a shortfall taken from the largest element first, so that an icon is not squeezed to nothing beside a long text.
19. As a game developer, I want an image to keep its aspect in a row, so that art is not distorted.
20. As a game developer, I want horizontal, vertical, overlay and grid containers with gaps, padding, alignment, wrapping, edges, layers and clipping, so that v1's screens carry over.
21. As a game developer, I want grid columns sized by their content, so that tables read well.
22. As a game developer, I want positions on whole pixels, with a way to turn that off, so that text and frames stay sharp.

### Visuals

23. As a game developer, I want images, nine-slices, labels and colour panels built in, with no default theme, so that the look is mine.
24. As a game developer, I want to write a visual of my own with typed params and no registration, so that custom widgets are as cheap as built-in ones.
25. As a game developer, I want one call to give any visual different params per state, so that hover and disabled looks need no second visual.
26. As a game developer, I want a material on a root to cover its tree, so that a screen can fade or tint as one.
27. As a game developer, I want a label to carry all of canvas's text, so that markup, icons, languages and outlines work in the interface.

### Pointer

28. As a player, I want the topmost thing under the pointer to take it, so that I never click through a window.
29. As a game developer, I want presses, releases, clicks, hover, double-clicks and drags reported by ID, so that I react without hit-testing.
30. As a game developer, I want a drag that reports its movement and drop target every update, so that I can build drag and drop with no state of my own.
31. As a game developer, I want to be told when a hold is lost without a release, so that I never wait for an ending that will not come.
32. As a game developer, I want to ask whether the interface has the pointer, so that my world camera ignores clicks and the wheel over it.
33. As a game developer, I want tooltips that appear after a dwell, so that v1's hover tracker keeps working.
34. As a player, I want the pointer's shape to change over what I can drag or type into, so that I know what it will do.

### Scrolling

35. As a player, I want to scroll lists with the wheel, a touchpad or a scrollbar, so that long content is reachable.
36. As a game developer, I want any element to scroll along either axis, so that no extra wrapper is needed.
37. As a player, I want a list inside a scrolling page to pass the wheel on at its end, so that I am not stuck.
38. As a game developer, I want content that can be dragged to scroll and coast, where I ask for it, so that lists can behave as on a touch screen.
39. As a game developer, I want scrollbars made of my own elements, so that they match my art.
40. As a game developer, I want to read and set a scroll position and bring an element into view, so that a log can follow its end.

### Focus and navigation

41. As a gamepad player, I want to move between controls with the d-pad or stick and press them with my gamepad's OK, so that menus work without a mouse.
42. As a Nintendo gamepad player, I want OK and cancel where my gamepad puts them, so that the buttons do what is printed.
43. As a keyboard player, I want the keyboard to play as a gamepad, so that the same menus work from keys.
44. As a game developer, I want dialogs that keep focus inside and report being dismissed, so that navigation cannot wander behind them.
45. As a game developer, I want a HUD that does not take my movement keys until I give it focus, so that gameplay is not stolen.
46. As a game developer, I want sliders to use the direction buttons themselves, so that they adjust in place.
47. As a game developer, I want to rebind navigation at any time, so that a settings screen can change it.

### Text fields

48. As a player, I want to type in single-line and multi-line fields with a caret and selection by mouse and keyboard, following my system's habits, so that editing feels native.
49. As a game developer, I want to own the text and be told of each change, so that my data is the truth.
50. As a game developer, I want length limits, allowed characters and password masking, so that forms behave.
51. As a gamepad player, I want typing kept apart from navigation, so that arrows in a field move the caret.
52. As a game developer, I want to build an on-screen keyboard from ordinary buttons, so that gamepad players can type.

### Inspection and testing

53. As a game developer or an agent, I want a drawn frame's trees written down with the sizes layout found, so that I can see why something is where it is.
54. As a game developer, I want to test my screens by clicking elements by ID, with the test failing if something covers them, so that layout regressions are caught.
55. As a cog maintainer, I want a gate that a steady frame allocates nothing, and benchmarks with a baseline, so that speed does not rot.
56. As a game developer porting from v1, I want every v1 call mapped to its v2 form or marked dropped, so that the port is mechanical.

### Agent tool

57. As an agent, I want the next frame's inspection from ui, as ui's text followed by canvas's and render's of the same frame, inline or written to any absolute path I name for a busy frame, so that one call shows me one moment in every account.
58. As an agent, I want each element's rectangle in window points and each tree's update in that answer, so that I can click an element and line the frame up with the game's ticks.
59. As an agent, I want a path that is not absolute refused before a frame is spent, so that I learn my mistake at once.
60. As an agent, I want a second inspection asked for while one is pending to join it, and one that no frame serves within 2 s to say so with the likely causes, so that two calls share one frame and a paused or minimised game does not leave me waiting.
61. As an agent, I want the tool never to step or change the game, writing only the file I named, so that looking never disturbs what I look at.
62. As a game developer, I want ui's tool offered only when my game lists mcp, whatever my ID type, and to cost nothing while no agent calls, so that a game without mcp runs as it did.

### Safe area

63. As a game developer, I want my roots laid out inside the window's safe area by default, so that my buttons never sit under a phone's notch or its system bars, and on desktop nothing changes.
64. As a game developer, I want a root I mark `CoverScreen()` laid out against the whole screen, so that a background still reaches the edges.
65. As a game developer with split-screen cameras, I want each camera's roots kept inside the safe part of its viewport, so that every player's HUD stays clear.

### The on-screen keyboard

66. As a player typing near the bottom of the screen, I want the field I edit to move above the on-screen keyboard, so that I can see what I type.
67. As a player, I want the field first scrolled into view within its scroll areas, and its root shifted only if that is not enough, so that the screen moves no more than it must.
68. As a player, I want a shifted root to come back when editing ends, so that the layout returns to where it was.
69. As a game developer, I want a `CoverScreen` root never to shift, so that a background stays put.

## Implementation Decisions

### Modules

[ui on the kernel](https://github.com/dvoyni/cog/issues/984)

- **`libs/ui`** holds the elements, sizing and layout, hit testing, input state and widget behaviour, and imports only `libs/m`. Its caller feeds it input and calls it to lay out and to draw.
- Input goes in as plain values (pointer, presses, text, navigation actions, time passed), not through an interface. What takes it is `libs/ui`'s `Interface` (*Input and state*).
- Visuals do the measuring and drawing, so the library only hands their measuring and drawing objects through. It is generic over those two, the ID and the material.
- **`plugins/ui`** holds the kernel wiring, the cameras, the built-in visuals over canvas and the translation of input. Its type aliases hide the library's type parameters from games.
- It depends on metronome, input and canvas, and uses platform's windows and cursor. The application declares the update track.
- It imports `plugins/mcp/capability` for its agent tool, which imports neither the protocol's SDK nor its schemas (*Agent tool*).
- **Widgets are behaviour and layout only:** button, scroll area and text field. The caller passes the visuals.

### Declaring

[declaring prototype](https://github.com/dvoyni/cog/issues/978),
[ui on the kernel](https://github.com/dvoyni/cog/issues/984)

- **Elements are preallocated whole,** in chunks that never move, linked by pointer and handed out again each update. `NewTree` takes how many a tree starts with, zero meaning 1024, and a tree grows past that; the library's zero `Tree` starts with none. `Reset` lets go of the IDs, visuals and params of what it takes back.
- **The caller holds a small checked reference,** so a setter changes the element it is called on, an element has one parent (a second one panics, as do putting it inside itself and giving it to another tree) and it lives one update (using it later panics). The library's `EndDeclaration` ends that life without taking the elements back, so a tree laid out is drawn while the next is declared into another: from then a constructor panics too, until `Reset`.
- **Constructors are calls on the tree:** `Horizontal`, `Vertical`, `Overlay`, `Grid`, `Spacer`, `NewElement`, `Button`, `TextField`, `Visual`, and one per built-in visual. `WithFloating` stays a function of two elements.
- **The zero `Element`** is accepted by `Children` and `tree.Add` as an empty element, for conditional composition and grid placeholders. It has its place among its siblings, and so its gap, as v1's did. A setter on it panics: use `NewElement`.
- **The ID is the game's own `comparable` type,** a type parameter: `ui.NewPlugin[GameID]()`. An element without an ID is marked so, and the type's zero value is an ID like any other. Matching is `==`. ui never makes one.
- **`ui.Tree[ID]` is a task parameter,** one for each declaring task, as a `canvas.CommandList` is, so declarers never wait for each other. Trees merge in the order their tasks were registered: within a layer a later one is on top.
- `tree.Add(layer, roots...)` adds roots on a canvas layer, `tree.SetCamera(camera)` gives the tree a camera for the update, and `tree.Focus(id)` and `tree.ClearFocus()` move focus, all only on `ui.DeclareEvent`, and refused and reported elsewhere. `tree.Measure(element, available)` works in any task that takes a tree, by the pixels of the camera given before it, or else of the default one, and between updates by those of the last layout.
- **One tree is for one job at a time:** a tree is not safe for concurrent use, so a task scheduled twice in an update orders its jobs.
- Text a game formats each frame is the game's own cost, outside "allocates nothing". Documented on the calls: a constructor picked into a variable and then called, and a visual with state of its own passed by value, each bring an allocation back.

### The update and the frame

[ui on the kernel](https://github.com/dvoyni/cog/issues/984)

One handler on metronome's `UpdateEvent`, in turn:

1. **applies input** to the tree the last update laid out;
2. publishes **`ui.ReactEvent`**, where the game acts on what happened;
3. waits for everything its handlers started, then publishes **`ui.DeclareEvent`**, where the game declares;
4. **lays out**.

- **Both events carry `Ready`,** as `canvas.FrameEvent` does: for `ui.ReactEvent` the job that applied input, for `ui.DeclareEvent` the job that everything joined to the first has ended by. A handler schedules its tasks after `Ready` and returns `ex.Join(in, own)`, with no ordering among the handlers, so declarers run beside each other. What is not joined is not waited for: a root added once layout has begun is reported.
- `canvas.FrameEvent` draws the last tree laid out, however many frames pass before the next update.
- **What the locks keep apart:** a task with a tree locks what is being declared for read, and the jobs that open the trees and lay them out for write, so no tree is laid out while its job runs. `ui.Interactions` holds what is drawn and what lasts between updates, and drawing reads it as the game does. What applies input locks it for write, and so does a job after layout that exchanges the trees laid out with those drawn, for the exchange alone. Layout reads it, and leaves what it changes of it for the exchange, so one that panics changes nothing: declaring, laying out and drawing never wait for each other. The update's last jobs set the cursors' shapes, with platform's `WindowManager` locked for write for that alone, so that a shape set by a game while the update ran does not show over ui's, and tell input which windows have a text field edited and what keys press there, with its `EditedTextFields` locked so and `FocusKeys` and input's state for read, and show or hide platform's on-screen keyboard there, with `platform.OnScreenKeyboard` locked for write. Layout reads `platform.OnScreenKeyboard` too, for what it covers.
- ui collects input's events as they arrive and takes them all at its next update, so none is lost.
- ui keeps two sets of elements: the one being declared and the one being drawn.
- Params are read at every drawn frame, so nothing they point to may be changed in place until the next tree replaces them. ui copies nothing behind a pointer.
- State a game's own update handler computes is shown the same update only if that handler is ordered before ui's. ui publishes `Handlers`, the resource holding what it subscribes, for that.
- ui offers no tasks.

### Resources, events and Config

| What | Kind | Holds |
|---|---|---|
| `ui.Tree[ID]` | task parameter | One task's declared elements and its calls on ui's state. |
| `ui.Interactions[ID]` | resource of reads | What happened, replaced each update, and where elements are; `ElevateInteractions` answers its writing side, which sets the drag threshold and the long-press time. |
| `ui.FocusKeys` | resource | Which keys and buttons navigate. |
| `ui.Inspector[ID]` | task parameter | `RequestInspection` and `ReadInspection`. |
| `ui.ReactEvent`, `ui.DeclareEvent` | events | The two steps a game takes part in. |
| `ui.InspectedEvent` | event | An inspection is ready. |

Each `Config` field's zero value is its default.

| Field | Zero means |
|---|---|
| `TreeElements` | a tree starts with 1024 elements, and grows past that |
| `FloatingPointPosition` | positions are whole framebuffer pixels |
| `DragThreshold` | 4 window points |
| `DoubleClickTime` | 500 ms |
| `LongPressTime` | no long presses |
| `ScrollStep` | a wheel notch moves 60 window points |
| `ScrollGlide` | 100 ms |
| `ScrollCoast` | 500 ms |
| `InstantScroll` | notches glide and drag-scrolls coast |
| `AlwaysShowFocus` | the focused look hides while the pointer is in use |
| `FocusRepeatDelay` | 400 ms |
| `FocusRepeatInterval` | 100 ms |
| `StickThreshold` | 0.5, for a direction and for scrolling |
| `StickScrollSpeed` | 800 points a second |
| `CaretBlinkTime` | 530 ms |
| `SteadyCaret` | the caret blinks |
| `TextDragScrollTime` | 200 ms |

### Sizing

[sizing](https://github.com/dvoyni/cog/issues/980),
[layout passes](https://github.com/dvoyni/cog/issues/981)

| Calls | What they set | If not set |
|---|---|---|
| `Width`, `Height` | exact size in logical pixels | from visual and children |
| `MinWidth`, `MinHeight` | exact minimum | from visual and children |
| `MaxWidth`, `MaxHeight` | exact maximum | none |
| their `Rel` forms | the same as a share of the parent's content box | the exact one |
| `StretchX(w)`, `StretchY(w)` | may grow into spare room | off |
| `ShrinkX(w)`, `ShrinkY(w)` | may shrink to its minimum to fit | on, weight 1 |
| `Padding` with its side and `Rel` forms | space around visual and children | 0 |
| `IgnoreVisualSize`, `IgnoreChildrenSize` | what gives the element no size | both give one |
| `PreserveAspectRatio` | keeps the visual's ratio | off, on for `Image` |
| `AspectRatio(r)` | keeps the author's ratio | none |

- **Sources.** The author's size is a fourth source beside visual, children and parent, and takes the exact slot. An unset exact size or minimum is the larger of what visual and children give, plus padding.
- A width or height below zero is zero, as v1's was.
- **A parent is sized from its children's exact values.** Relative ones apply afterwards, from the parent's size, and the parent is not sized again. Where the parent's size on an axis is its own exact number, or a share of one, a child's relative value on that axis counts while sizing it too. The screen's size is such a number for a root.
- Exact and relative are kept apart: `Width(200).WidthRel(0.5)` counts as 200 while the parent is sized, then is half the parent. A relative size replaces the exact one. An exact and a relative minimum both apply, as do two maximums, the tighter winning.
- A relative size stretches and shrinks as any other, so a share above 1 is cut to its parent's room unless shrink is turned off.
- The author's minimum beats the author's maximum, which beats the visual's minimum. An author's size beats the content's minimum.
- **Two opposite relative edges,** `Fill` among them, give the parent nothing but an author's minimum. `WidthRel` and `HeightRel` still count the content's size.
- **Capped wrapped text** is as wide as its cap, not its longest line: widths are found without reading wrapped lines, and heights after widths.
- **Stretch** on the main axis: weights split the spare room, and grow an element past a size its author set. On the cross axis any weight above 0 means on, the same as `AlignStretch`. It never makes an element smaller.
- **Shrink** on the main axis: a horizontal or vertical shrinks its **largest** child until it matches the next, and so on, none below its minimum. Weights split only what is taken from equal ones, and 0 keeps a child out. On the cross axis, shrink keeps the element within its parent. Turning it off does not raise a parent's minimum, which comes from the children's minimums.
- A stretch or shrink weight below 0 is 0. A value that is not a number panics in any setter, and so does an infinite one, a weight's among them. An infinite maximum is none instead, taking back one set before, as an infinite `AspectRatio` is.
- An element that ignores its children's size still lays them out within it, and shrinks them to fit where it can.
- Both stay within minimum and maximum. An element that ignores layout is neither stretched nor shrunk by what it hangs on.
- **A relative gap** is a share of the content box; relative padding of the whole box. Relative padding counts wherever the length it is a share of is known: a width or height that is a number before layout, a height known before any width, as a ratio's is below, and the final size. A length a ratio finds is known too, and holds the shares that are of it. Where it is not known, the exact padding counts: while an element is sized from what it holds, the width of an image with no height known included. A relative gap counts wherever the content box is known by the same rule, towards the minimum too, and the exact gap elsewhere: a wrapping horizontal of a set height has its lines' relative gaps in its minimum.
- **Relative padding of a length a ratio finds:** the length is the content's, with the exact padding of a side that has no share, over one less the shares, and as many pixels more as the padding's rounding up takes: a square image of `Width(100)` with a relative top and bottom padding of 0.1 is 126 tall, 13 above the picture and 13 below. Where the shares of the two sides add up to 1 or more, no length holds them and any content, and the exact padding counts. The rounding is made up for at shares of up to nine tenths together, and above that the content box may be some pixels short.
- **Aspect.** The ratio fills the axis nothing else set; with both set, they win. An image takes no height from its siblings.
- A width follows a height only where that height is known before any width: one set on the element, one two opposite edges give it, or the room it is stretched to across, where the room's height is known so in turn. The room of an element that ignores layout is its parent's whole box.
- An axis two opposite edges size counts as set: the ratio fills the other axis from it.
- An exact maximum caps the length a ratio takes the other from: an `Image` of 100×100 with `MaxHeight(50)` is 50×50. A relative maximum does so where the height it is a share of is known before any width, as the screen's is for a root and a set height is for what is in it, and the tighter of the two counts. Where it is not known, as in a grid's cell or a height its content gives, it caps no width. A minimum height beats the maximum there too, a relative one where it is known, and the cap is on the width a ratio gives: a width set on the element, or one it is stretched to, stays. A maximum width, relative or exact, cuts the width a ratio gives, and a height taken from that width follows it.
- `AspectRatio(r)` beats `PreserveAspectRatio`, and a ratio that is infinite, zero or less is none. `IgnoreVisualSize` drops the visual's sizes, not its ratio: `PreserveAspectRatio` still keeps the ratio of `DefaultSize`.
- A visual with `HeightForWidth` cannot be shrunk below the height it gives.

**Alignment.** `ChildrenAlignmentX` and `ChildrenAlignmentY` are set on a parent;
`AlignX` and `AlignY` on a child override it on the cross axis and are ignored on
the main one. The default is `AlignStart`.

| Value | Main axis | Cross axis |
|---|---|---|
| `AlignStart`, `AlignCenter`, `AlignEnd` | as named | as named |
| `AlignStretch` | children split the spare room equally | fills, leaving a size its author set |
| `AlignSpaceBetween` | as named | `AlignStretch` |
| `AlignSpaceAround` | as named | `AlignCenter` |
| `AlignBaseline` | `AlignCenter` | on Y in a horizontal, otherwise `AlignCenter` |

An overlay and a grid have no main axis: both their axes follow the cross-axis
column. A child with no baseline in a row aligned on baselines is centred.
A child's baseline is its visual's, else a vertical's first child's, taken to
lie at its top, or a horizontal's shared one or first child's, as v1's was. The
row grows to hold those sitting on it, and its minimum height holds them there at
their own minimums; made shorter than they reach, it shrinks each into the room
from its top down. A child whose height is a share, and one `StretchY` makes fill
the row, do not sit on it, and the first is centred. An element that ignores
layout neither sits on its parent's baseline, `AlignBaseline` centring it, nor
gives its parent one.

On the main axis `AlignStretch` is a stretch weight of 1 for each child with no
size set there, exact or relative, and no weight of its own. What has no room to
spare lies at the start, under every alignment, except an element that ignores
layout: it is centred or end-aligned on its parent even when it is the larger of
the two, so a tooltip wider than its button stays centred under it. A value that
is none of the seven panics.

### The passes

[layout passes](https://github.com/dvoyni/cog/issues/981)

A pass is one walk of the tree, entering a parent before its children and
leaving it after them.

| Pass | Going down | Coming up |
|---|---|---|
| 1 | what is known of a size before any width: set sizes, shares of those, a height a child will be stretched to or two opposite edges give it | exact and minimum widths, heights with nothing wrapped, a grid's shape, a wrapping vertical's columns |
| 2 | final widths: shares, stretch, shrink, grid columns, a wrapping horizontal's lines | exact and minimum heights, a visual asked for its height at the width it got, baselines |
| 3 | final heights, places and clips | nothing |

- Drawing is apart, on the render beat.
- A scrollbar sizes nothing but itself, so all of one is sized and placed in pass 3, once its area's content is placed and it is known to show.
- **Heights with nothing wrapped** are found only of what lies in a wrapping vertical or in a grid that chooses its shape, either of a set height, in a walk more of that part of the tree. Each element's are found once and kept through pass 1, however many of these are around it.
- A layout asks each visual for `DefaultSize`, `MinimumSize` and `HeightForWidth` once, and for `Baseline` only where a row aligns on it.
- `Baseline` is told the content box's width and the height the element sizes its parent with. An element that ends up another height keeps the baseline answered for that one.
- libs/ui's `LayOut` and `Measure` are handed the measuring object, and keep it for that call only.
- **`Measure`** sizes an element as a root on a screen of the size available, whether or not it has a parent yet, and places nothing, so the element can be added or given to a parent afterwards. An element a layout has reached panics.
- Laying one tree out twice gives the same result.
- **Rounding.** A share rounds up, as any author's value does. The sizes along a line, and a grid's strips, are rounded together: each down, then the pixels left to those that lost most, the earlier first. Three thirds of 100 are 34, 33 and 33, and so they are as relative minimums or maximums.

### Containers and placement

[containers](https://github.com/dvoyni/cog/issues/982)

- `Columns(n)` fills a grid row by row and `Rows(n)` column by column. With both set it is filled row by row, and extra children are neither drawn nor clicked: they are not laid out, nor is anything inside them, so they have no rectangle. A count below one is one, and one past 10000 panics. A child that ignores layout takes no cell.
- **A grid has the columns and rows set on it,** with their gaps, even those no child reaches.
- **A child in its cell** is sized and aligned as a child is across a main axis, and edges and pivots do nothing. A cell is not known while the grid is sized, so a child's relative value does not count then, even on a grid of a set size, and no ratio takes a width from a cell's height. A grid has no baseline but its visual's. A cell cuts nothing: a child larger than its cell shows past it and is clipped only where it sticks out of the grid.
- `Wrap` makes a horizontal or vertical wrap. `Layout` changes an element's layout, as in v1: to `LayoutHorizontal`, `LayoutVertical`, `LayoutGrid` or, as an overlay, `LayoutNone`, whatever declared it, the last call holding. All else set on it stays, `Columns` and `Wrap` too, counting under a layout it is for. It holds from the next layout, and an unknown value panics.
- **An edge or alignment:** an edge decides its axis, and alignment places an axis with none, in an overlay too. An element that ignores layout follows the same rule against its parent's whole rectangle, where `AlignStretch` does nothing.
- **One edge only places:** it never narrows the element, and `StretchX`/`Y` do nothing beside it. The element still shrinks into its parent as it would with no edge, so it can stick out by the edge. **Two opposite edges give the size** unless one is set, within minimum and maximum, and shrinking does not cut it. Beside a set size the left or top edge places.
- `PivotLeft` or `PivotTop` with no edge places from the start and shifts. Edges and pivots do nothing on a child of a horizontal, vertical or grid. Negative edges and gaps are allowed.
- **A pivot** is how far in from a side of the element the point lies that the edge of that side places. Its `Rel` form is a share of the element's own size, and one below zero is zero. With two opposite edges each pivot lies at its edge, so the size takes both in. `PivotRight` or `PivotBottom` with no edge on its side does nothing. A place a relative pivot gives rounds down, as a centring offset does.
- **A parent sized from its children** counts their exact edges around them, a negative one as none, and no pivot.
- **An element that ignores layout** takes no place in a line, no gap and no part in its parent's sizes. Every share it takes of its parent is of the whole rectangle, and it is neither stretched nor shrunk, a root too.
- A root is placed inside the screen's safe area, or on the whole screen where it is `CoverScreen` (*Cameras and screen*), the way an overlay places a child.
- **Spacing:** `GapX` and `GapY`, between children, wrapped lines and grid columns and rows. `Padding` keeps its one-to-four-value form, another count of values panicking, and padding below zero is zero, as v1's was. Padding, gap and edges have `Rel` forms: the plain one counts while the parent is sized, then `Rel` replaces it, relative padding and gaps as soon as the length they are shares of is known (*Sizing*). Padding and gap are shares of the element's own size, edges of its parent's.
- **Wrapping:** a wrapping horizontal is sized as one line for its parent, then wraps at its final width and grows taller, each line stretching and aligning its own children, lines stacking from the start. A wrapping vertical needs its height before widths, so it wraps only when its height is set in pixels.
- **A line** takes as many children as fit with their gaps at the lengths they have before stretching and shrinking, and one at least, what would not count as sticking out still fitting. Across, it is as long as the longest in it, even where it is the only one: that is what stretching and alignment have there and what shrinking keeps a child within, while a child's `Rel` stays a share of the content box. A height in a wrapping horizontal's line is not known before widths, except one set on the element. Each line has its own baseline, and the horizontal's is the first line's.
- **A height set in pixels** is one that is a number before layout: `Height`, or `HeightRel` of a size that is itself set, which a grid's cell is not, within minimum and maximum. Two edges, stretching and a maximum alone give none, and the vertical then lays out as one that does not wrap.
- **A wrapping vertical's columns** are broken by the heights the children have with nothing wrapped, each as wide as it sizes its parent with, and with no row grown for a baseline. A vertical too narrow for them narrows each by its room above its minimum. A wrapping horizontal's lines are never made shorter, so under a height set too small they stick out.
- **Grid shape** with neither `Columns` nor `Rows`, by what is set in pixels on the grid (a maximum width counts as a width):

  | Width | Height | Shape |
  |---|---|---|
  | set | set | best fit: cells shaped like the largest child |
  | set | not set | as many columns of the widest child as fit |
  | not set | set | as many rows as fit, filled column by column |
  | not set | not set | near-square |

  It keeps that shape unless its parent gives it a different width. Then it picks again: best fit if its height is in pixels, otherwise as many columns as fit.

  **Set in pixels** is as for a wrapping vertical's height above: a number before layout, from `Width` or `Height`, or their `Rel` of a size that is itself set, within minimum and maximum, less the padding. Where no width is set, a maximum width stands for one. Two edges, stretching and a maximum height alone set none. The largest child is the widest's width and the tallest's height, each what it sizes its parent with, the heights with nothing wrapped. What fits is counted with the gaps and by pixels, a hundredth of one over still fitting, one at least and no more columns or rows than there are children. Best fit is v1's, which leaves the gaps out. Where the children have no width or height to count by, the grid is near-square, as in v1. **A different width** is one other than the grid sized its parent with.
- **Columns are as wide as their content.** In too narrow a grid each loses by its room above its minimum; spare room is added by content width, and in equal shares where no column has any, so a column of spacers or relative sizes alone gets none while another holds something. A column's minimum is the largest of its children's. Rows follow the same rule. A child's `Rel` is a share of its cell.
- **A wrapping horizontal's minimum height** is the sum of its lines' and the gaps between them, since its lines never get shorter, so its siblings give way first.
- **Minimum width:** a wrapping horizontal's, and that of a grid with neither `Columns` nor `Rows`, is its widest child's; a grid with either, and a wrapping vertical, have the sum of their columns'.
- **Clipping:** an element clips its children to its rectangle, but ui sets a canvas clip only where something sticks out, so art drawn past its own rectangle is not cut while the rectangle fits. A clip is what the rectangles around an element leave, within the screen, and may have no area, when the element shows nothing. `IgnoreClip` resets to the screen. What sticks out of the screen alone gets no clip, the camera showing nothing outside it. Sticking out by arithmetic's hair, a hundredth of a pixel, is fitting.
- **Layers:** `Layer(n)` counts from the root's layer and is inherited. Within a layer, later in the tree is on top. A layer past what an `int32` holds panics when the tree is laid out.
- `IgnoreLayout`, `Fill`, `StayOnScreen` and `WithFloating` stay as in v1. `Spacer` stretches on both axes.
- **Floating:** `WithFloating` makes the floating element the anchor's next child, with `IgnoreLayout` and `IgnoreClip`, so children the anchor is given later lie over it. It is no `Children` call: the zero `Element` panics, and a child with both calls is not floating for it. `StayOnScreen` is `IgnoreLayout` too, and slides the element once it is placed, before what it holds is. It is no `IgnoreClip`: what is slid is still cut by what holds it.
- **Whole pixels:** after scaling, what comes from the author or the content rounds up, a given room is split into whole pixels that add up to it, and a centring offset rounds down. Pixels count from the screen's top left, and a screen of part of a pixel more than whole ones is laid out as the whole ones.
- **The library's pixels:** `libs/ui` is told the pixels to a unit and whether positions are floating point (`tree.SetPixelsPerUnit`, `tree.SetFloatingPointPosition`). It lays out in pixels and answers in units. A visual speaks units: what it answers is scaled and rounded up as what the author sets is, and a width or height it is told is scaled back a thousandth of a pixel over, so that it is never less than the visual asked for, which text wrapped at its own width needs. Ratios need no scaling. `Measure` goes by the pixels set for the next layout, cuts the size available to whole ones as a screen's is, and answers in units. By an element's ID its tree answers the layer, the clip and the place in the order of drawing too (`Layer`, `Clip`, `DrawOrder`), and where an edited field's caret is (`CaretRect`).

### Visuals

[the visual](https://github.com/dvoyni/cog/issues/983)

- A visual is stateless, takes typed params and needs no registration: `Visual(visual, params)`, on the tree to make an element and on an element to set its own.
- **Required:** `DefaultSize` and `Draw`. **Optional:** `MinimumSize` (zero if absent), `HeightForWidth` (wrapping text needs it) and `Baseline`, told the width as well as the height.
- An optional method whose parameters or results differ is not that method: the visual is measured without it, so a game asserts the interface where it declares the visual.
- Measuring is given canvas's image sizes and font layout. `Draw` is given a command list narrowed to the element, the element's box, content box and clip, its visual state and both materials, what it measures with, as v1's was, and the width its height was asked for, all but the list in one `DrawnElement`, so that one more thing told changes no visual. A picture's fit and a tiled nine-slice's insets need an image's size as they are drawn, and one a state shows need not be of the size the element was laid out by.
- **The library's `Draw`** is given the measuring object, as `LayOut` is, goes through the elements with a visual in drawing order, and asks its caller for what each draws with, given the same `DrawnElement`, with its layer and clip, or to draw nothing of it. An element out of sight is not asked about: one cut to nothing, or whose box lies wholly outside its clip, one only touching it not, so what its visual draws past its box shows only while some of the box can.
- The narrowed list's layer and order win over an entry's own, so a visual draws in the order of its calls and cannot jump above other elements: for that it uses a child element with its own `Layer`. An entry's own clip narrows the element's further.
- An element's size is its visual's or its children's, whichever is larger, plus padding, so the visual's three size calls speak of the content box.
- **Labels and images draw in the content box;** nine-slices and colour panels cover the whole box, being backgrounds. A game's own visual is given both and chooses.
- **A label draws at the width its height was asked for,** which is a thousandth of a pixel over its box, so the lines drawn are those measured and one layout of the text serves both. `DrawnElement` tells every visual that width, as `MeasuredWidth`. One that does not wrap draws the layout its line was measured with, placed by its first paragraph's direction. Where it has several lines, and room for the widest, it is laid out once more over the whole box, for each paragraph to be aligned its own way.

**Built in:** `Image`, `Image9Sliced`, `Image9SliceTiled`, `Label` and
`ColorPanel`, with params of v1's names.

- Pictures are canvas images made once, not paths. A missing one measures zero, and canvas reports it.
- `Image` keeps `Scale`, `Fit`, `Rotation`, `FlipX`, `Tint` and `Filter`, and takes a sheet frame number. A scale of zero or less is 1. A picture is placed by its box whatever its image's pivot, which canvas's `Assets.ImagePivot` answers. v1's pixel `Frame`, and a nine-slice's insets and hollow centre, are options of the image.
- `Image9SliceTiled` keeps its nine images and its insets, each edge repeating along its side and stretching across. Insets that meet past the box shrink in their ratio, as canvas's sliced corners do, where v1 kept the leading one.
- `ColorPanel` with no colour is white.
- **Minimum:** zero for an image and a colour panel; its corners for a nine-slice, which are no larger than its picture.
- **Label** keeps `WordWrapping`, off by default. A `MaxWidth` on it or around it replaces `WrapWidth`. A wrapping label's minimum is its longest word, a non-wrapping one's its whole line. It carries all of canvas's text: markup, spans, font set and size, language, line height, tracking, colour, alignment, filter and the outline or shadow profile. A size of zero is canvas's default. Icons are canvas's registered names. The block is centred vertically, and start and end follow the paragraph's direction. A label set narrower than its text draws past its box, from its start, its end or both as it is aligned, where it does not wrap, and breaks within words where it does, after each character in a box of no width. One of a size below zero has no size and draws nothing, as in v1.

**Materials and tint.** `Material` (images and fills) and `TextMaterial` (labels)
are inherited down the tree, the zero one set on an element being canvas's default
again. A floating element inherits its anchor's. A replacement `TextMaterial` has to take
canvas's profile argument, or the label is not drawn and canvas reports it. Tint is
canvas's multiply, zero leaving the art as painted.

**Visual states.** `Disabled`, `Active`, `Hovered`, `Pressed`, `Focused`,
`Editing` and the game's own from `UserDefinedBase`, bits of `VisualStateFlags`. A
child is also in its parent's, but a floating element takes none of its anchor's, the
game's own included, and a scrollbar neither its area's `Hovered` nor its `Pressed`. `State(add, remove)` transforms them, and
`StateParams(state, params)` gives any visual a whole set of params for a state,
or for each of several, the last given for one winning. It is called on an element that
shows a visual, and another visual set later takes none of it.
The highest matching state wins, in rising order `Disabled`, `Active`,
`Focused`, `Hovered`, `Pressed`, `Editing`, then the game's. A state never
changes size. Params of another type than the visual's panic where declared.

### Input and state

Settled after a review of the design, before
[ui: pressing and clicking](https://github.com/dvoyni/cog/issues/1021).

- **`libs/ui`'s `Interface`** keeps what lasts between updates: hover, holds, the focus of each window, scroll positions, carets and selections. It is given the trees laid out, in drawing order, each with its window, where it lies in window points and whether it takes a pointer. It names a window by a type of its caller's. Each tree says which screen it is laid out on, since the elements of the trees of one screen are drawn by layer together, while one screen lies over another; and which of its visuals' layers are drawn. It keeps no tree between calls.
- **`ApplyInput`** takes everything since the last update, in the order it happened: pointer moves, presses, releases, the wheel, text and navigation, whose presses and releases are events, never what is held now, so a tap between two updates is not lost. It tests each press and release where it happened, and answers the interactions. It is given the time passed since the last update, by which it tells a double click, all that happened between two updates counting as at one time. A press of an action is told whether it comes again by itself, as a keyboard key's does by the system's repeat, and whether it is such a repeat; any other is repeated by the `Interface`, once an update at most. Where the pointer is now is the last event of each window, read from input's state: a cursor the game moves and a pointer entering a window tell of no move.
- **`SettleFocus`** finds where focus is in the trees just laid out, the game's requests met, and leaves it in a value of its own, since laying out only reads the `Interface`; `TakeFocus` takes it as the trees are exchanged. What focus did as a layout settled is told of first in the next update's interactions.
- **`SettleVisualStates`** puts the trees, just laid out, in the states their input gives them, before they are exchanged with those drawn. A state found for an ID is set on every element with it, and what is inside each is settled anew. It answers the shape the elements give each window's cursor too, as the pointer is tested against the new trees once for both.
- **An element is found by its ID in a table** that a layout fills as it goes, of every element with one, so finding one costs the same in a large tree, and what reads it needs no lock of its own. An element is found by the ID it had as it was laid out.
- **Navigation compares rectangles in window points,** so it goes across cameras of different scale, and stays within a window. A tree on a texture camera takes neither pointer nor focus. One whose window shows nothing for now, as a minimized one, takes no pointer, and what has focus in it keeps it.
- **Text fields.** `ApplyInput` is given the measuring object, as `LayOut` is, for the one call. A field's visual offers the queries a field asks as an optional interface, `TextFieldVisual`, which `TextField` requires of it.
- **What is typed** goes in as characters, and the keyboard's keys as presses and releases, each with what it does in a field, an `EditingAction`, if anything, whether Shift is held, as a press of a button is told too, and a number of its caller's that tells it from the others, zero for none. A press of an action by a key of the keyboard, itself or through the keyboard gamepad, carries that number too, and comes after the key's own press. So a key used up, as one held while editing started and one that ended it are, types nothing, does nothing in a field and presses no action until it is released or pressed anew, and a character is of the key pressed last. A key's press says too whether the key prints or edits. One pressed while a field of its window is edited presses, until it is released, only an action that `ActsWhileTyping`, and none at all where it prints or edits. The keys are let go of as the window loses them, by the releases input makes up.
- **Which key does what is the caller's,** which knows the system: the `Interface` is given actions, and is told by `SetWordJumpToStart` which way words are gone through, and by `SetLineMoveToTextEnd` where a move past the first line or the last goes. A key that does anything in a field types nothing, nor does one that is part of a shortcut, `EditingActionShortcut`, though macOS tells of the letter typed with Command all the same.
- **`SettleTextFields`** puts the fields edited in their state in the trees just laid out, after the other states are settled, as the caret and the selection are measured with the params they choose, and leaves in the trees where each caret and selection lies, whether the caret shows and how far the text is moved. The next `ApplyInput` takes that from the trees it is given, so laying out leaves nothing to exchange. A multi-line field it scrolls by the `ScrollPositions` the tree was laid out by, so `KeepScrollPositions` comes after it. So it does with what `StartEditing` and the calls beside it asked of the trees, which are then asked it no more, a second `ApplyInput` with the same trees included.
- **What is dropped.** What is kept by ID is kept while the element is not declared, but a scroll position of zero, and the caret and selection of a field no longer edited, are dropped then, so IDs made for each item of a list do not grow it.

### Pointer

[pointer input](https://github.com/dvoyni/cog/issues/985)

- The topmost element under the pointer takes it, drawn or not, by layers and clips. The **target** is that element if it has an ID, else its nearest ancestor with one, else nobody. Either way nothing below gets it. An element with a visual on a layer its camera does not take is not there, as it is not drawn; one with no visual is there on any layer.
- `IgnoreHitTest`, on an element reached on the way up before a target, lets the pointer through to what lies beneath, whether the element has an ID or not, so it is never the target itself. A descendant with an ID of its own still is, and an ID it has still answers `Rect`. Layout containers block too, so a full-screen HUD root needs it, and a panel that must block takes an ID.
- A disabled target takes the pointer and reports nothing of its own.
- An update applies input to the last tree laid out, which may never have been drawn. The visual `Hovered` is tested again against the new tree. Each press and release is tested where it happened.
- **A part is a target of its own,** under its element's ID: a scrollbar's track and its thumb are hovered, held and clicked apart from their area and from each other, and look so alone. Elements with one ID are one target part by part. What is inside a part is as what is inside any element, so something in it with an ID is its own target. The part of an area with no ID is none, and the pointer goes to what is around it.
- **Hover.** The target under a window's pointer is hovered unless it is disabled, by where the pointer is after all of an update's input: what it only passed over is not told of, and `In`, `Hover` and `Out` come after the presses and releases, `Out` before the next target's `In`, where v1 put it after. A hold changes none of it. Elements with one ID are one target, and each looks hovered that is not disabled. A pointer gone with its window leaves what it was on.
- Each window has its own pointer, tried against its cameras topmost down. A window with a locked cursor gives ui no pointer, and a tree on a texture camera takes none. A pointer outside its window is over nothing; holds carry on. One the game hides through input's `HiddenPointers` is outside its window, so a press, a release and the wheel are over nothing too, whatever position their events carry.
- **Holds.** A press makes the target hold that button. A release over the same ID is a click. The held element looks `Pressed` even after the pointer leaves it. A hold stays with the ID if the element is not declared again: a drag carries on with the last rectangle the element had, and a release while it is still gone gives no `Click`.
- **Cancel.** A hold lost without a release of the player's ends with `Cancel`: its release made up by input, cursor locked, window closed, the element disabled or its button taken by a drag of content. Every way a hold is lost ends it so, and nothing more comes of its press. An element is disabled where every one with its ID is, found by the input of the update after it was laid out so. A button pressed again was released unseen, and loses its hold before the new one.
- **A hold whose release input [made up](../../input/docs/design.md#made-up-releases) is lost,** one by the mouse or by OK: as the focus is lost or the focused window closed, which loses the mouse's holds of every window, and as a gamepad disconnects. It ends in the place where the release came, so a click before the focus was lost, in the same update, is one. `Interface` is told of each release whether it is made up, and follows no window's focus.
- **What ui follows itself:** which window has the keyboard focus as an update takes its input. Input holds a gamepad's button on as the focus goes from one window to another, and has no events of a stick, so no release of input's, made up or not, tells that what is held presses nothing in the window left. ui then makes up its own, and what it had pressed is lost. Focus that is back by that update has left nothing.
- **Drag.** Opt in with `Draggable`; it starts past `Config.DragThreshold`, by any button, each hold on its own. Only the holding element drags, and a drag is never also a click. Whether it is draggable is settled as it is pressed. The drop target is the target under the pointer, disabled or not, so a dragged item under the pointer needs `IgnoreHitTest`. Movement is handled once an update, and a release past the threshold is a drag even where no update ended with it on: `DragStart`, `DragEnd` and `Up`.
- **Long press.** A hold kept within `Config.DragThreshold` of its press for `Config.LongPressTime` is a long press: `LongPress` is told once, to the hold's target, with the pointer's position, as an update ends or as the button is released, all that happened since the last update counting as at one time. Its release is `Up` and never a click or a double click. Moved past the threshold afterwards it may still drag a `Draggable` target, and moved past it before the time it is none. Zero, the default, turns long presses off, so a game that does not set the time sees nothing change. Every hold of the pointer's may become one, by any button, and NavigationPress's never does: ui does not know which device drives the pointer, so a game sets the time, and the wider threshold a finger wants, as it switches to touch, and clears them as it switches back, through `ElevateInteractions`, from the next update on. On touch a still finger is how a player asks what something is, and only ui makes clicks, so only ui can keep the lift of that question from being one.
- **Double-click** is reported for every element, within `Config.DoubleClickTime`, the second press no further than `Config.DragThreshold` from the first. The time is from press to press, in the same window and by the same button, and any other press between, over nothing included, makes the click after it a first one, as a double click does.
- **Cursor.** `Cursor(shape)` is inherited by children, a floating element's included. ui sets the held element's shape, or else the hovered one's, and restores what the game had asked for. Only the text field declares one by default. The hovered one is the topmost element under the pointer, with an ID or not and disabled or not, in the trees just laid out. While an element holds a button, the shape is its alone, the last it had where it is gone, so one with none shows what the game asked for. What the game asks for meanwhile is what is restored, but for the very shape ui shows, which it cannot tell from its own. The shapes are the library's own, each platform's of its name.
- **Button.** `tree.Button(id, children...)` is a vertical that centres its children and stretches them across, disabled through `State`.
- **Tooltips.** `HoverTracker[ID]` stays as in v1, held by the game and fed the interactions and the time passed. It is the plugin's, as it reads `Interactions`. Fed in `ui.ReactEvent`, it does not trail the pointer by a frame as v1's did. Its `Dwell` and the time passed are durations. A tooltip is `WithFloating`, `IgnoreHitTest` and `StayOnScreen`.

### Interactions

| Kind | When |
|---|---|
| `Down`, `Up` | a press and its release |
| `Click` | a release over the same ID |
| `DoubleClick` | a second click soon after the first |
| `LongPress` | a hold kept still for the long-press time, whose release is no click |
| `In`, `Hover`, `Out` | the pointer arriving, staying each update, the first included, leaving |
| `DragStart` | the update a drag begins, with no movement of its own |
| `Drag` | every update ending with the drag still on, the first included |
| `DragEnd` | a drag's release, followed by `Up` |
| `Cancel` | a hold lost, in place of `Up` and `DragEnd` |
| `FocusIn`, `FocusOut` | focus arriving and leaving |
| `Adjust` | a direction an adjustable element took, with the direction, at its press and at each repeat |
| `Dismiss` | cancel pressed inside an element that keeps focus |
| `EditStart`, `Edit`, `Submit`, `EditEnd` | a text field's editing, `Edit` with the new text |

- A field's are in the order `EditStart`, each `Edit`, `Submit`, `EditEnd`, and come after the `Down` of the press or the `Click` of the OK that starts editing, and before the `FocusOut` of focus moving off. Each change is an `Edit` of its own. They are by no button.
- They are listed in the order they happened. An element disabled under the pointer still gets `Out`, with where the pointer is and the rectangle the element has now, or the last it had.
- A kind of focus carries the pointer's position too, wherever that is. Each carries the ID, the part, the button, the pointer's position and the element's rectangle in the screen's units. A drag's also carry where the press was, the movement since the last report and the drop target's ID; the first `Drag`, or the `DragEnd` where there was none, has all the movement since the press. A `Cancel` carries none of these. A kind no button caused carries `ButtonNone`.
- Buttons are ui's own, numbered as v1's: `ButtonNone` is -1, and `ButtonLeft`, `ButtonRight`, `ButtonMiddle`, `Button4` and `Button5` run from 0, so a button's zero value is the left one.
- A widget with parts, such as a scrollbar and its thumb, takes one ID, and ui adds a part number beside it: `Interaction.Part`, `PartNone` for the element itself, and `PartScrollbarXTrack`, `PartScrollbarXThumb`, `PartScrollbarYTrack` and `PartScrollbarYThumb`. A track or a thumb with an ID of its own panics.
- `ui.Interactions[ID]` changes nothing when read: `All`, which answers a list, as ranging over a sequence an interface answers allocates, `Has(id, kind, button)` answering the latest match, `Clicked(id)`, `IsPointerTaken(window)`, `ScrollPosition(id)`, `Focused(window)`, `FocusInUse()`, `Editing(window)`, `Selection(id)` and `Rect(id)`. `Has` and `Clicked` match an element, not its parts, and a `HoverTracker` counts on no part. `ElevateInteractions` answers its writing side from a write handle, `WriteInteractions[ID]`, with `SetDragThreshold(points)` and `SetLongPressTime(duration)`, which hold from the next update on in place of the `Config`'s.
- **`Selection(id)`** answers where what is selected reaches `from` and `to`, in bytes of the text the last `Edit` told, and whether the field is edited: one that is not has neither. The caret is at `to`, which is before `from` where the player selects backwards, and both are the caret's place where nothing is selected, so a game hands both to `SetSelection` unchanged.
- **Where an element is.** `Rect(id)` answers the rectangle, in its screen's units, of the element with that ID in the last tree laid out, and whether there is one: the whole rectangle, even where clipped or scrolled away, and the first declared's where several share the ID: first in the order of the tree, as v1's declaration order was, a parent before its children, whatever order the calls that make them run in. In `ui.ReactEvent` and `ui.DeclareEvent` that tree is the last update's, so an element declared for the first time is found an update later. A game draws beside an element or flies something to it this way, never from a visual's `Draw`; an ID given for that alone goes with `IgnoreHitTest`.

### Scrolling

[scrolling](https://github.com/dvoyni/cog/issues/986)

- **Any element scrolls,** through `ScrollX` and `ScrollY`, and needs an ID.
- Along an axis it scrolls, its parent still sees its content's size, its minimum is 0 unless the author sets one, its content is never shrunk and only stretched when shorter than the box, and a child's `Rel` is a share of the visible box.
- What lies in the content box moves: children, a label's text, an image's picture. What a visual draws on the whole box stays.
- **Content is clipped** to the area's whole rectangle, to the eye and to the pointer, so it shows over the padding as it scrolls: the children, and what its visual draws in the content box.
- **Wrapping along a scrolled axis** takes the visible box as its room, and what exceeds it scrolls, as does a grid that chooses its own shape. An edge set on an overlay's child counts from the visible box.
- **The visible box is the room of everything in the area,** alignment and stretching across included: what is narrower sits and stretches in it, and what is larger runs past its end. A line across and a grid's cell stay what holds the child in them: a child is shrunk into its line or its cell, and its `Rel` in a grid is of the cell, since neither is the visible box.
- **The content reaches** as far as its children in the layout do, a grid's columns and rows and what the visual asks for, unless `IgnoreVisualSize` drops that: an edge at a child's far side adds nothing. A picture that keeps its ratio is as long as the ratio makes it from the axis not scrolled, and its own size where both are. What overhangs the start, as a negative edge places, is not reached.
- **Rows out of sight are not drawn** ([#1072](https://github.com/dvoyni/cog/issues/1072)): an element whose box lies wholly outside its clip is laid out, hit by nothing and not drawn, as one cut to nothing already was, and the inspection says it is out of sight. canvas culled such rows' entries, so the GPU saw no change: what they cost was their recording, and canvas's merging, sorting and culling of it. Measured on a list of rows of a panel and two labels, 20 in sight, an update and a frame with each row on a panel of its own took 2.7%, 7.0% and 7.9% less at 100, 1,000 and 10,000 rows. Rows with no visual of their own gained nothing, since what is inside one out of sight is cut to nothing. The rest is declaring and laying out every row, about 3.5 µs a row.
- **What a visual draws past its box** is lost with the box: a row's glow reaching into the area from just below it is gone once the row is out of sight. Giving a visual a margin to be drawn by, as canvas's `CullMargin` grows an entry's bounds, was weighed: it is one more thing every visual would say, for art an element as large as it shows as well.
- **What a visual is told of it:** its content box as large as the content and moved, and `ContentClip`, the whole rectangle, where there is more content than shows, to cut what it draws there by. What it draws on the whole box is not cut by it, so one narrowed list serves both. A label that scrolls sideways is measured at its own width.
- A disabled area does not scroll for the player, and the wheel passes up from it; a glide the player set off before stops where it is. The game's `ScrollTo` and `ScrollIntoView` move it all the same, so a log follows its end while its panel is disabled.
- An element that ignores layout, hung directly on the area, stays put and adds nothing to the content.
- **The position** is ui's, kept by ID even while the element is not declared, unless it is zero, within the content with no overscroll. `ScrollPosition(id)` answers it and how far it can go. `tree.ScrollTo(id, position)` jumps; `tree.ScrollIntoView(id)` glides every area around an element just far enough. Both take effect in the same update's layout: the jump is laid out in it, and the glide goes by where it places the element, and moves from the next update on.
- **The wheel** goes from the topmost element under the pointer upwards to the first that scrolls that way and has somewhere to go, measured from where a glide is headed. A vertical wheel moves a sideways scroll area only when nothing under the pointer has anything to scroll vertically. Shift turns it sideways.
- **What "under the pointer" means there:** every area from the topmost element under the pointer upwards, but for the disabled ones, whether at its end or not, so a list at its end in a strip of columns keeps the wheel from the strip, as one around the strip does. Only notches go sideways so: of a touchpad's two axes each has areas of its own.
- The area takes all of a notch, and nothing of one that reaches its end is passed on. One with no ID passes the wheel up, as it stays at its start.
- **Where the wheel is** is where the pointer was as it was turned, as input's event says, and it is turned sideways by the Shift of that event's modifiers, so a pointer moved off and a Shift let go of by the update's end change nothing, and Shift turns the wheel over a window without the focus. Whether the pointer is in its window is followed in the order things happened. `Interface` is told each scroll's place, as it is a press's, and knows of no Shift.
- A notch moves `ScrollStep` and glides over `ScrollGlide`; touchpad points apply at once. ui adds no coasting to either. A wheel over any ui element is ui's.
- **A glide** goes along one axis of one area. It slows down evenly: what is left of its way goes by the square of what is left of its time. Another notch adds to where it is headed and takes `ScrollGlide` anew, and points end it where it is. It goes on while its area is not declared, held within the content once it is. It has no part in the update that sets it off, since the time that update is told of passed before.
- On a camera that is turned or mirrored an area is scrolled along its own axes all the same, a point of the window being as many units as it is along them.
- **`DragScroll`** opts content into dragging by the left button. It takes over a drag from an element inside once past the threshold, which gets `Cancel`; a `Draggable` element and a text field keep their hold. On release it coasts over `ScrollCoast`, stops at the ends, and a press stops it without clicking.
- **What is dragged:** the press goes to what is under it as any does, and beside that begins a drag of content by the areas of `DragScroll` around the topmost element, unless what then holds the button is `Draggable`, as settled at the press, or a text field. It begins from a disabled element, and from one with no ID, too. Nothing holds the button once it is on: what it began on has `Cancel`, looks pressed no more and gives the cursor no shape, and only the position tells of it. From the press on the pointer is ui's.
- **Which area:** the threshold is measured along an axis an area scrolls. The innermost that is past it, not disabled and can move that way from where it is takes the drag and keeps it till the release, along both axes it scrolls. The axis the pointer moved further along is tried before the other, so a flick down a page that starts on a strip, not quite straight, moves the page. Until one takes it the press stays what it was.
- **Content follows the pointer:** on a camera that is turned or mirrored too, what was pressed stays under it, and the first movement is all since the press. Past an end it stays there, and moves as soon as the pointer turns back. A drag ends the area's glides, and while it is on neither a notch nor `ScrollIntoView` glides it; `ScrollTo` and touchpad points do move it.
- **A drag of content is lost** as a hold is, and where its area is disabled, and then ends with no coast.
- **A coast** starts as fast as the pointer moves as the button is released, along each axis, and slows down evenly to a stop in `ScrollCoast`, so it goes half as far as that speed would in the time. The speed is a mean of the pointer's movement in the updates since it first moved, the latest counting the most, so a pointer held still before the release leaves next to none. One that would go less than a point of the window is none, as it would only keep the next press from what it is on.
- **What ends a coast:** an end of the content, which it does not slow down for; a press, by any button, on its area or anything in it, that of a nested area too, which may then drag the content anew; a drag; the wheel along its axis, a notch going on from where the coast has got to; `ScrollTo`; its area disabled. `ScrollIntoView` takes it to be where it would stop, as it does a glide, and glides in its place where that does not show the element. It has no part in the update that sets it off, and goes on while its area is not declared.
- `InstantScroll` turns off glide and coast. The wheel, a scrollbar and `ScrollTo` stop either. Both step on updates.
- **Scrollbars.** `ScrollbarX(track, thumb)` and `ScrollbarY(track, thumb)` take elements the game declares, lie over the content's edge and show only when there is something to scroll. The track's thickness is the bar's; the thumb is at least its own minimum, or as long as the track is thick. Dragging the thumb scrolls in proportion; a press on the track jumps there and drags.
- With two bars, each stops short of the other. The thumb drags with no threshold.
- **Where a bar lies:** at the area's right, or bottom, over its whole length and its padding, so padding there is a gutter. It has no part in any size, and lies over all that the area holds on its layer, given to it before or after. They do not turn scrolling on, and one along an axis that is not scrolled never shows. `track` and `thumb` are `IgnoreLayout`.
- **How thick:** the track as any element is sized, but for a ratio, its shares being of the area's whole box; the thumb as the track's content box unless it is set. **How long:** the thumb is as much of the track's content box as shows of the content, within its maximum and that box. Its minimum, where none is set, is the larger of the track's thickness and what its own content lets it be. Nothing else set on either counts along the bar.
- **A thumb held** stays under the pointer, so past an end it stays there until the pointer is back where it left it, unlike content dragged. It is moved only as the pointer moves along the bar, so what else scrolls the area meanwhile, or lengthens its content, is not undone until then. From the press on no glide of that axis goes on. On the track it is held by its middle from there on. Of areas that share an ID it follows the first's bar.
- **It is a hold,** by the left button, of the part that was pressed: `Down`, `Up`, a `Click` where it is released over the same part, and `Cancel` with every way a hold is lost, the part disabled among them. Nothing else tells of the scrolling. It drags no content, and other buttons held on a part scroll nothing. A press on a bar that stops a coast holds it all the same, and takes no focus and starts and ends no editing.
- **A press that stops a coast reports nothing,** neither `Down` nor `Up`. A press on the area's own ID that `DragScroll` takes over ends in `Cancel`.
- Of areas inside each other, the innermost that can still move that way takes a content drag. A touchpad's two axes are routed separately.
- `ScrollTo` on an area not declared is kept for when it is. Both calls may name what any task's tree declares, and take effect only in `ui.DeclareEvent`'s tasks, as `tree.Add` does. Every `ScrollTo` is applied before the layout, the last call for an ID winning, and every `ScrollIntoView` after it, by what is already placed. A position past the end stands for the end, so following a log's end needs no measuring.
- **`ScrollIntoView` goes by where each area is headed,** so one called in each update goes on gliding and ends when the first would have, and one for what is about to show changes nothing. With `InstantScroll` it moves what is already placed.
- **`ScrollIntoView` goes from the innermost area outwards,** each showing as much of the element as the one inside it does. The element is taken to move as its content does, so one inside what `StayOnScreen` slides may be shown by less.
- **Elements that share an ID share its position,** each within its own content.
- **`libs/ui` is given the positions as it lays out.** They last in `Interface`, which a layout only reads: the caller has a `ScrollPositions` read them (`ReadScrollPositions`), gives that to every tree (`SetScrollPositions`), settles what is left once all are laid out (`PlacedTrees.SettleScrollPositions`), and has `Interface` keep in the exchange what it changed (`KeepScrollPositions`), the glides it set off and stopped included, so that a layout that panics moves nothing, and one that moves nothing costs the exchange nothing.
- A drawn position is a whole pixel unless `FloatingPointPosition` is set; the kept one may be a fraction.

### Focus and navigation

[focus](https://github.com/dvoyni/cog/issues/987)

- **One focus a window.** `tree.ClearFocus()` clears that of the window its tree is seen in, and `tree.Focus(id)` goes to the element with the ID there, or else to the window it is in; several calls are met in their order, trees in registration order. Focus on a tree of a texture camera, and clearing it from one, is reported. `Focusable` elements with an ID can take it; `Button` and `TextField` declare it themselves.
- Nothing is focused until the game focuses an element (`tree.Focus(id)`, `tree.ClearFocus()`), an element that keeps focus inside appears, or the player clicks a text field. While nothing is focused, ui uses none of its bindings.
- A focused element no longer declared, or no longer focusable, passes focus to the nearest focusable one navigation can move onto, by the straight distance between their rectangles. A disabled one keeps it, with its look, but cannot be pressed, and navigation does not move onto one; the game's `Focus` may. Nor does anything focus an element that is not there, its visual on a layer its camera does not take.
- **`KeepFocusInside`:** navigation stays inside, focus moves to the first focusable element or the one marked `FocusFirst`, returns when it goes, and nested ones stack. It does not block the pointer. With nothing focusable inside, the element itself counts as focused, so cancel dismisses it. While it is declared a click outside takes no focus. Of two that appear at once the later declared is the innermost, and one with no ID is reported.
- **Focus keepers,** as these are called, are told apart by ID, window by window, and one appears where the layout before had none of its ID there. The innermost is the one that appeared last; one inside another is further in, whenever the outer one appeared. Inside is inside: a keeper is not inside itself, focusable or not. While one is declared focus is always inside the innermost: an element inside that goes, or is declared outside, passes it to the nearest inside, and a keeper that counts as focused to the first inside as soon as there is one. It is given back to the nearest where what had it is gone, and one that goes from under another leaves focus there, which then gives it back to what had it before both. The game's `Focus` of an element outside, and its `ClearFocus`, say what has focus once the keeper goes, so a menu that asks for focus under a dialog takes none from it. A disabled keeper keeps focus and is not dismissed.
- **Direction** goes by the laid-out rectangles, the nearest that way and preferably in line, with no wrapping; `FocusUp(id)`, `FocusDown`, `FocusLeft` and `FocusRight` name a neighbour. One is in line where its side faces the focused one's: it then starts and ends further that way, and the gap between them counts, or of two as near how far apart the middles are. Only where none is in line does one that lies wholly that way get focus, by the straight distance. A named neighbour that cannot be moved onto is as none, and an element that names itself keeps focus. **Next and previous** go in tree order, wrapping, through the trees in the order they are drawn.
- **`AdjustableX`, `AdjustableY`:** while focused, directions on that axis report `Adjust`, before any neighbour named for them. They do not make an element focusable. A disabled one takes none, and they move focus. A dialog that counts as focused takes them too.
- **OK** acts as a left press and release on the focused element, and clicks only if it is released while the element still has focus. It is a hold of its own beside the pointer's left button: it never drags, gives the cursor no shape, takes no pointer, and is not lost as the cursor locks. One whose gamepad disconnects is lost, as any hold whose release is made up. Its interactions carry the pointer's position, and two soon after each other are a double click, wherever the pointer is. What a minimized window shows nothing of is not pressed. **Cancel** reports `Dismiss` to the innermost element keeping focus inside; outside any, it is the game's. Both act once for each press, and not for a keyboard key's repeats.
- A click, by any button, moves focus only if something already has it, or onto a text field, and only onto the target itself. It is told of after the click. The focused look shows only while ui's bindings were used last, unless `AlwaysShowFocus`: in each window its own, hidden until they are first used there, and hidden again by a pointer button pressed or the pointer moving in the window. `HoverTracker` counts dwell on the focused element while it shows, and on the pointer's otherwise; under `AlwaysShowFocus`, on whichever was used last. A fallback is the pointer's, so the focused element goes before it too.
- **Which was used last** is `Interactions.FocusInUse()`: the element with focus in the window navigation was used in last, and none once a pointer is moved or pressed, in any window. With one window that is while the focused look shows.
- **Focus a click gave a text field goes back,** when its editing ends, to what had it before, nothing included, unless it has moved since or that element is gone. A field navigation reached keeps it.
- **While the focused look is hidden,** the first direction, next, previous or OK only shows it, and what has focus, brought into view, so the player moves and presses nothing unseen, but on a text field being edited, whose caret shows where focus is, they act at once. Cancel and scrolling, by stick or by page, act at once.
- Moving brings the new element into view, as a focus keeper that takes focus does. The right stick scrolls the area around the focus; page up and down move it by a box; a focusable scroll area with nothing focusable inside is scrolled by the directions until its end.
- **Into view** is as `ScrollIntoView` brings it, for the player: a disabled area is not moved, nor does a glide of it go on. It is by the trees the input is applied to, and by where a glide or a coast that is on would end. What a focus keeper gave focus as it was laid out, unless the game's `Focus` says otherwise in the same layout, is brought into view by the next input. A click, focus passing on from what goes, or given back by a keeper, and the game's `Focus` move nothing; a game that focuses what may be out of sight calls `ScrollIntoView` beside it.
- **The area around the focus** is the innermost that can scroll along the axis, each axis on its own: the focused element or what it is in, with an ID, not disabled, and more content than shows. At its end it passes nothing on. The stick moves it at once, ending a glide and a coast of it along that axis, by how far it is pushed past `StickThreshold`, at its end `StickScrollSpeed`. What is pushed as the keyboard focus comes to a window scrolls nothing in it until it is pushed anew.
- **A page** is the visible box's length, glided as a notch is, along Y, or along X where nothing around the focus scrolls along Y. Held, it repeats as a direction does.
- **The directions** scroll a focused area by `ScrollStep`, as a notch does, where focus could move onto nothing inside it and it has somewhere to go from where it is headed. A dialog that counts as focused is scrolled so too.

**Bindings** are in `ui.FocusKeys`, which the game may write at any time.

| Action | Bound by default |
|---|---|
| Directions | d-pad, left stick |
| Press | `KeyGamepadOK` |
| Dismiss | `KeyGamepadCancel` |
| Scroll | right stick |
| Next, previous, page up, page down | nothing |

`FocusKeys` is an interface of reads, `Keys(action)`, `MoveStick()`, `ScrollStick()` and
`Gamepad()`, and `ElevateFocusKeys` answers its writing side from a write handle:
`SetKeys(action, keys...)`, `SetMoveStick(stick)`, `SetScrollStick(stick)` and
`SetGamepad(gamepad)`. A stick is bound whole.

Any gamepad drives ui unless `FocusKeys` names one; a keyboard key bound directly does
all the same. The lists hold single keys, no chords, and no mouse buttons. A held gamepad
direction repeats on ui's timing, a keyboard key bound directly on the system's. A
direction is held until nothing presses it, a d-pad and a stick among what may. What is
held as the keyboard focus leaves its window is let go of there, and presses nothing in
another until it is pressed anew. `libs/ui` takes the actions pressed and released, how
far to scroll and the time passed; the plugin makes them from input.

### Text fields

[text fields](https://github.com/dvoyni/cog/issues/988)

- `tree.TextField(id, params)`, taking a label's `ui.TextParams`, is one line, unless the game's text has breaks of its own, which show; `Multiline` wraps. **The game holds the text,** as `params.Text`: ui reports `Edit` with the new string in the same update. ui keeps the caret and selection by ID, in byte offsets, and lets them go once the field is neither edited nor declared.
- **A field looks as a label does:** font set and size, language, colour, alignment, filter, line height, tracking and the outline or shadow profile, with the inherited `TextMaterial`. The text is plain, so markup and spans are not read, and neither is `WordWrapping`: `Multiline` decides that. `TextStateParams(state, params)` gives a field's text a look for each state, whose `Text` is not read, the text being the field's own.
- **A field's background** is a `Visual` of its own, drawn under its text, selection and caret, over the whole box or the content box as that visual does, with `StateParams` for its states. A click on it is on the field. The text draws in the content box, cut to the whole box where it sticks out, as a scroll area's content is. What is inside the field is drawn over it all, and the field sits on its text's baseline.
- `Mask` shows each character as one rune. `MaxLength` counts characters as the player sees them, and `AllowRunes` filters, both before the game is told. Both hold for `InsertText` too. A placeholder is a child label with `IgnoreHitTest`. No undo and no clipboard; only committed characters arrive.
- **A break of a multi-line field** is a character as any: `MaxLength` counts it and `AllowRunes` is asked of it, as a newline, so a field of digits alone breaks no line, and Enter does nothing there. A masked one wraps the runes it shows, and shows no break.
- **A masked field** shows a line break as one rune too, and its words are those of what it shows, so nothing is told of the text but its length, and two clicks take all of it where the mask is no letter; its lines and its directions are what it shows as well. Every place in it, the caret's among them, is one in the game's text. How a text shows is kept by its tree while each layout comes across it, and which characters a text has follows from the text alone.
  - **A masked text is never laid out** ([canvas: finding a text's characters without laying it out, so a masked field logs none](https://github.com/dvoyni/cog/issues/1077)): canvas reports each character of a text it lays out that no font draws, so a password laid out would reach the log. Where its characters start comes from canvas's `FontLibrary.AppendClusterStarts`, by the same boundaries as a layout's clusters, and a masked field steps through its characters, deletes them and counts them for `MaxLength` by those starts, never asking its visual to step through its text. A masked field that shows asks them once, and a steady one nothing.
- **What is left out.** Of what is inserted the field takes as many whole characters as there is room for once what is selected is gone, and where that is none nothing changes, and what is selected stays. An accent is of the character before it, so a full field takes it. A text declared longer than `MaxLength` stays so, and takes nothing. The rune of a mask, or a length, that cannot be panics; `AllowRunes`' function is called while input is applied.
- The text never sets the field's width. It sets its height. A single line scrolls sideways to keep the caret in view; a multi-line field is a vertical scroll area. The line is moved just far enough from where it was, and no further than its own ends, on whole pixels, and only while it is edited: otherwise it lies as a label's does. Its height is the least the field can be shrunk to, and `IgnoreVisualSize`, which a background of a nine-slice may want, leaves it.
- **A multi-line field** is a scroll area as `ScrollY` makes one, its text being content as its children are: it grows with its lines up to its maximum height, is shrunk below them, and takes a `ScrollbarY`, under which its text wraps unless padding keeps it clear. Its text lies at the top of the content box, whatever height the field has, where one line lies down its middle.
- **Its caret is brought into view** as the player types or moves it, a move that goes nowhere included, as editing starts, and as a text of the game's that came late reaches it: at once, just far enough for its line, ending a glide or a coast of the field along Y. Nothing else does, so the wheel and the scrollbar leave the caret out of sight, where it is not drawn. The areas around the field are not moved.
- **Editing is apart from focus.** It starts with a left press, which places the caret, or with OK on the focused field, at its release, with the caret at the end; `StartEditing` puts it at the end too. It ends on cancel, a click elsewhere, focus moving, or the field being disabled or no longer declared. It survives the window losing focus. The first cancel ends editing; the next reaches a dialog.
- **A click elsewhere** ends editing as it is pressed, by any button, on anything but the field in its window, nothing included, so that focus has gone back before what is clicked takes it. The press that starts editing moves no focus, as the click does, so a field pressed and let go of elsewhere is edited without it. A press in another window ends nothing, and each window has one field edited at most. OK, cancel and the directions act at once on a field edited, whether the focused look shows or not, as its caret shows where it is; and cancel ends editing where nothing has focus too.
- **A field gone while it was edited** gives focus a click gave it back where it took it from, as its editing ending would, and not to the nearest.
- On one line, Enter submits and ends editing, with Shift too. A multi-line field breaks the line, with Shift too, unless `SubmitOnEnter`, when Shift+Enter breaks. A break is a newline typed, told by `Edit`. Enter held breaks again as the system repeats it, and a repeat submits nothing, so letting go of Shift first does not. A gamepad's OK on an edited field ends it, submitting where Enter would, and that press is used up until it is released, so it starts nothing again. A key whose press started the edit types nothing until it is released, its repeats and text included: no key held as editing starts does, whatever started it.
- **What is typed** goes in at the caret, or in place of what is selected, but for control characters and line and paragraph separators. Backspace and Delete, the keys', remove a character as the player sees one, or what is selected, and repeat as the system has it. Of several changes in one update each is made to the one before.
- **Keys** follow the system: word and line jumps by Ctrl on Windows and Linux, Option and Cmd on macOS, Shift extending, select all by the key's label or its US position. Arrows move in reading order, mirrored in a right-to-left paragraph.

  | What | Windows and Linux | macOS |
  |---|---|---|
  | a character | Left, Right | Left, Right |
  | a line | Up, Down | Up, Down |
  | as many lines as show | Page Up, Page Down | Page Up, Page Down |
  | a word | Ctrl+Left, Ctrl+Right | Option+Left, Option+Right |
  | the line's ends | Home, End | Home, End, Cmd+Left, Cmd+Right |
  | the text's ends | Ctrl+Home, Ctrl+End | Cmd+Up, Cmd+Down |
  | removing a word | Ctrl+Backspace, Ctrl+Delete | Option+Backspace, Option+Delete |
  | removing up to the line's start | | Cmd+Backspace |
  | all | Ctrl+A | Cmd+A |
  | ending the editing, as cancel | Escape | Escape |

  - Up and Down go to the place nearest across to where the first of several started, through shorter lines too, until the caret is moved otherwise or typed at. From the first line and the last they go nowhere on Windows and Linux, and to the text's ends on macOS, on one line too.
  - Page Up and Page Down go as Up and Down do, by as many lines as show whole in the content box, one at least, and no further than the first line and the last, on macOS too. On a field of one line they do nothing.
  - Home, End and what goes by them go by lines as they wrap. Behind the last character of a line that wraps with no space, as between ideographs, the caret's place is the next line's first, where End and a press past the line's end put it and where it shows; Up, Down and the page keys go no further than before that character, so Up and Down never skip a line.
  - A word forward ends where the next one starts on Windows, and where one ends elsewhere. One backward ends where a word starts.
  - Left and Right without Shift leave a selection at its side that way. Any other move goes on from the caret. Any deletion removes what is selected alone.
  - The caret shows at the selection's end that moves, and is solid as it is moved.
  - Escape works with no keyboard gamepad. With one, or bound in `FocusKeys`, the press that ends the editing dismisses nothing.
  - What else is held with Ctrl alone, or with Cmd or the Windows key, is a shortcut of the game's or the system's, and types nothing. Ctrl with Alt types, as AltGr may be told so.
  - On macOS Home and End go to the line's ends, though its own fields only scroll, as there is nothing else for them to do.
  - The keypad's arrows, with Num Lock off, do nothing.
- **Pointer:** press places the caret, drag selects, Shift+click extends, double-click takes a word and triple-click a line. A field keeps its own drags.
  - Only the left button does. The caret goes to the place nearest across on the line the pointer is on, in a field not edited yet too, where Shift extends nothing.
  - **A drag** selects from where it was pressed as soon as the pointer moves, with no threshold, and by what the press selected: by words after two clicks, by lines after three. What was pressed stays selected, and the caret is at the end that moves. Movement is handled once an update, and at the release.
  - **Past a side** of the content box the drag goes on by itself, as far in `TextDragScrollTime` as the pointer is past it, at any rate of updates, and the line is moved to keep the caret in view. Along a line that is its left and its right, and in a multi-line field its top and its bottom, from line to line.
  - **It is no drag of the element's:** `DragStart` and the rest are told of a field that is `Draggable` alone, and the release is a click, as any is. It ends with the hold, what is selected then staying so and editing going on where the hold is lost, and with a key that moves the caret or changes the text.
  - **Shift+click** selects from the selection's end the caret is not at, and a drag goes on from there.
  - **Clicks are counted** as a double-click is, at the press, and from the third on each takes the line. A word is that of the character the pointer is inside or, where it is in none, the one before it, as canvas has it.
  - **In a `DragScroll` area** a field keeps the button as a `Draggable` element does. A press that stops a coast places nothing.
- `tree.SetSelection`, `StartEditing`, `StopEditing`, `InsertText` and `DeleteBackward` let a game, or its own on-screen keyboard, drive a field. `InsertText` and `DeleteBackward` act at the end of a field never edited, and the `Edit` they give is in the next update's interactions.
  - All five are done in the order they are called in, the trees in the order they are drawn, as the next update's input begins: after the interactions of the focus moved in the update they are called in, so `Focus` beside `StartEditing` ends nothing, and before what the player does. What a tree is asked is kept in it and taken by the `ApplyInput` given it, as its layout is. A selection alone shows in the update's own layout, so that a game that formats the text and puts the caret where it belongs shows neither without the other.
  - A field is found in the window its caller's tree is seen in, or else in the first that has it. One disabled is neither started nor changed, and neither is one that can have no focus, as of a tree drawn into a texture; nothing is reported.
  - `StartEditing` moves no focus, and leaves a field edited already as it is. `StopEditing` ends the editing in the window its tree is seen in, and focus goes back.
  - `SetSelection(id, from, to)` puts the caret at `to`, before `from` or not. A place past the text's end stands for that, and is kept as the caret's is. One below zero panics.
  - **A field no longer edited keeps its caret and selection** while it is declared, for these calls alone: an editing begins at the end, or where the field is pressed. `SetSelection`, and what changes the text, end a drag that selects, as a key does. One never edited whose selection was not set has its caret at the end of whatever its text is.
  - `InsertText` takes what typing does, no more: control characters are left out, and line breaks but for newlines in a multi-line field, and bytes that are no UTF-8 are U+FFFD.
- **When the game changes the text,** the caret keeps its place. Where the text is shorter the caret is drawn and edits at the text's end, its place kept until the text reaches it or the player moves it, so a game that answers an `Edit` an update late keeps the order typed. An edit starts from the text declared: of two typed before the game answers the first, only the second is kept, so a game answers in `ui.ReactEvent`.
- **While a field is edited,** a keyboard key acts only where it presses what is bound to cancel, next or previous, and neither prints a character nor edits: Tab bound to next moves focus, and Backspace, or a letter, bound to previous deletes, or types. It is so whether the key is bound straight in `FocusKeys` or mapped to what is bound there through the keyboard gamepad, which the game reads too, so what a key does follows the bindings alone and no key is named.
  - **A key prints by its position,** as `input.Key.PrintsCharacter` has it, and edits where the table above has it move the caret or change the text on any system, with anything held with it or nothing, Enter included, and in a field of any kind, so the page keys are held off too in a field of one line, where they do nothing. The modifier keys, Shift, Control, Alt and Super, left and right, edit too, since they change what the others do: a Shift bound to next ends no editing as a capital is typed. So which keys these are is known as the key is pressed, and is the same everywhere. Escape ends editing as a system key does, with nothing bound, and neither prints nor edits.
  - Every other key acts where it is bound to one of the three, whatever is held with it: a function key or Insert bound to next moves focus too.
  - A gamepad's own buttons and sticks do all they are bound to.
- **The keyboard gamepad** is held off by input, which ui tells of the windows a field is edited in, of the gamepad buttons bound to cancel, next and previous, and of the keys that edit. Where `FocusKeys` names one gamepad, and not the keyboard's, no button of the keyboard's is bound, and none stays pressable.
- **ui tells input where the field edited lies,** with `SetArea`, each time it tells input of the window: the field's rectangle mapped through its tree's camera into the window's points, and its caret's distance from the rectangle's left edge, rounded to a whole point, or the empty rect and 0 where no tree seen in the window shows the field. input passes it to the keyboard source where it changed, for the system to place an input method's candidates beside the field.
- **ui tells input** as each update ends, so that what a game says of those windows meanwhile does not stand, and a game that binds anew in an update has the next run go by it, and takes back only what it told itself, so what others edit in another window is theirs to tell. Input goes by it from its next run, so what keys press on the keyboard gamepad in the run editing starts in is pressed still, and released, made up, in the next.
- **The on-screen keyboard** is platform's, and the job that tells input shows it too: in a window where editing starts, beside the caret of the field edited, mapped through its tree's camera into the window's points, or beside the empty rect where no tree seen in the window shows the caret; and it hides it in a window where editing ends. An edit that moves from one field of the window to another in one update, as a click on the next field does, neither hides nor shows it. ui hides it only where it showed it, so one a game shows in another window is the game's, and it keeps nothing of what `Show` answers. A game that edits text without ui shows and hides it through platform's resource itself, as it tells input's `EditedTextFields` itself.
- **The field edited is kept clear of the on-screen keyboard** as the trees are laid out, once their scroll positions are settled and before their states are (`Interface.KeepEditedFieldClear`), with what platform's `OnScreenKeyboard` covers in each window a field is edited in, mapped through the field's tree's camera. Across that area, what lies below its top counts as covered. The scroll areas around the field first scroll it above that, as `ScrollIntoView` has them show it, gliding or at once: an area takes the covered part of its visible box as lying after the field, so a field clear already moves nothing. What still reaches into it once they are where they head, not where they are drawn, so nothing moves while they glide, moves the field's root up by as much, and everything in it is placed anew. A `CoverScreen` root never moves. Laying out anew puts the root back, so nothing is kept: once editing ends, or the keyboard covers nothing, the root lies where it is laid out. The keyboard is read as each layout runs, and tells its area once it is shown, at the end of the update editing starts in, so the field moves in the next.
- **A key held off presses nothing until it is released** and pressed anew, the editing over by then or not. One that ends the editing presses nothing else it is bound to either.
- `Caret(visual, params)`, `CaretWidth(width)` and `Selection(visual, params)`, once for each line. With none, a 1-point caret and a faint selection in the text's colour. The caret blinks every `CaretBlinkTime`, solid while typing, unless `SteadyCaret`. `CaretWidth` is in the screen's units, whatever the caret is drawn with, zero meaning the default, a point of its window, both whole pixels. The caret is as high as its line and stays inside the field. The text's own visual draws the default ones, with the params it draws the text with.
- **The selection lies under the text,** over the background, cut to the whole box as the text is. Text of both directions may take several stretches on a line, each drawn by itself. Its sides are on whole pixels, rounded alike, so that stretches that meet still do.
- **The measuring object** is asked where each character starts in the string and on screen, which is under a point, where words break, which line each is on, which way that reads, the rectangles of a selection, and how high a text that wraps is.
- **What shows the text** is told whether it wraps wherever it is handed a text, so a game's params for a state need not say, and neither does a label's `WordWrapping` count.

### Cameras and screen

[ui on the kernel](https://github.com/dvoyni/cog/issues/984),
[canvas](https://github.com/dvoyni/cog/issues/992)

- **A root's layer is a canvas layer,** numbered as the game's own entries are: `tree.Add(layer, …)` draws on `layer`, and `Layer(n)` counts from there. ui has no setting for layers. Which an interface uses, and how many, is the game's, so this replaces the band of layers ui on the kernel gave each camera: `Add(0, …)` shares layer 0 with whatever else records there.
- **The default camera,** for the trees given none: the main window, one unit to a point from the top left, no clear, keeping canvas's default camera, at the highest order but the one render keeps for itself. It takes every canvas layer from the lowest those trees draw on upward, claiming them, so a game's camera that names no layers leaves them to it, and is drawn after every other camera. It takes the layers above too, so that a game's own entry between two of ui's does not change cameras as a window opens over it. The lowest layer is that of an element with a visual, so a container holding others on a layer of the game's claims none of it. No half-open range reaches the last layer, `math.MaxInt32`, so an element there is on a layer its camera does not take.
- **An element on a layer its tree's camera does not take** is reported and not drawn, so that no other camera shows it at the wrong place. Of the cameras that may claim a layer from one that names none, ui knows its own alone, and asks canvas's `Camera.TakesLayer` among them, so the rule is canvas's ([#1070](https://github.com/dvoyni/cog/issues/1070)).
- **A tree gives another with `SetCamera`,** one a tree; trees giving the same camera share it. ui uses it as the game wrote it, its layers and order included, and writes nothing into it. As on any canvas camera, no layers means every layer, less those another claims, so cameras that split the screen take separate ones. A camera given to a tree and set by the game too draws the entries twice. A game that draws over its interface in other units gives ui a camera of the game's own and orders the two.
- **A camera that is turned, or shows different pixels to a unit on X and Y,** is reported once, and its trees are laid out at the X scale in floating point. So is a mirrored one.
- A camera's view is the screen: what `IgnoreClip` resets to, and where roots are placed and what `StayOnScreen` clamps into, inside its safe area unless a root covers the screen. It is of the window's or the texture's size as the tree is laid out. The main window is the first that platform's window state knows open, in the order they were opened, as canvas's is: the window is the one canvas's `Camera.FindWindow` answers. A sample count canvas does not take panics in `SetCamera`, as `Camera.CheckSampleCount` refuses it. With no window, one of no size or a texture render does not hold, the screen has no size and the tree is not drawn; a camera the game gave is set all the same, for canvas to clear with or report.
- **Roots lie inside the safe area** ([safe area](https://github.com/dvoyni/cog/issues/1197#issuecomment-7439738507)): platform's `WindowManager.SafeArea` of the camera's window, the window less its cutout and visible system bars, mapped through the camera into what it shows, as the rectangle around it, and kept inside its viewport, so each half of a split screen keeps the safe part of its own half. ui reads it as each update is laid out, so a turn that moves the cutout moves the roots in that update's layout, with no event of ui's. The default camera gets it unchanged, a camera into a texture has none, and on desktop it is the whole window, where nothing changes. libs/ui takes it as `tree.SetSafeArea`, in the screen's units, and cuts it to the screen and inward to whole pixels.
- **A root marked `CoverScreen()`** is laid out against the whole screen, for a background or full-bleed art. A game that forgets it sees a background stop short of the edge, which is easy to see, where the other default would put a forgotten button under the notch. On a child it does nothing, a child being placed by its parent. `StayOnScreen` clamps into the room its root was laid out in, so a tooltip near the notch stays clear of it.
- ui's layers must not be in canvas's `RegroupedLayers`.

### Inspection

[inspection](https://github.com/dvoyni/cog/issues/989)

- `Inspector.RequestInspection` asks. ui writes down the trees drawn in the next frame, asks canvas to inspect that same frame, and publishes `ui.InspectedEvent`, during whose jobs `ReadInspection` answers a `ui.Inspection[ID]` with canvas's beside it, which holds render's.
- Each tree: camera, screen, safe area, window, pixels per unit, the update it was laid out in. Each element: rectangle, content box, clip, whether it is out of sight, layer, draw order, active, visual state and type, ID, part, every declared property, the sizes the passes found, its rectangle in window points, its canvas entries, and a scroll area's position and content size. And ui's reports.
- A Go value whose `String` writes an indented tree. `libs/ui` writes the tree's part; the plugin adds camera, window and canvas.
- **The library's part** is `tree.Inspect(reports)`, which answers an `InspectedTree[ID, Material]`: the screen, its safe area and its pixels per unit, the reports its caller hands it, and the elements in the tree's order in one flat list, each with its parent's index and its depth. The plugin adds to it by its own element type beside each, and writes each with the element's own `String`.
- **What was declared** is a field for each setter, absent where it was not called, so a weight of zero is told from none, and is written as the setter's call. Of the visual and its params only the types are named, and of `StateParams` the states.
- **The sizes** are what the visual, the content and the author asked for, what the parent was sized with and the least of each, and what was known before layout. They are in the screen's units, as everything is. Where a visual's height depends on its width, its least height is the one at the width it got.
- **Active** is an element the last layout reached, by the list it made to draw. One that is not has no rectangle or sizes, even where an earlier layout gave it some.
- **An element neither a root nor inside one** is not written down. A scrollbar's track is, after its area's children, with its thumb inside it, each as the part it is, and as not laid out while it does not show.
- The library writes a tree down only when asked to. All one not inspected costs is what a layout would otherwise let go of: the size the content asks for, the height a visual has at its width, and whether a weight was set.
- A frame not inspected pays one check.
- **`Inspector[ID]` is a task parameter,** as `canvas.Assets` and `render.Frame`, which canvas's and render's inspections are asked through, are. It holds a `canvas.Assets` and the read lock of a private state, guarded within, so every lock of it is a read, and asking holds up neither the update nor a frame, as canvas's and render's requests do not.
- **`RequestInspection` asks canvas, which asks render, in the same call,** so the frame inspected is the first to begin after it. One asked for in an update may begin before that update is laid out and show the update before, which the tree's `Update` tells. A request may join one canvas answers with a frame ui had drawn before it was asked: ui, which did not write that frame down, then asks canvas again.
- **One frame, three accounts:** while a request is pending ui writes down every frame it draws, and delivers the one canvas's `InspectedEvent` names, as canvas matches its own to render's. Choosing the frame at the request was weighed: canvas joins one already pending, of a frame ui may have drawn before it was asked.
- **A tree not drawn is written down too,** with `IsVisible` false, and so is one whose elements lie on layers its camera does not take, since why nothing is on screen is what is asked first.
- **An element's canvas entries** are one range of ui's command list, `InspectedEntryRange`: what `CommandList.NextEntry` answers as the element is placed and as the next one is. The library numbers what it draws, in `DrawnElement`'s `DrawOrder`, as it numbers what it writes down.
- **Its rectangle in window points** is found by what takes the pointer's place to the screen, as it was laid out, the rectangle around it where the camera is turned. A texture's tree has none.
- **Its reports** are those logged since the request, all of them in each frame written down. One logged before is not logged again, so it is not there.
- Canvas's inspection is written by its own `String`, as render's is, so ui's writes its trees alone.
- An agent reads it through ui's own capability, `ui_inspection` (*Agent tool*).

### Agent tool

[mcp: canvas and ui snapshots on v2's beats](https://github.com/dvoyni/cog/issues/1088),
on the contract of
[mcp's socket: what a provider binds, where it lives, and a game that lists no mcp](https://github.com/dvoyni/cog/issues/1083),
[mcp on the kernel: how a capability called from outside reaches resources and answers](https://github.com/dvoyni/cog/issues/1084) and
[mcp's server: transport, Config, lifecycle and its own tool](https://github.com/dvoyni/cog/issues/1085)

- **`ui_inspection`** answers ui's inspection of the next frame as text: its trees, with canvas's inspection of that frame, which holds render's. It replaces v1's `ui_layout`. One call answers one moment, so nothing needs pairing.
  - The text is ui's own layer followed by the layers it holds, each under a heading: ui's inspection's `String`, its trees, then canvas's inspection's `String`, then render's, each `String` writing its own layer alone, for agents and tests to read. A game's ID is written as ui's inspection writes it, so no JSON rule is needed for the game's type. The layers are joined by `capability.JoinInspectionLayers`, each under `# <plugin> inspection`, from the `canvas.Inspection` ui's holds, as canvas's `canvas_inspection` joins its two.
  - An agent asks the highest layer it cares about: `ui_inspection` for ui's trees with canvas's inspection of their frame, canvas's `canvas_inspection` for canvas's, and render's `render_inspection` for render's alone.
- **It is a `capability.Func`,** of `plugins/mcp/capability`, named `inspection` and marked `capability.ReadOnly()`, attached in `Init` with `configurator.AttachSocket`. A game that lists no mcp drops the attachment, and one that does gets the tool, which the broker names `ui_inspection` from the plugin that bound it. `capability` imports no protocol SDK, so ui brings none in.
- **Generic over the game's ID type, bound once.** `Plugin[ID]` builds the capability for its own ID type, its tasks reading a `ui.Inspection[ID]`, while its request, its answer, its body and the private resource of its calls waiting name no ID type. A kernel lists ui once, under `PluginName`, so it binds one `ui_inspection`, whatever the ID type.
- **Its request**, `ui.InspectionRequest`, has one optional field, `Path`, absolute and of any name; a relative path answers `Unavailable` before the call arms, so no frame is spent on it. With a path the whole text is written to that file, its directories created and an existing file overwritten, and the inline answer keeps only the beat and the path; without one the whole text is inline. Its description tells the agent to pass a path for a busy frame and search the file. The path is checked and its directories made by `capability.PrepareTextFile` before the call arms, and the file written by `capability.WriteTextFile` on the broker's goroutine once the text has crossed, as canvas's and render's are, a file that cannot be written answering `Unavailable`.
- **No filters and no size cap.** v1's subtree and depth made up for JSON built in the tick and answered inline; ui writes the whole frame down regardless, and v1 had no cap.
- **Its answer** is `capability.InspectionResponse`, in `plugins/mcp/capability`, which all three inspection capabilities share:

  ```go
  type InspectionResponse struct {
  	Tick, InterpolatedTick uint64 // the inspected frame's render beat
  	Path                   string // set when written to a file
  	Text                   string // the plugin's text, when no path
  }
  ```

  - The ticks are those of the `Beat` of the `ui.InspectedEvent` that delivered it. A capture's still shows the same moment when its `interpolatedTick` is this one.
  - Each tree's text names the update it was laid out in, which lines it up with `metronome_time`'s ticks.
  - v1's six window and viewport sizes go: the inspection gives each element's rectangle in window points, the number they existed to work out for a click.
- **It arms and waits,** as a `capability.Func` does: its body publishes an event of ui's own, whose task asks with `Inspector.RequestInspection` and keeps the call's slot in a private resource, and the slot is answered as ui delivers the frame, from `Inspector.ReadInspection` while `ui.InspectedEvent`'s jobs run. The body touches no resource.
- **Joining, not busy.** A call while one is pending joins it, as ui's inspection joins a pending request, so two calls at once share one frame, and v1's `ErrLayoutBusy` goes.
- **Never a frame written down before the call.** The task arming a call keeps, beside its slot, the tick after the last frame ui wrote down, for any request, and only a frame of that tick or later answers it: one ui draws from then on, or is drawing as the call arms, as canvas's call is served. A call that joins a request an earlier frame then serves, written down before the call armed, is left waiting, and the task answering, scheduled beside `InspectedEvent`'s jobs for each inspection delivered, whoever asked for it, asks for another inspection while a call still waits. The text is written once for every call it answers. A call that gave up is dropped when another arms or an inspection is delivered; nothing is scheduled while no call waits and no inspection is delivered, so a game that lists mcp and calls nothing pays nothing per frame.
- **Under pause it needs no step:** an inspection rides the render beat, and ui's trees show the last layout. Only a paused render track holds one back, until it is stepped once.
- **The wait is bounded at v1's 2 s,** answering `Unavailable` with the likely causes: the window minimised, the render track paused with nothing stepping it, or nothing rendering. A kernel shutting down answers as decided for mcp's server: mcp's `Stop` cancels the call's `ctx`, and the agent gets `Unavailable`, the game shutting down.
- **Read-only, with no exception:** it steps nothing, unlike v1's snapshots under pause, and writes only the file it is told to.
- A debug overlay over the inspection stays out, as v1 ruled (*Out of Scope*).

### Mistakes

A mistake the caller can check panics, such as an element given a second parent
or a stale one used. A mistake found while running, such as a root added outside
`ui.DeclareEvent`, a scrolling element with no ID or an element on a layer its
tree's camera does not take, is a report logged once and carried past; the
library hands it to its caller (`tree.AppendReports`) and the plugin logs it. A missing image or font
stays canvas's report.

### What ui needs of others

Nothing that is not built. input has the keyboard, the mouse and gamepads,
`KeyGamepadOK` and `KeyGamepadCancel`, and the keyboard gamepad, which
`input.EditedTextFields` holds off while typing, from
[platform: gamepads](https://github.com/dvoyni/cog/issues/979). platform has the on-screen
keyboard, `platform.OnScreenKeyboard`, from
[platform: the on-screen keyboard](https://github.com/dvoyni/cog/issues/1205).

## v1's calls

There is no compatibility layer.

### Plugin, resources and processing

| v1 | v2 |
|---|---|
| `uiplugin.New()` | `ui.NewPlugin[GameID]()` |
| `ui.Name` | `ui.PluginName` |
| no `Config` | `ui.Config` |
| `ProcessOnUpdate`, producers ordered before it, readers after | ui's own handler, `ui.ReactEvent` and `ui.DeclareEvent` |
| the `*ui.Frame` resource | the `ui.Tree[ID]` task parameter |
| `Frame.Add(layer, roots...)` | `tree.Add(layer, roots...)`, the layer still a canvas layer |
| `Frame.SetMaterial` | dropped: a material on a root covers its tree |
| gfx's viewport as the screen | the tree's camera |
| `Measure(element, available)`, images and text counting zero | `tree.Measure`, counting them |
| `ArmLayoutCmd` with its request and response, `LayoutSnapshot`, `LayoutView`, `ElementView`, `DeclaredView`, `SizeView`, `RectView`, the `ErrLayout…` errors | dropped: `RequestInspection` and `ui.Inspection` |
| `McpProvider` and the `ui_layout` tool | dropped: a later MCP plugin's |

### Elements and containers

| v1 | v2 |
|---|---|
| `Element`, a value whose modifiers return copies | a reference handed out by the tree, one update long, one parent |
| `NewElement()`, `Element{}` | `tree.NewElement()`; the zero `Element` is an empty child |
| `Overlay`, `Horizontal`, `Vertical`, `Grid` | the tree's calls of those names |
| `Spacer()` | `tree.Spacer()`, stretching on both axes |
| `WithFloating(anchor, floating)` | `ui.WithFloating` |
| `Button(ButtonParams{ID, Disabled})` | `tree.Button(id, children...)`, disabled through `State`; `ButtonParams` dropped |
| a button with no ID | `tree.Vertical` |
| `Children(...)` | kept |
| `ChildrenSeq` | dropped: call `Children` in a loop |
| `Layout` and `LayoutNone`, `Horizontal`, `Vertical`, `Grid` | kept |
| `ID` type, hierarchical strings matched by prefix | the game's own type, matched by `==` |
| `UserData`, and what `Has` returned of it | dropped: the ID carries it |
| `Rect` | `m.Rect` |

### Modifiers

| v1 | v2 |
|---|---|
| `ID` | kept |
| `Width`, `Height`, their `Min`, `Max` and `Rel` forms | kept, exact and relative apart |
| `Left`, `Right`, `Top`, `Bottom` and `Rel` | kept; an edge wins over alignment |
| `PivotLeft`, `PivotRight`, `PivotTop`, `PivotBottom` and `Rel` | kept |
| `Padding`, `PaddingRel` and the side forms | kept |
| `Stretch(w)` | `StretchX(w)`, `StretchY(w)` |
| `Shrink(w)`, off unless set | `ShrinkX(w)`, `ShrinkY(w)`, on unless set to 0 |
| `Align` | `AlignX`, `AlignY`, cross axis only |
| `ChildrenAlignment`, `ChildrenArrangement` | `ChildrenAlignmentX`, `ChildrenAlignmentY` |
| `Alignment` values and their `Top`, `Left` aliases | kept, with `AlignSpaceBetween` and `AlignSpaceAround` |
| `Arrangement` and `Arrange…` | dropped into `Alignment` |
| `Gap`, `GapRel` | `GapX`, `GapY` and their `Rel` forms |
| `Wrap`, `Columns`, `Rows`, `Fill` | kept |
| `Layer`, `IgnoreLayout`, `IgnoreClip`, `IgnoreHitTest`, `StayOnScreen` | kept |
| `PreserveAspectRatio` | kept, with `AspectRatio(r)` beside it |
| `State(add, remove)` | kept |
| `Visual(visual, params)` | kept |
| `Material(canvas.MaterialSet)` | `Material`, `TextMaterial` |

New: `IgnoreVisualSize`, `IgnoreChildrenSize`, `StateParams`, `Draggable`,
`Cursor`, the scrolling, focus and text field calls above.

### Visuals

| v1 | v2 |
|---|---|
| `Visual`, `ParamVisual[T]`, `BaselineVisual`, `ParamBaselineVisual[T]` | `DefaultSize` and `Draw`, with optional `MinimumSize`, `HeightForWidth`, `Baseline` |
| `State` given to `Draw` | `Draw`'s narrowed command list, rectangles, state and materials |
| `Image`, `Image9Sliced`, `Image9SliceTiled`, `Label`, `ColorPanel` | the tree's calls of those names |
| `Sprite`, `Text`, `Color`, `Sprite9Sliced`, `Sprite9SliceTiled` pairs | kept, for `Visual(...)` |
| the `Interactive…` visuals, elements and params, `VisualStates[T]` | dropped: `StateParams` |
| `SpriteParams.Path` and other paths | canvas images |
| `SpriteParams.Frame`, `Sprite9SlicedParams.Insets` and `NoCenter` | options of the image; a sheet frame number |
| `SpriteFit` and its values | kept |
| `Insets`, `Sprite9SliceImages` | kept, holding canvas images |
| `Font{Path, Size}` | canvas's font set and size; a size of zero is canvas's default |
| `TextAlignment` and its values | canvas's text alignment |
| `TextParams.WordWrapping` | kept |
| `TextParams.WrapWidth` | dropped: `MaxWidth` |
| `TextParams.Alignment`, `Color` | kept |
| `${path}` icons | canvas's registered `\i:name` |
| tint on canvas v1's ramp | canvas's multiply; values need converting |
| `VisualState`, `VisualDisabled`, `VisualActive`, `VisualHovered`, `VisualPressed`, `VisualUserDefinedBase` | `VisualStateFlags`, `VisualStateFlagDisabled` and so on, with `Focused` and `Editing` |

### Interactions

| v1 | v2 |
|---|---|
| `Interactions.All`, a sequence | kept, answering a list |
| `Has(id, kind, button, consume) (bool, any)` | `Has(id, kind, button)`, answering the interaction; nothing is consumed |
| `Clicked(id)` | kept |
| `Clear` | dropped: declare a full-screen element to swallow input |
| `InteractionClick`, `Hover`, `Down`, `Up`, `In`, `Out` | kept, with the kinds above |
| button numbers 0 to 4, hover −1 | `ButtonLeft` to `Button5` and `ButtonNone`, the same numbers |
| an element's rectangle kept from a visual's `Draw` | `Interactions.Rect(id)` |
| `HoverTracker`: `Update`, `Hovered`, `SetFallbackTooltip`, `FallbackTooltip` | kept |

## Testing Decisions

[testing](https://github.com/dvoyni/cog/issues/990)

A good test drives ui as a game does and asserts what the game or the player can
see: rectangles, interactions and what reached canvas. There are two seams.

- **`libs/ui` with no kernel:** layout, input behaviour, widgets, focus, scrolling, text fields and inspection, with stand-ins for measuring and drawing private to its tests.
- **`plugins/ui/uitest`,** public, built on canvas's harness: it starts canvas, input with `input/headless`'s keyboard, mouse and gamepads, ui and the test's plugins, and fails on any error not expected. It is generic over the ID type, and may be handed a function declaring a screen. Input calls queue; `Step` runs one update and draws one frame. `Click`, hover and drag by ID send real input at the element's middle and **fail if something else would get it**, before the first step, or when it is clipped or scrolled away. It reads layout from the inspection, with `Rect(id)` over it, keeps every update's interactions, reads drawing from canvas's inspection, takes the window's focus away and reads the cursor shape asked for. ui has no pixel tests.

- **Allocation gates,** at both seams: nothing allocated for an unchanged screen, nor while the pointer moves, a drag, glide or coast goes on, focus moves, a field is edited or a caret blinks. Typing is left out. Counts are not checked under `-race`.
  - The plugin's gate runs again with mcp listed and nothing called, and must still answer zero, so the agent tool costs nothing while no agent calls, the inspection's pending check among what it covers ([mcp: how the broker and its providers are tested, and the check by hand](https://github.com/dvoyni/cog/issues/1090)).
- **The agent tool is tested without the broker** (same ticket): `plugins/mcp/capability`'s test helper finds the capability ui bound in a uitest kernel by its plugin and name and calls it with a request, headless, with no SDK or client in ui's tests. mcp's broker and its end-to-end test, in `plugins/mcp/cmd/mcpcheck`, cover the rest.
- **Benchmarks:** declaring, laying out and applying input at about 50, 400 and 4,000 elements, wrapped text, a large grid, scrollbars and text fields among what is laid out, and clicks, a drag of content, a drag of a thumb and the editing of a field among what is applied; one update and frame in the plugin, left alone, with content dragged and with a field edited. Baselines beside each module's docs, compared with `benchstat`; no speed target.
- **v1's tests** of behaviour kept are rewritten in v2's calls, asserting the new result where v2 decided otherwise. The passes prototype's acceptance cases become `libs/ui` tests.
- **Random trees** from a fixed seed: the same result laid out twice, no negative or NaN size, whole pixels, children of a fitting horizontal or vertical inside it.
- Whatever jobs share is tested under `-race`.
- **Prior art:** canvas's `canvastest`, its allocation gate and its benchmark baseline.
- **By hand:** `plugins/ui/cmd/uidemo`, a screen for each feature, in colour panels and the built-in font, its plugin a package beside `main`.

## Out of Scope

- An ECS face of ui.
- Animation: transitions and tweens of elements. Caret blink and smooth scrolling are in.
- Virtualised lists.
- Clipboard, and so copy, cut and paste.
- IME composition: fields take committed characters, and the design leaves room.
- Right-to-left mirroring of layout.
- A default theme, and further widgets such as checkboxes, sliders and dropdowns.
- A compatibility layer for v1's API.
- A debug overlay over the inspection.
- Per-player focus.

## Further Notes

Limits that come with the design:

- A ratio gives a height from a width always, and a width from a height only where the height is known in pass 1. A height changed in pass 3 leaves the width.
- A wrapping vertical's columns are settled in pass 1 and not revisited, so a text that narrows and grows can run past the bottom.
- An image still shrinks where nothing beside it can wrap or shrink.
- A tooltip with no edge across takes its anchor's alignment.
- A Windows touchpad arrives as fractions of a wheel notch, so it glides too. Linux touchpads do not coast.
- canvas's text library leaves two faults in how mixed-direction and tracked right-to-left lines are drawn ([wrap bug](https://github.com/dvoyni/cog/issues/991)).

Measured on the passes prototype, with a stand-in for text: 408 elements declare
in 7.8 µs and lay out in 56 µs, allocating nothing. What each module takes is in
its `docs/benchmarks-baseline.txt`.
