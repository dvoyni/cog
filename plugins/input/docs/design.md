# input: design

`github.com/dvoyni/cog/plugins/input` is what a player does with a keyboard, a
mouse and gamepads. It declares two sockets that implementing plugins fill,
folds what they report into state and events, and holds no device code: the
gogpu plugin fills the keyboard and mouse, and the
[gamepad plugin](../../gamepad/docs/design.md) the gamepads. A game reads input
alone for all three.

Status: decided in [platform: gamepads](https://github.com/dvoyni/cog/issues/979),
not built. Keys, text, the pointer and scroll are built inside platform today and
move here as [platform's design](../../platform/docs/design.md) describes them
under *Input* and *Folding*. This document says what input is and what changes
with the move. The vocabulary is in [`CONTEXT.md`](../CONTEXT.md).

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
  among the presses. Folding them after every window change, as platform does
  today, leaves a key held when it went down in the run that lost the focus.
- **The rest is read from platform's window state:** which windows exist, which
  has the focus, the effective cursor mode, and the cursor position the pump
  last applied, which moves that window's pointer without a motion.
- **A change naming a window platform no longer knows is dropped,** where
  platform panics today: the window may have closed between the two tasks.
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
  Switch, Steam Deck or unknown.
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
- **Keyboard and mouse:** a fake that binds `KeyboardMouseSocket`, as today.

## Out of scope

- **Rumble:** later.
- **IME composition** and **scripted input**, as platform's design has them.
- **The clipboard:** later.
