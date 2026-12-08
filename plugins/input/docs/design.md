# input: design

`github.com/dvoyni/cog/plugins/input` is what a player does with a keyboard, a
mouse and gamepads. It declares two sockets that implementing plugins fill,
folds what they report into state and events, and holds no device code: the
host plugin fills the keyboard and mouse, and the
[gamepad plugin](../../gamepad/docs/design.md) the gamepads. A game reads input
alone for all three.

Status: built, with the `input/headless` plugin.
Decided in [platform: gamepads](https://github.com/dvoyni/cog/issues/979), with the keyboard
gamepad and OK and cancel added in
[ui: focus and navigation](https://github.com/dvoyni/cog/issues/987) and hiding
the pointer after it, and a scroll's place and modifiers and the releases input
makes up marked in
[input: a scroll's place and modifiers, and the releases input makes up](https://github.com/dvoyni/cog/issues/1074),
and what typing leaves of the keyboard gamepad told by ui in
[ui: the keys that act while a field is edited follow the bindings](https://github.com/dvoyni/cog/issues/1075).
[Synthetic input](#synthetic-input) and the [Agent tools](#agent-tools) were decided
in [mcp: input's, ecs's and sfx's capabilities on v2](https://github.com/dvoyni/cog/issues/1089):
[`input_state`](#input_state) is built, in
[input: input_state](https://github.com/dvoyni/cog/issues/1112), synthetic
input and [`input_send`](#input_send) for the keyboard and mouse in
[input: input_send for the keyboard and mouse](https://github.com/dvoyni/cog/issues/1113),
and the agent's gamepad and `input_send`'s gamepad steps in
[input: input_send for the Agent gamepad](https://github.com/dvoyni/cog/issues/1114).
Keys, text, the pointer and scroll were built inside
platform, by the decisions each section links, and moved here as they were, but
for what [Names that moved](#names-that-moved) and
[What input learns of windows](#what-input-learns-of-windows) say. The vocabulary
is in [`CONTEXT.md`](../CONTEXT.md).

## Constraints

- **No device code.** input imports the kernel, platform and the standard
  library only, and `plugins/mcp/capability` for its
  [Agent tools](#agent-tools), which imports no protocol library.
- **Pointer-free work,** as the kernel requires: names live in resources.
- **Main thread.** `ProcessInput` is pinned: the layout APIs behind key labels
  and the gamepad backends are asked from it.
- **input depends on platform, never the reverse:** every input event names a
  `platform.Window`, the pointer is kept per window, and losing the focus
  releases keys.

## Shape

| Type | Kind | What it is |
|---|---|---|
| `KeyboardMouseSocket` | optional exclusive socket | Reports the keyboard and mouse changes since the last run, labels keys, and is told where text fields are edited. Bound by host, or in a test by `input/headless`. |
| `GamepadSocket` | optional exclusive socket | Reports the gamepad changes since the last run, and names gamepads. Bound by the gamepad plugin, or in a test by `input/headless`. |
| `Gamepad` | handle | One connected gamepad, from a counter that is never reused. |
| `State` | resource | Input levels as of the last run. |
| `KeyboardGamepad` | resource | The map from keys to the keyboard gamepad's buttons and stick directions, written by the game through `ElevateKeyboardGamepad`. |
| `EditedTextFields` | resource | The windows in which a text field is being edited, what keys press meanwhile and where the field lies, written by ui through `ElevateEditedTextFields`. |
| `HiddenPointers` | resource | The windows whose pointer the game hides. |
| `FingerMice` | resource | The windows whose mouse the game makes act as touch. |
| `PointerKind` | value | Whether a mouse or touch drove a window's pointer. |
| `Change` | value | One raw change a socket reports, pointer-free. |
| `Tasks` | resource | `ProcessInput`. |
| `ProcessInput` | pinned task | Collects the changes, folds them and publishes the events. |

## Running

- **The application schedules `ProcessInput`** right after
  `platform.Tasks.ProcessEvents`, in the same handler, and returns it in the out
  dependency with the pump. input schedules nothing itself, and a kernel that
  wants no input leaves it out. host binds the keyboard and mouse
  always, so a kernel that lists host lists input all the same.
- **One run:**
  1. collect the keyboard and mouse changes, then the gamepads', then what the
     agent queued ([Synthetic input](#synthetic-input));
  2. bring `State` in step with platform's window state and with
     `HiddenPointers`, `FingerMice`, `KeyboardGamepad` and `EditedTextFields`,
     under its write lock: release the keys held when the focused window is
     gone, forget and track the pointers of windows gone and new, put each
     pointer where the pump moved its cursor, hide and show, turn finger mice on
     and off, put the gamepads at rest when no window has
     the focus, and connect, disconnect and release the keyboard gamepad as its
     map and typing say, releasing no key the agent pressed and leaving the
     agent's gamepad as it is;
  3. tell the keyboard and mouse source what changed of the text fields edited
     ([Telling the source of editing](#telling-the-source-of-editing));
  4. fold the changes in the order they arrived, the sources' before the
     agent's;
  5. publish the events of all three, in that order.

  So everything read from the window state comes before the run's changes, and
  what they do counts from it.
- **A plain task function over a private resource,** as platform's pump is: the
  batch's buffers and the window that had the focus are kept in a resource of an
  unexported type.
- **Edges** are of the last run: `JustPressed` and `JustReleased` hold only for
  jobs scheduled after `ProcessInput` in the same publication.

## What input learns of windows

- **Focus changes come from the keyboard and mouse socket,** among its changes
  and in the order they happened, so held keys are released at the right place
  among the presses; `Pump` reports them too, for platform. Folding them
  with the window changes, ahead of every key, would leave a key held when it
  went down in the run that lost the focus.
- **The rest is read from platform's window state:** which windows exist, which
  has the focus, the effective cursor mode, and the cursor position the pump
  last applied, which moves that window's pointer without a motion.
- **Every move of the cursor is seen,** one to the same position included:
  platform answers the position with a count of the moves it has applied to the
  window, and input follows the pointer there when the count is not the one it
  last saw, before the run's changes. A game that moves the cursor to one point
  in every frame reads each frame's motion from that point.
- **A change naming a window platform no longer knows is dropped:** the window
  may have closed between the two tasks. A focus loss is the exception: it still
  releases the keys held.
- **A focused window that goes away releases the keys held,** each with its
  `KeyEvent` naming that window, as a focus loss does: the application may close
  it while a key is down, and no focus loss follows.
  - It is the window that had the focus at the run before, and the releases come
    before any change of the run is folded. So when the window closes, the next
    takes the focus and a key goes down there all in one run, that key stays
    held. A window that closes by itself is no different.
  - The next press of one is no repeat, since a repeat is a press of a key input
    holds.
- **What a focus loss or a window gone releases is the keyboard's and the
  mouse's keys.** A gamepad's are released when no window has the focus, as
  [Gamepads](#gamepads) says. Neither releases a key the agent pressed, as
  [Synthetic input](#synthetic-input) says.
- **Releases on focus loss follow `FocusEvent`,** which platform publishes from
  its own task, ahead of input's.

## State and events

From [Input: events, a state resource, or both, and the event types](https://github.com/dvoyni/cog/issues/640)
and [Scripted input for tests and agents](https://github.com/dvoyni/cog/issues/644).

- **Both.** `State` holds levels and the last run's edges; input events carry
  every change in order. Gameplay polls; UI and text read events.
- **Edges of the last run.** `JustPressed` and `JustReleased` say what went down
  and up during the last `ProcessInput` run, so a tap pressed and released in
  one run shows both. A repeat is no press; a release on focus loss is a
  release. They are correct only for the jobs scheduled after `ProcessInput` in
  the same publication: with several tracks and fixed-step catch-up, a job of
  another track or of a beat that ran none sees the last run's edges again. Such
  a reader folds `KeyEvent`s in its own handler instead.
- **What is global and what is per window:** held keys and key labels are
  global, since there is one keyboard; the pointer position and whether it is
  inside are per window.
- **The zero `Window` reads the only window** in the pointer getters, as it does
  in platform's window state, and panics unless exactly one was known at the
  last run.
- **input folds; sources only report.** A `KeyboardMouseSocket` hands input a
  batch of pointer-free changes each run, and input applies the rules once, for
  every source. A change naming no `Key`, axis or type of its kind panics, and
  so does a gamepad's change from the keyboard and mouse or theirs from a
  gamepad.
- **A kernel without a socket bound** reads nothing of what it reports.

| Event | Carries |
|---|---|
| `KeyEvent` | the focused window, or the one under the pointer for a mouse button; key, pressed, made up, repeat, modifiers, label; the pointer position and kind for mouse buttons |
| `TextEvent` | the focused window; one committed character |
| `PointerMoveEvent` | the window under the pointer, or the one that captured it during a drag; final position and summed delta; the pointer kind; at most one per run per window |
| `ScrollEvent` | the window under the pointer; the amounts, and whether in lines or points; the pointer position and the modifiers |
| `PointerEnterEvent`, `PointerLeaveEvent` | the window; the pointer kind for an enter |
| `LayoutChangedEvent` | no window: key labels were rebuilt |

## Keys

From [Key codes and text input: physical keys, the layout and the IME](https://github.com/dvoyni/cog/issues/641).

- **A `Key` names a physical position,** with US-layout names, as web `code`
  does: `KeyW` is above `KeyS` on every keyboard. Keyboard
  keys and mouse buttons share the one `Key` space, so a binding is a single
  lookup. A `Key` prints as its name and parses back (`"KeyW"`).
- **Back is a key,** `KeyBrowserBack`, web `code`'s `BrowserBack`: Android's
  back, and a keyboard's or a mouse's back where the platform reports it as
  that key. input gives it no meaning; the game does
  ([input and the gogpu plugin: the Android back key is a Key](https://github.com/dvoyni/cog/issues/1151)).
- **Key labels.** `State.Label(key) rune` gives the character the current layout
  prints on a key, unshifted, or 0, and `KeyEvent.Label` the same value, so a
  handler needs no lock. `ProcessInput` asks the socket for every keyboard key's
  on its first run and at each layout change, which the socket reports as a
  change naming no window; the OS layout APIs are bound to a thread. Mouse
  buttons label 0. A key event takes its label at its place in the run.
  `Key.PrintsCharacter` answers by the position alone, the same on every system,
  for what must know at the press whether a key types.
- **A repeat is a press of a keyboard key already held,** which input tells from
  the keys it holds, the same for every source: a source reports the operating
  system's repeats as presses. A mouse button does not repeat.
- **Modifiers:** Shift, Control, Alt, Super, and the Caps Lock and Num Lock
  states, as a bitmask. Left and right modifier keys are separate `Key`s;
  AltGr is `KeyRightAlt` with no Control.
- **Focus loss releases every held key** of the keyboard and mouse, so none
  stays stuck after Alt-Tab: in `Key` order, carrying only the lock states for
  modifiers, a mouse button's with the window's pointer position. A key the
  agent pressed is the exception, held until the agent releases it
  ([Synthetic input](#synthetic-input)). A release of a key not held is dropped,
  so every published release follows a published press.
- **Text is not keys.** `TextEvent` carries one committed character, after the
  layout, dead keys and the IME, in order with the key events, which no key's
  label need match. The state holds no text. IME composition is out of scope.
  Text is typed while a text field is edited: a source may keep the system's
  text input off otherwise, as host's does
  ([Telling the source of editing](#telling-the-source-of-editing)).

## Made-up releases

From [input: a scroll's place and modifiers, and the releases input makes up](https://github.com/dvoyni/cog/issues/1074).

- **`KeyEvent.MadeUp` marks a release no source reported,** which input makes so
  that nothing stays held: the player may hold the key still, and did not let go
  of it there. What acts on a release, as a click does, does nothing on such a
  one; what only asks whether the key is down treats it as any.
- **They are:**
  - every key's and mouse button's as the focus is lost or the focused window
    goes away;
  - a gamepad button's as the gamepad disconnects, or another takes its slot,
    and as no window has the focus;
  - a keyboard gamepad button's as the key that holds it is released so, as that
    key is no longer mapped to it, or as typing holds it off;
  - a touch's `KeyMouseLeft` as the system cancels the touch.

  OK's and cancel's are made up where those of the buttons that mean them are.
- **None is made up for a key or button the agent pressed** as the focus is
  lost, the focused window goes away or no window has the focus: only the
  agent's own release ends it, as [Synthetic input](#synthetic-input) says.
  The player's keys keep these rules.
- **A release a source reports is never one.** One reported before the change
  that would have made it up, in the same run, is the player's, and so is the
  last of two keys on one button, the other unmapped before.
- **`State` does not tell them apart:** `JustReleased` answers for both, and who
  must tell reads `KeyEvent`s.

## The pointer

- **Each window keeps its pointer:** its last position, in window space, and
  whether it is inside. Entering sets both, from the position the enter carries;
  leaving keeps the position. A window gone takes its pointer with it.
- **Moves coalesce.** A run's moves in one window become one `PointerMoveEvent`,
  in the place of the last, with the final position and the motions summed.
  input takes each motion from the positions, from the last one the window saw;
  the first move in a window the pointer did not enter has none.
- **While platform's cursor is locked** in the window, the position stays and
  the motion is the one the mouse reports.
- **Scrolls** say whether they count lines or window-space points, and do not
  coalesce. Each carries where the pointer was, which may be elsewhere by the end
  of the run, and the modifiers in force, as the system tells them: a window is
  scrolled without the focus, and then no key of it, a Shift included, is
  reported. A scroll moves no pointer, as a mouse button does not.

## Gamepad keys

- **Gamepad buttons are `Key`s,** beside keyboard keys and mouse buttons, so a
  binding stays one lookup: `KeyGamepadSouth`, `East`, `West`, `North`,
  `LeftShoulder`, `RightShoulder`, `LeftTrigger`, `RightTrigger`, `Back`,
  `Start`, `LeftStick`, `RightStick`, `DpadUp`, `DpadDown`, `DpadLeft`,
  `DpadRight`, `Guide`. They are named by position: South is A on an Xbox
  gamepad, Cross on a PlayStation one, B on a Nintendo one. They print and parse
  as other keys do, and have no label.
- **`IsHeld`, `JustPressed` and `JustReleased` answer for any gamepad:** every
  gamepad's presses count, so a tap on one while another holds the button
  answers `JustReleased` while `IsHeld` still answers true.
- **`KeyEvent` carries the `Gamepad`** that pressed, zero for the keyboard and
  mouse. A gamepad's names the focused window, as every key event does, zero in
  a run with no window, and carries no modifiers, label or position. No gamepad
  button repeats.
- **OK and cancel are keys of their own.** `KeyGamepadOK` and `KeyGamepadCancel`
  are held along with the button that means yes or no on that gamepad: East and
  South on a Switch gamepad, South and East on every other. So a game binds them
  where it means yes or no, and a positional key where it means a place, and one
  binding covers a Switch and an Xbox gamepad at once. One press of such a
  button is two keys, so a screen that lists every pressed key sees both. The
  positional key's event is first. A source never reports them.

## The keyboard gamepad

A keyboard that plays as a gamepad does, so a game, and ui, bind gamepad buttons
alone.

- **input presents it.** The game writes `KeyboardGamepad`, a map from keys to
  gamepad buttons and stick directions, one key to one of either. While the map
  holds anything, a gamepad of the type keyboard, named "Keyboard", is connected,
  and presses those as the keys go down.
- **A key is the keyboard's or a mouse button.** What a mouse button presses names
  the focused window, as every gamepad's does, not the one under the pointer.
- **It is written through `ElevateKeyboardGamepad`,** which answers the writing
  side from a write handle alone, and `EditedTextFields` through its own, so a
  job holding a read lock writes neither.
- **It adds no delay:** input presses its buttons in the run that folds the keys.
  v1's keyboard gamepad was fed by the game itself, which here would bring every
  press one run late.
- **Its OK is South** and its cancel East.
- **The keys are still keys:** each publishes its own `KeyEvent` too, before its
  button's.
- **Rebinding is a write to the map.** What is no longer mapped is released in
  the next run. A key held as it is mapped presses nothing until it is pressed
  again, so the key a player presses to bind it does not press what it is bound
  to.
- **Stick directions** are `LeftStickUp`, `LeftStickDown`, `LeftStickLeft`,
  `LeftStickRight` and the right stick's. Two at once make a diagonal, both axes
  at their ends, and opposite ones cancel out. A mapped trigger moves its axis too, since a trigger
  is both.
- **Two keys on one button** hold it until the last is released.
- **OK and cancel cannot be mapped:** they follow South and East, and mapping to
  them panics.
- **Its buttons and axes follow its keys when the focus is lost,** which releases
  each key and then what it pressed.
- **Typing holds it off.** While ui says a text field of the focused window is
  being edited, by writing a resource of its own, `EditedTextFields`, which holds
  the windows and which a game replacing the map does not wipe, a keyboard key
  presses nothing, for the game as for ui, unless all three hold: it is mapped to a button ui said is pressable meanwhile, it prints
  no character, and ui did not say it edits. So input names no key in this. A
  button a key was holding is released as editing starts, unless the key may press
  it still, and a key that went down while held off presses nothing until it is
  released, so the Enter that submits a field does not go on to press South.
  ([ui: text fields](https://github.com/dvoyni/cog/issues/988))
  - **What is pressable is told beside the edited window,** by
    `SetPressableButtons`, and the keys that edit by `SetEditingKeys`. Both are the
    window's, forgotten as it is edited no more, and panic where it is not edited.
    OK and cancel may be among the buttons, standing for South and East, which keys
    are mapped to. A stick direction is never pressable.
  - **A key prints by its position,** which `Key.PrintsCharacter` answers: letters,
    digits, the space bar, punctuation, the keypad but its Enter, and a key no
    source could place. A label would say more of the layout, but not every system
    knows the labels, and text comes after the press. So the keypad's keys print
    with Num Lock off too. Shift, the function keys and Insert print nothing and
    press what is pressable, unless they are among the keys that edit, as ui has
    the modifier keys.
  - **A game that edits its own text, with no ui, writes `EditedTextFields`
    itself.** Until
    [ui: the keys that act while a field is edited follow the bindings](https://github.com/dvoyni/cog/issues/1075)
    input left such a game Escape and Tab, whatever they were mapped to, and held
    every other key off. Now `SetEdited` alone holds every keyboard key off, those
    two with them, and a game that ends its editing by a button says which one
    stays pressable, and which of its keys edit. It may read `KeyEvent`s instead, as
    the keys' own are published as ever.

## Telling the source of editing

The keyboard source is told, window by window, when a text field starts or stops
being edited, and where the field is, so that it can follow the editing with the
system's text input: turn it on only meanwhile, so an input method never catches
gameplay keys, and place the input method's candidates by the field.
([the decision](https://github.com/dvoyni/cog/issues/1191))

- **`KeyboardMouseSocket.SetEdited(window, edited)`** is named after the term
  edited text field. `ProcessInput` calls it on the main thread whenever a window
  enters or leaves `EditedTextFields`, as it stands at the run, after the windows
  that closed were taken out of it, so a window closing while edited is told as
  well, and the source may know it no more. A window edited no more and edited
  again between two runs is told nothing.
- **`WriteEditedTextFields.SetArea(window, area, cursor)`** sets where the field
  lies, its rect in window space and its cursor's distance from the rect's left
  edge, which `ProcessInput` passes to the source by
  **`KeyboardMouseSocket.SetEditedArea`**: after `SetEdited`'s true where an area
  was set, and again each time it changes. Like the pressable buttons it is the
  window's, forgotten as it is edited no more. ui sets it from the field edited.
- **What the source does with it** is its own: host's turns the
  system's text input on and off and places the input method's candidates by
  the area, as [host's design](../../host/docs/design.md#input)
  says.

## Hiding the pointer

A game takes the pointer out of play, as it does while a gamepad is played, so
that nothing stays hovered under a pointer the player cannot see, and still
learns that the mouse moved, to bring it back. v1 had this.

- **The game writes `HiddenPointers`,** the windows whose pointer is hidden,
  with `SetHidden(window, hidden)`; the next run applies it, and takes out the
  windows that have closed.
- **A hidden pointer is outside its window.** `IsPointerInside` answers false,
  hiding it publishes `PointerLeaveEvent`, and no pointer event follows while it
  is hidden. Shown again inside its window, it enters it with a
  `PointerEnterEvent`.
- **The mouse is still followed.** `PointerPosition` answers where it is.
  Buttons and scrolling are reported as before, a button's event with its
  position, so whoever hit-tests asks whether the pointer is inside.
- **It is not the cursor,** which is platform's to hide: a game that hides the
  system's cursor and draws its own keeps its pointer.

## Touch

From [gogpu plugin and input: the first finger drives its window's pointer, entering as it touches and leaving as it lifts, and the pointer's kind is told](https://github.com/dvoyni/cog/issues/1150),
as [feuds-26#209](https://github.com/dvoyni/feuds-26/issues/209) decided.

- **A finger or a stylus drives the window's existing pointer** as its left
  button; input keeps no state or events per finger. The source reports the
  touch's down as `ChangePointerEnter` and then `KeyMouseLeft`'s press, its
  moves, and its lift as the release and then `ChangePointerLeave`, each with
  `PointerKindTouch` in `Change.PointerKind`. input folds them as a finger
  mouse's: the pointer is in only while the finger is down, so ui hovers
  nothing between touches.
- **Only the first finger counts,** the one down while no other was, which the
  source alone can tell: it drops the others. One still down as the first lifts
  does not take over; a new touch is needed.
- **A cancelled touch,** one a system gesture takes, is reported as its leave
  alone. A touch's leave while its finger is down makes up the release first,
  so ui loses the hold without a click and ends any drag; a mouse's leave with
  its button held releases nothing.
- **A mouse is a mouse,** a USB or Bluetooth one on a phone, with its hover
  moves, among them. Gestures a source derives, as pinch and pan, stay unused.

## A finger mouse

A game with a touch mode builds and judges it on the desktop and through an
agent before it runs on a phone. The mouse then acts as touch in input's own
terms, rather than the game faking it with a hidden pointer, whose presses count
as outside, and an agent needs no touch steps of its own.

- **The game writes `FingerMice`,** the windows whose mouse is a finger mouse,
  with `SetFingerMouse(window, on)`; the next run applies it, and takes out the
  windows that have closed.
- **The pointer is in only while the finger is down,** `KeyMouseLeft` held: its
  press enters the pointer at the press's position, then presses, and its
  release, a made-up one included, releases, then leaves. With the finger up the
  pointer is out of play, as a hidden one is: moves publish nothing and
  `PointerPosition` follows the mouse.
- **Only the left button is a finger.** The right and middle buttons and the
  wheel are as a mouse's.
- **Its kind is touch.** `PointerEnterEvent`, `PointerMoveEvent` and a mouse
  button's `KeyEvent` carry `PointerKindTouch`, and `State.PointerKind` answers
  the kind that drove the pointer last: the mouse's elsewhere.
- **Turning it on** with the button up makes the pointer leave, and with
  `KeyMouseLeft` held over the window puts the finger down. **Turning it off**
  puts the pointer back at the mouse, entering when the mouse is over the
  window.
- **An agent taps with no steps of its own.** `input_send`'s mouse is folded the
  same way, so `move`, `key_down` and `key_up` of `KeyMouseLeft` are a tap.

## Gamepads

- **The handle.** input gives each connection a new `Gamepad`, so one unplugged
  and plugged back in is a new gamepad and the game decides whose it is. The
  zero `Gamepad` means any.
- **The socket speaks in slots.** Its changes report a gamepad connected, with
  its `GamepadType`, or disconnected, a button, or an axis, each with the slot.
  input asks it for the name of a slot as it folds the connection, since a
  change carries no string. A change naming a slot with no gamepad is dropped,
  and a connection in a slot that has one disconnects that one first: two
  devices that had one slot between two runs are a disconnection and a
  connection, which the socket reports as such.
- **Events:** `GamepadConnectedEvent{Gamepad, Type}` and
  `GamepadDisconnectedEvent{Gamepad}`, naming no window. A disconnection first
  releases every held button, each with its made-up `KeyEvent`, and puts the axes at
  rest. Its edges are answered for the rest of that run, as the releases'
  `KeyEvent`s name it, and nothing else of it is. Gamepads already plugged in are
  reported on the first run.
- **Axes are state only,** with no event: a held stick changes every run.
  `GamepadAxisLeftX`, `LeftY`, `RightX`, `RightY` run from -1 to 1, left and up
  negative; `GamepadAxisLeftTrigger`, `RightTrigger` from 0 to 1. Values are raw
  `float32`s with no dead zone, which is the game's to choose. A trigger is both
  an axis and a button. A `GamepadAxis` prints as its name and parses back
  (`"GamepadAxisLeftX"`), as a `Key` does, so the agent's steps name it.
- **`GamepadType`** says what is printed on the buttons: Xbox, PlayStation,
  Switch, Steam Deck, keyboard or unknown. Keyboard is the keyboard gamepad's
  alone, whose button hints are the game's mapped keys.
- **`State` answers:** `Gamepads`, `IsGamepadConnected`, `GamepadName`,
  `GamepadType`, `IsGamepadHeld`, `GamepadJustPressed`, `GamepadJustReleased`
  and `GamepadAxis`. Given the zero `Gamepad`, connected is whether any is, the
  held and edge answers are of any, an axis is the value furthest from rest, and
  the name and type are empty and unknown.
- **Focus.** While no window has the focus, gamepad buttons are released and
  axes read at rest: some systems keep reporting to a program in the background.
  It is asked of the window state, once a run, so the focus moving from one
  window to another releases nothing. Each release names the window that had the
  focus at the run before, and comes before any change of the run is folded.
  A run with no window at all is left alone. When the focus returns, the axes
  show their positions at once, and a button still held stays released until it
  is pressed again. The keyboard gamepad is exempt: its keys are released by the
  keyboard's own rules. So is the agent's gamepad, whose buttons only the agent
  releases and whose axes stay where the agent put them
  ([Synthetic input](#synthetic-input)).

## Synthetic input

From [mcp: input's, ecs's and sfx's capabilities on v2](https://github.com/dvoyni/cog/issues/1089).
*Synthetic input* is the input an agent sends, as
[mcp's glossary](../../mcp/CONTEXT.md) defines it: v1's, carried over.

- **It enters through a queue of input's own,** private, which
  [`input_send`](#input_send) fills. Each `ProcessInput` run folds it after the
  bound sources' own changes, and works out repeats and made-up releases for it
  as for any source's.
  - A call reaches the queue as `capability.Func`'s design has it: its body
    publishes a private event carrying its slot, whose task queues the call
    under the queue's write lock, resolving the window each step acts in from
    platform's window state as it does.
  - A run folds the steps of each queued call that are due, in the order the
    calls came, each up to its next delay. The steps after a delay fall due
    once it has passed, counted from the run that folded the steps before it,
    so a delay of 0 still puts them in a later run.
  - A call is answered by the run that folds its last steps, or, when it ends
    in a delay, by the first run after the delay has passed. A call that gave
    up is dropped at the next run, the steps it had not reached unfolded.
- **It acts as a player's would.** A key goes to the focused window, and a mouse
  button to the window whose pointer is inside, at its position; either goes to
  the step's window when there is none. Text is typed in the focused window, or
  the step's. A `move` or `move_by` into a window whose pointer is not inside
  enters it, after the leave of the window it was inside, as a player's mouse
  does, so a click there hits what a player's would. A window that closes once
  the call is queued drops the steps acting in it, as a source's changes in it
  are dropped.
- **Nothing marks it,** as in v1: no change, event or answer of `State` says
  which input was the agent's, so the game reacts to it as to a player's. The
  player's input and the agent's arrive together.
- **No socket carries it.** Wrapping the sockets was rejected, since a game with
  no gamepad plugin would have no gamepad to wrap, and so was this design's
  earlier plan of a plugin binding `KeyboardMouseSocket` in the window plugin's place, which
  would shut the player out.
- **A key or button the agent pressed outlasts the focus.** input makes up no
  release for it as the focus goes, and only the agent's own release ends it, as
  v1's held keys did: an agent drives the game while its own window, not the
  game's, has the focus, so otherwise every key and gamepad button it held would
  be undone at once. The player's keys keep the focus rules. The focused window
  going away counts as a focus loss here, as everywhere in input.
- **The agent's gamepad** connects on the first gamepad step, in a slot of
  input's own, named "Agent", of `GamepadTypeUnknown`, as v1's synthetic
  gamepad was. There is one, and it never disconnects. It is a gamepad as a
  source's is, with its own `Gamepad` and connection event, but its whole state
  is exempt from the focus rules: while no window has the focus, its buttons
  stay held and its axes stay where the agent put them, and the agent still
  presses its buttons, their `KeyEvent`s naming no window. Its slot is no
  `GamepadSocket`'s: `input_state` answers 0 for it, as for the keyboard
  gamepad, and a source's gamepad in slot 0 is another. Its type's OK is
  South and its cancel East, as on every type but Switch.
- **Modifiers are worked out from every key held,** as v1 did: each change the
  agent sends carries those of the modifier keys held as it is folded, the
  player's and the agent's together, with the lock states as the sources last
  reported them.

## Agent tools

From [mcp: input's, ecs's and sfx's capabilities on v2](https://github.com/dvoyni/cog/issues/1089),
on the contract of
[mcp's socket](https://github.com/dvoyni/cog/issues/1083) and
[mcp on the kernel](https://github.com/dvoyni/cog/issues/1084). v1's two tools
carry over, `input_send` to act and `input_state` to look, as v1's
[`_legacy/bundles/input/docs/specs/mcp.md`](https://github.com/dvoyni/cog/blob/v1-final/_legacy/bundles/input/docs/specs/mcp.md) gives them but for what follows.

- **input binds each** of `plugins/mcp/capability` with
  `AttachSocket`, so a game that does not list mcp runs without them,
  and the broker names them `input_` for the plugin that bound them.

### `input_send`

- **A `capability.Func`,** since it waits between batches, and not read-only:
  it changes the game.
- **The request is v1's flat list of steps,** applied in order, of ten kinds:
  `key_down`, `key_up`, `move`, `move_by`, `scroll`, `text`, `delay`,
  `gamepad_down`, `gamepad_up` and `gamepad_axis`.
- **Keys by input's own names,** `KeyW`, `KeyMouseLeft`, as `Key.MarshalText`
  writes them, so the schema refuses a name no `Key` has.
- **Gamepad steps name a button by its key name,** `KeyGamepadSouth`, and an
  axis by its own, `GamepadAxisLeftX`, which `GamepadAxis` writes and parses as
  a `Key` does (see [Gamepads](#gamepads)). They take no slot: they all press
  and move the agent's one gamepad. As v1's, `gamepad_down` and `gamepad_up`
  take a `button`, and `gamepad_axis` an `axis` and a `value`, where the axis
  stays until the agent moves it again. A press of a button held, or a release
  of one not held, does nothing, as a source's does. `KeyGamepadOK` and
  `KeyGamepadCancel` are no buttons to press: they are held along with the
  button that means them, as for any gamepad.
- **Pointer and scroll steps take an optional `window`,** by title. Left out,
  it is the main window: the first opened of those still open, as canvas
  defines it, read from platform's `WindowManager.FirstOpenWindow` as canvas
  and render's `render_capture` read it. A title no open window
  has, or that more than one has, answers `Unavailable`, listing the open
  windows' titles and sizes, as `render_capture`'s does, and so does any step
  but a delay while no window is open. Titles are resolved as the call is
  queued, before any of its steps is folded. Positions are in that
  window's points, as the pointer is kept, which ui's inspection already gives
  each element.
- **A `scroll` carries `dx` and `dy`** in window points, and an optional
  `lines` that makes them count lines, as a source's scroll change and
  `ScrollEvent` carry them.
- **Each change's modifiers are worked out from every key held,** as
  [Synthetic input](#synthetic-input) says.
- **Steps with no `delay` between them land in one run.** A `delay` is
  wall-clock milliseconds, and while the game is paused it separates nothing,
  as in v1: the call waits for `ProcessInput` to run, and a game that runs
  none while paused folds its batches in the first run after.
- **v1's caps:** 256 steps, and 10 s of delays in all.
- **A request is applied whole or refused.** Its caps and its steps, an unknown
  kind among them, a key of no keyboard or mouse, a button of no gamepad, OK
  and cancel among them, an axis there is none of, a value beyond its axis's
  range, -1 to 1 for a stick and 0 to 1 for a trigger, and a negative delay,
  are checked in the body before anything is published, its titles as it is
  queued, and a refusal answers `Unavailable`. A `gamepad_axis` that names no
  axis moves `GamepadAxisLeftX`, the zero one, as JSON leaves no way to tell
  the two apart.
- **The first gamepad step connects the agent's gamepad,** "Agent", as
  [Synthetic input](#synthetic-input) says.
- **It answers once its last batch is folded,** with the state below as that
  run left it.

### `input_state`

- **A read-only `capability.Task`:** it reads input's state and changes
  nothing, so an agent asks what is held without pressing anything.

### What both answer

- **The same state:** the keys held, those the agent pressed marked; the
  modifiers; each window's pointer position and whether it is inside; and each
  gamepad's slot, name, type, buttons held and axes.
- **input reads its own state** for it, so `State`'s lack of a list of the keys
  held is no obstacle.
- **In input's own names,** as the steps name what they press: a key as
  `Key.MarshalText` writes it, `KeyW`, a gamepad's axis as
  `GamepadAxis.MarshalText` writes it, `GamepadAxisLeftX`, its type and the
  modifiers by their constants' names, `GamepadTypeXbox`, `ModifierShift`, and
  a window by its title. The modifiers are those of the
  modifier keys held, as [Synthetic input](#synthetic-input) works them out, and
  the lock states as the sources last reported them. Every axis is answered,
  at rest or not, and each list is empty, never absent, when it holds nothing.

## Names that moved

| In platform before | In input |
|---|---|
| `InputSourceSocket` | `KeyboardMouseSocket` |
| `InputState` | `State` |
| `InputChange` | `Change`; platform's window seam gets `platform.WindowChange` |

`Key`, `Modifiers`, `KeyEvent`, `TextEvent`, `PointerMoveEvent`, `ScrollEvent`,
`PointerEnterEvent`, `PointerLeaveEvent` and `LayoutChangedEvent` moved as they
were. Windows, `FocusEvent`, `ResizeEvent` and the cursor stayed in platform.

## Testing

- **`plugins/input/headless`** is a plugin, `input/headless`, that a test
  lists in place of host and gamepad: it binds both sockets with
  `kernel.Fill`, so listed beside either it fails the spawn naming both, and
  hands the test the devices it binds through its `Config`'s
  `TakeKeyboardMouse` and `TakeGamepads`
  ([#1330](https://github.com/dvoyni/cog/issues/1330)).
- **Its `Gamepads`** is a `GamepadSocket` without a device: the test connects
  gamepads, presses buttons and moves sticks, each call naming the slot its
  connection answered.
- **Its `KeyboardMouse`** is a `KeyboardMouseSocket` the same way: the test moves the pointer, presses keys,
  types, scrolls, and reports a window's gain or loss of the focus among its
  keys with `SetFocused`. It keeps what input tells it of the text fields
  edited, which the test reads with `IsEdited` and `EditedArea`. A scroll is where the pointer is, with the modifiers of
  the keys held and those `SetModifiers` set, as of a Shift whose key no window
  was told of. ui's test harness uses both
  ([ui: testing](https://github.com/dvoyni/cog/issues/990)).
- **The focus of a test's windows** is those of the plugin `platform/headless`: a window takes it
  as it opens, and `Windows.SetFocused` moves it. A test that changes the focus
  under a key held tells both, as the operating system's implementation reports
  each change twice.
- **input's own tests** assert through `State` and the events alone, and what
  the keyboard and mouse source was told of the text fields edited, over a fake
  of platform's and input's sockets, which reports the raw changes of each run
  and records what it is told, and over `platform/headless` and the headless keyboard and mouse.
- **The [Agent tools](#agent-tools)** are tested without the broker, through
  `plugins/mcp/capability`'s test helper, which calls a capability bound in a
  kernel by its plugin and name, on input's own kernels with the headless
  sources
  ([mcp: how the broker and its providers are tested](https://github.com/dvoyni/cog/issues/1090)).
  The agent's queue, filled from the broker's goroutine and emptied by
  `ProcessInput`, gets race tests, run in WSL. input's allocation gate also runs
  with mcp listed and nothing called, and still answers zero.

## Out of scope

- **Rumble:** later.
- **IME composition:** preedit text, its cursor and the candidate window's
  position. Committed text works; composition returns as its own effort once
  a source reports it, beside `TextEvent`, which does not change.
- **The clipboard:** later.
