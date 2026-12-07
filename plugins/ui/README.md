# ui

`github.com/dvoyni/cog/plugins/ui` is the plugin that shows a game's
interface: trees of elements the game declares each update, which it sizes,
places and draws through [canvas](../canvas). The layout engine under it is
[libs/ui](../../libs/ui). It imports [kernel](../../kernel),
[libs/m](../../libs/m), libs/ui, canvas, [input](../input),
[metronome](../metronome), [platform](../platform), [render](../render) and
mcp's [capability](../mcp/capability) contract;
its demo also imports [gamepad](../gamepad), [gfx](../gfx),
[platformnative](../platformnative) and [wgpunative](../wgpunative).

## Features

- **Declared each update,** by calls on a tree, so what is on screen follows the
  game's state with nothing to keep in step. Layout is all of libs/ui's.
- **Declarers run together.** Each task has a tree of its own, and the trees are one
  screen, a later task's over an earlier one's.
- **React, then declare.** Two events an update: what reacting changes is declared in
  the same update, with no ordering line of the game's.
- **No camera to set up.** ui's default camera shows the main window, keeps canvas's
  default camera for the game's own layers, and is drawn after every other. A tree
  can be given another camera, into part of a window or a texture.
- **Clear of the notch.** Roots lie inside the window's safe area, through each camera
  and inside each viewport, while one marked `CoverScreen()`, as a background, reaches the
  screen's edges. On desktop nothing changes.
- **Pictures.** Images fitted into their box, turned, mirrored and tinted, and
  nine-slices of one picture or of nine, sized by their art.
- **Materials over a subtree.** One set on a root paints everything inside it.
- **Labels** with all of canvas's text: wrapped at any width, marked up or of spans, with
  icons, languages, font sets and outlines.
- **Your own IDs,** of any comparable type, and your own visuals, with typed params
  and no registration.
- **Pressed and clicked by ID,** the topmost element taking the pointer in each window,
  through any camera, with no hit test of the game's. A click is handled and shown in the
  same update, and no tap between two updates is lost.
- **Hovered by ID,** told of as the pointer arrives, stays and leaves, and looking so in the
  frame that shows it under the pointer, moved there or laid out there.
- **Tooltips after a dwell,** one shown at once after another, for elements under the pointer
  or with focus, whichever was used last, and for what the game draws itself, none ever
  resizing what it hangs on.
- **Scroll areas.** Any element with an ID shows more than fits it, along either axis: it
  grows with its content up to a maximum and then scrolls, and the game moves it, brings what
  is in it into view and reads where it is.
- **Scrolled by the wheel and a touchpad,** the area under the pointer first and what is around
  it at its end. Notches glide, and what is brought into view does.
- **Content dragged and coasting,** where the game asks for it, as on a touch screen, from a
  button in it too, which is then not clicked.
- **Scrollbars** of the game's own elements, in its own art, over the content's edge or in a
  gutter, shown only while there is something to scroll.
- **Dragged and double-clicked by ID,** with the movement and what it is over told in every
  update of the drag, and an end told of every hold, its window's focus lost and its gamepad
  unplugged included.
- **The cursor's shape** over any element, the game's own put back after.
- **Focus moved by gamepad.** The d-pad and stick move each window's focus over the
  laid-out rectangles, and repeat while held, with bindings the game may write at any time.
  While nothing has focus the buttons are the game's. A keyboard plays as a gamepad.
- **Pressed and dismissed by gamepad.** A gamepad's own OK clicks what has focus, told as the
  left button's click, and its cancel tells the innermost dialog.
- **Adjusted and scrolled by gamepad.** A slider is told of the directions it takes for itself,
  what focus moves onto is brought into view, and the right stick scrolls what is around it.
- **Dialogs.** An element that keeps focus inside takes it as it appears, keeps navigation from
  wandering behind it, gives it back once it goes, and stacks.
- **Text fields.** A field shows a text the game holds as a label would, over a visual of the
  game's, and tells of each change in the update it is typed in, with a blinking caret, and of
  Enter or OK submitting it. The keyboard moves the caret and selects as the system's own fields
  have it, and the pointer by a press, a drag, Shift and two or three clicks, in text that reads
  right to left too. A multi-line field wraps, grows with its lines up to a height and then scrolls,
  with a scrollbar if it has one. Focus a click gave it goes back once its editing ends, and typing
  neither navigates nor plays on the keyboard gamepad. While it is edited, platform's on-screen
  keyboard is open, and the field moves clear of what it covers. A field hides a password, is
  limited in its length and its characters, and is driven by a game's own on-screen keyboard.
- **Looks for a state,** such as hovered or disabled or one of the game's own, by one
  call on any visual, and never another size.
- **Drawn at any rate.** Every frame draws the trees last laid out, while the next are
  declared into another set of elements.
- **Inspected as it was drawn.** Any frame can be written down whole: each element as it
  was declared, the sizes layout found, where it is in its window and which canvas entries
  it drew, or that it was out of sight, with canvas's and render's accounts of the same frame.
  An agent reads it as text through `ui_inspection` in a game that lists mcp.
- **Tested in a real kernel,** with a screen in a function, through `uitest`.
- **Zero allocations** for a steady screen, whatever the player does on it but type, which the
  tests assert.

## Shape

- **`Plugin[ID]`**, from `NewPlugin[ID]()`, is ui for elements with IDs of type `ID`.
  **`Config`** is its part of the kernel's config: `TreeElements`,
  `FloatingPointPosition`, `DragThreshold`, `DoubleClickTime`, `LongPressTime`, `ScrollStep`, `ScrollGlide`,
  `ScrollCoast`, `InstantScroll`, `AlwaysShowFocus`, `FocusRepeatDelay`, `FocusRepeatInterval`,
  `StickThreshold`, `StickScrollSpeed`, `CaretBlinkTime`, `SteadyCaret` and
  `TextDragScrollTime`.
- **`ReactEvent`** and **`DeclareEvent`** are the two steps of an update a game takes
  part in. A handler schedules its tasks after their `Ready` and joins them into the
  out dependency it returns.
- **`Tree[ID]`** is the task parameter a task declares through: the constructors
  `NewElement`, `Overlay`, `Horizontal`, `Vertical`, `Grid`, `Spacer`, `Button`, `Visual`,
  `Image`, `Image9Sliced`, `Image9SliceTiled`, `ColorPanel`, `Label` and `TextField`; `Add`,
  `SetCamera`, `Focus`, `ClearFocus`, `ScrollTo`, `ScrollIntoView` and `Measure`; and
  `StartEditing`, `StopEditing`, `SetSelection`, `InsertText` and `DeleteBackward`, which drive a
  text field.
- **`Element[ID]`** is libs/ui's reference to an element, with its setters,
  **`Alignment`**, **`Layout`** and **`CursorShape`** what those of the names take, and
  **`WithFloating`** what hangs one element on another.
- **`Visual[P]`** is a visual of params of type `P`, measured with **`Measurer`**, which
  answers an image's size, slice insets and pivot, and lays text out by `LayOutText`, and
  drawn into a `canvas.CommandList` narrowed to the element, told the **`DrawnElement`**,
  its visual states and its materials in it. **`VisualStateFlags`** are the states, for an
  element's `State` and `StateParams`.
- **`Sprite`**, **`Sprite9Sliced`**, **`Sprite9SliceTiled`**, **`Color`** and **`Text`**
  answer the visuals of an image, a nine-slice, a tiled nine-slice, a colour panel and a
  label, with their **`SpriteParams`** (and its **`SpriteFit`**),
  **`Sprite9SlicedParams`**, **`Sprite9SliceTiledParams`** (with **`Sprite9SliceImages`**
  and **`Insets`**), **`ColorParams`** and **`TextParams`**.
- **`Interactions[ID]`** is the resource of what the player did to the interface, `All`,
  `Has`, `Clicked` and `IsPointerTaken`, of what has focus, `Focused` and `FocusInUse`, of which
  text field is edited, `Editing`, and what is selected in it, `Selection`, of where an element is, `Rect`, and of where a scroll area is,
  `ScrollPosition`. **`ElevateInteractions`** answers its **`WriteInteractions[ID]`**, with
  `SetDragThreshold` and `SetLongPressTime`, by which a game that switches to touch has a hold kept
  still be a long press. An
  **`Interaction[ID]`** tells of its **`InteractionKind`** and **`PointerButton`**, and of the
  **`Part`** of the element it happened to, as a scrollbar's.
- **`HoverTracker[ID]`** is the game's own, fed `Interactions` and the time passed by
  `Update`. It answers what the pointer or focus has rested on for its `Dwell`, `Hovered`, or,
  of what the game says the pointer is on that is no element, by `SetFallbackTooltip`,
  `FallbackTooltip`.
- **`FocusKeys`** is the resource of which keys, buttons and sticks move focus, press, scroll and
  dismiss, read by `Keys`, `MoveStick`, `ScrollStick` and `Gamepad`. **`ElevateFocusKeys`**
  answers its **`WriteFocusKeys`**, with `SetKeys`, `SetMoveStick`, `SetScrollStick` and
  `SetGamepad`. **`NavigationAction`** is what keys are bound to, of which a key does while
  a text field is edited only what `ActsWhileTyping`, and **`Stick`** which stick moves focus or
  scrolls.
- **`Inspector[ID]`** is the task parameter through which a frame is inspected:
  `RequestInspection` asks, and while the jobs of **`InspectedEvent`** run,
  `ReadInspection` answers the **`Inspection[ID]`**, of **`InspectedTree[ID]`** and
  **`InspectedElement[ID]`**, which names its canvas entries by an
  **`InspectedEntryRange`**. **`InspectedDeclaration[ID]`**, **`InspectedLength`**,
  **`InspectedSizes`**, **`InspectedScrollArea`** and **`InspectedEdit`** are libs/ui's.
  **`InspectionRequest`** is `ui_inspection`'s, the read-only capability through which an
  agent reads the next frame's inspection, ui's text followed by canvas's and render's, each
  under a heading, inline or written to a file it names, answered as
  `capability.InspectionResponse`.
- **`Report`** is a mistake ui finds while running, logged once and carried past, its
  **`ReportKind`** naming it for tests.
- **`uitest.Harness[ID]`**, in the `uitest` subpackage, runs ui in a test.
- **`cmd/uidemo`** shows ui by hand, for the [hand check](docs/handcheck.md).

## Kernel surface

- **Resources it installs:** `Handlers` (`Update`, `RecordFrame`, `CollectKey`,
  `CollectText`, `CollectScroll`, `CollectPointerEnter`, `CollectPointerLeave`, `CollectWindowClose`,
  `DeliverInspection`), to order handlers around; `Interactions[ID]`, written as an update
  applies input and as its layout is exchanged with the one drawn, and locked for read while
  it lays out; `FocusKeys`, written by the game alone and locked for read as an update applies
  input and as it ends; a private state of
  what is being declared, which every task with a `Tree` locks for read; one of what
  the player did since the last update; one of the cursor shapes it shows; one of the windows
  it told input a text field is edited in and showed the on-screen keyboard in; one of the
  inspection asked for, locked for read alone, by every task with an `Inspector` and by
  drawing; and one of `ui_inspection`'s calls waiting.
- **Resources it reads from other plugins:** `input.State`, for read, for where a
  pointer and a gamepad's sticks are, and which gamepad is the keyboard's;
  `platform.WindowManager`, for read, for a window's size and scale, and whether it has the focus and its cursor is locked, and for write, as an
  update ends, to set a cursor's shape; `input.EditedTextFields`, for write, as an update ends, to
  hold the keyboard gamepad off in the windows where a text field is edited, but for what the
  bindings have end the editing, and to say where the field edited lies; `platform.OnScreenKeyboard`, for read, as it lays out, for what
  the on-screen keyboard covers, and for write, as an update ends, to show it in a window as
  editing starts there and hide it as editing ends;
  `canvas.FontLibrary`,
  for read, to measure text with; render's, for read through `render.Inventory`, for the size of a
  texture a camera draws
  into; and what `canvas.Assets` locks, for read, for the images. A task with a `Tree`
  locks these too, for read, and one with an `Inspector` what `canvas.Assets` locks.
- **Task parameters it offers:** `Tree[ID]` and `Inspector[ID]`.
- **Tasks it offers:** none, so it has no `Tasks` resource.
- **Events it publishes:** `ReactEvent` and then `DeclareEvent`, inside its handler of
  `metronome.UpdateEvent`; and `InspectedEvent`, once canvas has delivered its inspection of
  a frame ui was asked to inspect.
- **Events it subscribes to:** `metronome.UpdateEvent` (`Handlers.Update`), whose track
  the application declares; `canvas.FrameEvent` (`Handlers.RecordFrame`);
  `canvas.InspectedEvent` (`Handlers.DeliverInspection`); and what the
  player does, `input.KeyEvent` (`Handlers.CollectKey`), `input.TextEvent`
  (`Handlers.CollectText`), `input.ScrollEvent` (`Handlers.CollectScroll`),
  `input.PointerEnterEvent`
  (`Handlers.CollectPointerEnter`), `input.PointerLeaveEvent`
  (`Handlers.CollectPointerLeave`) and `platform.WindowClosedEvent`
  (`Handlers.CollectWindowClose`); and its own private events, among them the one each
  `ui_inspection` call publishes to arm, kept in no `Handlers` field, as no plugin orders
  around them. It processes no input: the application runs
  `ProcessInput`, on the track that runs ui's update, before it.
- **Sockets it declares:** none.
- **Sockets it binds:** mcp's `capability.Socket`, with `ui_inspection`, by
  `BindSocketIfDeclared`, so a kernel that lists no mcp runs without it.

ui is listed after platform, input, render and canvas, and a plugin that takes a `Tree` after
ui.

See [docs/README.md](docs/README.md) for the guide with examples,
[docs/design.md](docs/design.md) for the design and why it is this way, and
[CONTEXT.md](CONTEXT.md) for its words.
