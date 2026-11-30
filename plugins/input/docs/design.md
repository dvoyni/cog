# input: design

`github.com/dvoyni/cog/plugins/input` is what a player does with a keyboard, a
mouse and gamepads. It declares two sockets that implementing plugins fill,
folds what they report into state and events, and holds no device code: the
gogpu plugin fills the keyboard and mouse, and the
[gamepad plugin](../../gamepad/docs/design.md) the gamepads. A game reads input
alone for all three.

Status: decided in [platform: gamepads](https://github.com/dvoyni/cog/issues/979),
with the keyboard gamepad and OK and cancel added in
[ui: focus and navigation](https://github.com/dvoyni/cog/issues/987) and hiding
the pointer after it, and not built. Keys, text, the pointer and scroll are
built inside platform today and move here as
[platform's design](../../platform/docs/design.md) describes them under *Input*
and *Folding*. This document says what input is and what changes with the move.
The vocabulary is in [`CONTEXT.md`](../CONTEXT.md).

## Constraints

- **No device code.** input imports the kernel, platform and the standard
  library only.
- **Pointer-free work,** as the kernel requires: names live in resources.
- **Main thread.** `ProcessInput` is pinned: the layout APIs behind key labels
  and the gamepad backends are asked from it.
- **input depends on platform, never the reverse:** every input event names a
  `platform.Window`, the pointer is kept per window, and losing the focus
  releases keys.

## Shape

| Type | Kind | What it is |
|---|---|---|
| `KeyboardMouseSocket` | optional exclusive socket | Reports the keyboard and mouse changes since the last run, and labels keys. Bound by gogpu. |
| `GamepadSocket` | optional exclusive socket | Reports the gamepad changes since the last run, and names gamepads. Bound by the gamepad plugin, or in a test by `headless.NewGamepads`. |
| `Gamepad` | handle | One connected gamepad, from a counter that is never reused. |
| `State` | resource | Input levels as of the last run. |
| `KeyboardGamepad` | resource | The map from keys to the keyboard gamepad's buttons and stick directions, written by the game. |
| `HiddenPointers` | resource | The windows whose pointer the game hides. |
| `Change` | value | One raw change a socket reports, pointer-free. |
| `Tasks` | resource | `ProcessInput`. |
| `ProcessInput` | pinned task | Collects the changes, folds them and publishes the events. |

## Running

- **The application schedules `ProcessInput`** right after
  `platform.Tasks.ProcessEvents`, in the same handler, and returns it in the out
  dependency with the pump. input schedules nothing itself, and a kernel that
  wants no input leaves it out.
- **One run:** collect the keyboard and mouse changes, then the gamepads'; read
  platform's window state; fold into `State` under its write lock; publish the
  events in the order the changes arrived.
- **Edges** are of the last run: `JustPressed` and `JustReleased` hold only for
  jobs scheduled after `ProcessInput` in the same publication.

## What input learns of windows

- **Focus changes come from the keyboard and mouse socket,** among its changes
  and in the order they happened, so held keys are released at the right place
  among the presses, as platform folds its input source's today. Folding them
  with the window changes, ahead of every key, would leave a key held when it
  went down in the run that lost the focus.
- **The rest is read from platform's window state:** which windows exist, which
  has the focus, the effective cursor mode, and the cursor position the pump
  last applied, which moves that window's pointer without a motion.
- **A change naming a window platform no longer knows is dropped,** where
  platform panics today: the window may have closed between the two tasks. A
  focus loss is the exception: it still releases the keys held.
- **A focused window that goes away releases the keys held,** each with its
  `KeyEvent`, as a focus loss does: the application may close it while a key is
  down, and no focus loss follows.
- **Releases on focus loss now follow `FocusEvent`,** which platform publishes
  from its own task, where they came before it.

## Keys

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
  button is two keys, so a screen that lists every pressed key sees both.

## The keyboard gamepad

A keyboard that plays as a gamepad does, so a game, and ui, bind gamepad buttons
alone.

- **input presents it.** The game writes `KeyboardGamepad`, a map from keys to
  gamepad buttons and stick directions, one key to one of either. While the map
  holds anything, a gamepad of the type keyboard is connected, and presses those
  as the keys go down.
- **It adds no delay:** input presses its buttons in the run that folds the keys.
  v1's keyboard gamepad was fed by the game itself, which here would bring every
  press one run late.
- **Its OK is South** and its cancel East.
- **The keys are still keys:** each publishes its own `KeyEvent` too.
- **Rebinding is a write to the map.**
- **Typing holds it off in part.** While ui says a text field is being edited,
  writing `KeyboardGamepad`, the keys that type or edit press nothing, for the
  game as for ui: those that produce a character, Space, Enter, Backspace,
  Delete, the arrows, Home and End. The rest, Escape and Tab among them, still
  do. A button such a key was holding is released as editing starts, and a key
  that went down while held off presses nothing until it is released, so the
  Enter that submits a field does not go on to press South.
  ([ui: text fields](https://github.com/dvoyni/cog/issues/988))

## Hiding the pointer

A game takes the pointer out of play, as it does while a gamepad is played, so
that nothing stays hovered under a pointer the player cannot see, and still
learns that the mouse moved, to bring it back. v1 had this.

- **The game writes `HiddenPointers`,** the windows whose pointer is hidden.
- **A hidden pointer is outside its window.** `IsPointerInside` answers false,
  hiding it publishes `PointerLeaveEvent`, and no pointer event follows while it
  is hidden. Shown again inside its window, it enters it with a
  `PointerEnterEvent`.
- **The mouse is still followed.** `PointerPosition` answers where it is.
  Buttons and scrolling are reported as before, a button's event with its
  position, so whoever hit-tests asks whether the pointer is inside.
- **It is not the cursor,** which is platform's to hide: a game that hides the
  system's cursor and draws its own keeps its pointer.

## Gamepads

- **The handle.** input gives each connection a new `Gamepad`, so one unplugged
  and plugged back in is a new gamepad and the game decides whose it is. The
  zero `Gamepad` means any.
- **The socket speaks in slots.** Its changes report a gamepad connected, with
  its `GamepadType`, or disconnected, a button, or an axis, each with the slot.
  input asks it for the name of a slot as it folds the connection, since a
  change carries no string.
- **Events:** `GamepadConnectedEvent{Gamepad, Type}` and
  `GamepadDisconnectedEvent{Gamepad}`, naming no window. A disconnection first
  releases every held button, each with its `KeyEvent`, and puts the axes at
  rest. Gamepads already plugged in are reported on the first run.
- **Axes are state only,** with no event: a held stick changes every run.
  `GamepadAxisLeftX`, `LeftY`, `RightX`, `RightY` run from -1 to 1, left and up
  negative; `GamepadAxisLeftTrigger`, `RightTrigger` from 0 to 1. Values are raw
  `float32`s with no dead zone, which is the game's to choose. A trigger is both
  an axis and a button.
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
  A run with no window at all is left alone. When the focus returns, the axes
  show their positions at once, and a button still held stays released until it
  is pressed again.

## Names that move

| In platform today | In input |
|---|---|
| `InputSourceSocket` | `KeyboardMouseSocket` |
| `InputState` | `State` |
| `InputChange` | `Change`; platform's window seam gets `platform.WindowChange` |

`Key`, `Modifiers`, `KeyEvent`, `TextEvent`, `PointerMoveEvent`, `ScrollEvent`,
`PointerEnterEvent`, `PointerLeaveEvent` and `LayoutChangedEvent` move as they
are. Windows, `FocusEvent`, `ResizeEvent` and the cursor stay in platform.

## Testing

- **`plugins/input/headless.NewGamepads()`** answers a `GamepadSocket` without a
  device, an adapter the test's own plugin binds: the test connects gamepads,
  presses buttons and moves sticks.
- **`plugins/input/headless.NewKeyboardMouse()`** answers a
  `KeyboardMouseSocket` the same way: the test moves the pointer, presses keys,
  types and scrolls. ui's test harness uses both
  ([ui: testing](https://github.com/dvoyni/cog/issues/990)).

## Out of scope

- **Rumble:** later.
- **IME composition** and **scripted input**, as platform's design has them.
- **The clipboard:** later.
