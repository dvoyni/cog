# Input

Input is what a player does with a keyboard, a mouse and gamepads, which implementing plugins report and input turns into state and events. This glossary records its domain language.

## Language

**Input state**:
The resource holding input levels as of the last run: held keys and key labels, which are global, each window's pointer position and whether the pointer is inside it, and which gamepads are connected, with their held buttons and axes; and the keys pressed and released during that run.
_Avoid_: Input snapshot, keyboard state

**Input event**:
One change of input, published in the order it was reported.
_Avoid_: Input message, raw event

**Key**:
Anything that can be held down: a keyboard key, named by its position on a US keyboard whatever the layout, a mouse button, or a gamepad button, named by its position on the gamepad whatever is printed on it, or, for OK and cancel, by what it means.
_Avoid_: Button, scancode, key code

**Made-up release**:
A key's release that no input source reported, which input makes so that the key does not stay held: the focus was lost, a gamepad disconnected, the keyboard gamepad's key was taken from it, or a touch was cancelled.
_Avoid_: Synthetic release, fake release, cancel

**Key label**:
The character the current layout prints on a key, unshifted; what a binding or shortcut hint shows, and it changes when the user switches layout.
_Avoid_: Key char, key name

**Text**:
The characters the user typed while a text field is edited, after the layout, dead keys and input method, which no single key need match.
_Avoid_: Chars, typed keys

**Input method**:
The system's composer of text from several keys, as for Chinese, Japanese or Korean, consulted only while a text field is edited. It shows its **candidates** beside the edited text field for the player to pick from, and its **preedit**, the text being composed, until it commits it as text.
_Avoid_: IME engine, composition (for the preedit)

**Gamepad**:
One connected game controller, the keyboard gamepad or the agent's gamepad, named by a handle that names nothing once it disconnects; plugged back in, it is a new one.
_Avoid_: Pad, controller, joystick

**Keyboard gamepad**:
A gamepad input presents from keys the game chooses, so that a keyboard plays as a gamepad does.
_Avoid_: Virtual pad, emulated gamepad

**Agent's gamepad**:
The one gamepad an agent's synthetic input presses and moves, named "Agent", which connects on the agent's first gamepad step, never disconnects, and stays as the agent left it whatever the focus does.
_Avoid_: Synthetic gamepad, virtual pad

**OK and cancel**:
The two buttons that mean yes and no on a gamepad. Where they are depends on the gamepad's type.
_Avoid_: Confirm, accept, back

**Hidden pointer**:
A window's pointer the game has taken out of play: it counts as outside its window while the mouse is still followed. The cursor, which is what is drawn at the pointer, is hidden apart from it.
_Avoid_: Disabled pointer, hidden cursor

**Touch**:
A finger or a stylus on the screen, which drives its window's pointer while it is down: the pointer enters where it touches and leaves as it lifts. Only the first finger down is one; others are ignored until they lift.
_Avoid_: Tap, finger event

**Pointer kind**:
Whether a mouse or touch drove a window's pointer last.
_Avoid_: Device type, input mode

**Finger mouse**:
A window's mouse the game has made act as touch: its pointer is in the window only while a button is held.
_Avoid_: Touch emulation, simulated touch

**Stick direction**:
One of the four ways a stick is pushed, which the keyboard gamepad's keys may push it.
_Avoid_: Virtual axis, stick button

**Edited text field**:
A text field the player is typing in, which holds the keyboard gamepad off while its window has the focus.
_Avoid_: Active field, text focus

**Pressable button**:
A button of the keyboard gamepad that keys press even while a text field is edited, as one that ends the editing.
_Avoid_: Allowed button, exception

**Editing key**:
A key that changes the text of a text field or moves in it without printing a character, and so presses no button while one is edited.
_Avoid_: Command key

**Standard layout**:
The arrangement every gamepad is read in: its buttons named by position, two sticks and two triggers.
_Avoid_: Mapping, button layout

**Gamepad axis**:
One analog input of a gamepad: where a stick is along one direction, or how far a trigger is pulled.
_Avoid_: Analog button

**Input source**:
What produces input: a plugin, for the operating system's keyboard and mouse through platformnative, the machine's gamepads, or a test's scripted ones, or an agent, whose synthetic input input takes into a queue of its own and folds as it folds a plugin's.
_Avoid_: Driver, input backend

**Input change**:
One raw change an input source reports, or an agent's queued, which input folds into the input state and an input event.
_Avoid_: Raw event, input delta
