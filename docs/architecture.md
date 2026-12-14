# Cog architecture

Cog is a C game engine for standalone games on desktop, mobile and web.

## Modules

The full API of every module is in [api.md](api.md).

There is no separate asset module: each module creates its resources straight from encoded files in memory and decodes its own formats. audio takes Ogg Vorbis, MP3 and WAV; gfx takes PNG and JPEG for textures, TTF and OTF for fonts, and raw data for everything else. Apart from shader includes, no module reads files: the engine reads files for the loaders registered by pattern (see Resources).

- **core**: basic types, handles, memory, jobs, sync primitives, time, logging, resources
- **math**: vectors, quaternions, matrices, rectangles, boxes, rays, colors; header-only, in `cog_math.h`, which `cog.h` includes and which can be included alone; no dependencies
- **platform**: window, main loop, input, file systems and asynchronous file access; our own code for each OS, no window library
- **gfx**: handle-based GPU abstraction over `webgpu.h`; decodes PNG and JPEG into textures; atlases, and fonts with text layout
- **audio**: sounds, voices, buses and 3D sound; decodes its own formats
- **scene**: a tree of nodes with a fixed set of attachments (mesh, material, light, camera, sound emitter and listener, animation), and all rendering on top of gfx: cameras, lights, meshes, materials, sorting, instancing; 2D is sprites, flipbooks and text from atlases and fonts, and simple meshes, as nodes. Game logic lives outside scene; scene only draws. There is no separate render module and no immediate-mode drawing, except debug shapes

## Main loop

The engine owns the main loop. The game sets two callbacks: update, called at a fixed rate, and render, called once per display frame.

- The game writes a normal `main()`: it sets its callbacks with `cog_on_update` and `cog_on_render`, then calls `cog_run()`, which takes no parameters.
- Every call also works in `main()` before `cog_run`, while nothing else runs yet, so a game sets up its scenes, resources and window there.
- `cog_run` hands control to the engine, and the game must not do anything after it except return from `main()`. On desktop it returns after `cog_quit` or when the user closes the window. On web it returns at once, and the browser drives frames from then on. On iOS it never returns.
- On Android there is no `main()` entry point, so the engine's Android entry calls the game's `main()`, on a thread of its own (see Entry points under Build).
- The game can replace either callback at any time, for example when switching from a menu to gameplay. Setting update to NULL stops updates. Setting render to NULL restores the default, which renders every scene with the forward pipeline, `cog_scene_render_forward`, in the order they were created.
- `cog_set_update_rate(rate, max_lag)` sets how many updates run per second, 60 by default. Each update is one fixed step of 1/rate seconds, so the update callback takes no `dt`: the game chose its step and knows it, and its logic is deterministic.
- The rate is independent of the display: at 30 on a 60 Hz display, render runs twice per update; at 120, two updates run per render, and render draws only the latest state. A game that wants one update per display frame sets its rate from `cog_get_display_refresh_rate`; with no interpolation, a rate the display's doesn't divide shows uneven motion.
- Updates fall due at multiples of the step. When the game falls behind, because an update took longer than its step or a frame came late, the updates due run back to back to catch up. Lag beyond `max_lag`, 0.25 s by default, is dropped, so an overloaded game slows down rather than spiralling.

Update callbacks run as a job on a worker thread. Render callbacks run on the main thread, never at the same time as an update (see Threading). Each frame, the main thread:

1. Applies pending window changes, creating the window if needed. Processes platform events and records input for the next update.
2. Applies all the GPU work other threads queued, such as uploads and updates, in order, so the render that follows sees every create and change made before it. Then, within the background budget, runs background job items in single-thread mode.
3. If no update is running: acquires the window's surface texture, calls the render callback with it, then submits and presents. If the surface cannot be acquired, for example while minimised, rendering is skipped for this frame. If an update is still running, the previous image stays on screen.
4. If no update is running and updates are due, starts the update job, which runs each due update in turn. It runs on a worker while the main thread presents, waits for the display and handles the next events.

In single-thread mode the update job runs inline at step 4.

Render:

- The render callback receives the window's surface texture as its target. Render draws the latest state as it is; there is no interpolation between updates.
- Render reads game state directly. Since it never runs during an update, there is no frame data to copy and no handoff between threads.
- gfx draw calls are valid only inside the render callback, and go straight into WebGPU's command encoder.
- The default callback renders every scene with the forward pipeline, in the order they were created. A game that sets its own calls the pipeline it wants for each scene it wants, in its own order, and draws what it needs before or after, such as UI or post-processing.

## Window

- There is at most one window, and no functions to create or destroy it.
- The engine starts with no window. The first call to any window setter, such as `cog_set_window_size` or `cog_set_window_fullscreen`, makes the window appear.
- Until a size is set, the window opens at 1280×720 pixels, the size `cog_test_desc` gives an offscreen test by default.
- Sizes are in pixels, the minimum size included: on a 2× display, a 1280×720 window is 640×360 points. The minimum size bounds the window's content, so a smaller size, set before or after it, is raised to it, and a window smaller than a new minimum grows to it. A size set in fullscreen is applied once the window leaves it.
- Setters can be called from any thread. They only record the change; the main thread applies pending changes at the start of the next frame, creating the window first if there is none. If the same property is set several times before then, the last value wins.
- Getters return the window's state as of the start of the current update's job: a change made during an update shows from the first update that starts after the next frame applies it. Updates the loop runs back to back to catch up share one job, and read one state.
- If the game never calls a window setter, the engine runs windowless: updates still run at their rate, and nothing is rendered.
- When the user closes the window, the main loop exits, as if `cog_quit` were called, unless the game handles closing itself (see Window events and lifecycle).
- The window's title is empty until the game sets one.
- The GPU device and the window's surface are created together with the window. If either cannot be created, the engine logs the error and exits (see Errors).
- On mobile the window is the app's full-screen surface, so size, minimum size and resizable are ignored; orientation can be locked to landscape or portrait. On desktop and web, orientation is ignored. On web the window is a canvas on the page.
- The safe area is the part of the window not covered by notches, rounded corners or system bars. Games keep UI and controls inside it. On desktop it is the whole window.
- On web, fullscreen and cursor lock take effect at the next click or key press, since browsers allow them only then.
- On macOS, fullscreen is the system's own, a Space of its own, entered and left with an animation: `cog_is_window_fullscreen` reads true once the animation in ends and false once the animation out ends, and a change asked meanwhile waits for its end. macOS takes no window into fullscreen while another application is active, so there fullscreen is entered once the window becomes key.
- On Linux the window is Wayland's or X11's, chosen as it first opens (see Platform code), through `libwayland-client.so.0` or `libX11.so.6` loaded at run time, so a game links no Wayland or X11 library, and a windowless run opens an X display only as it starts, to read the primary monitor (see Display). Where neither can be used, the first window setter's frame logs both reasons and exits with code 1.
- On Wayland the window is an xdg-shell toplevel on the compositor `WAYLAND_DISPLAY` names, whose first configure is acknowledged before the surface's first present, and whose pings are answered. Its `app_id` is the executable's file name, which a bundle's `.desktop` entry is named after. The surface is wgpu-native's Wayland surface, presenting in FIFO mode: the Vulkan driver's WSI paces it through `fifo-v1`, so a hidden window's present does not block, and cog makes no fifo object of its own, since a surface takes only one. Where the window is Wayland's as the last resort, the WSI paces it by frame callbacks.
- On Wayland the compositor decorates the window where it offers `xdg-decoration`, asked for server-side decorations; otherwise a libdecor frame does, which takes the toplevel's role, so every xdg-shell call goes through it, its configures are acknowledged at once and `libdecor_dispatch` reads each frame's events; otherwise, where the window is Wayland's as the last resort, it has none. Decorations lie outside the window's size, and fullscreen has none. The window's size is its logical size, the content's in the compositor's units, times the scale. Fullscreen reads true while the configures hold the `fullscreen` state. The size set is the floating size, kept unless a configure asks for another, and given back as fullscreen ends whatever size the configure suggests. The minimum size goes to the compositor in its logical units, and a window that is not resizable sends its size as both its minimum and its maximum; fullscreen sends neither, since a compositor may refuse fullscreen to a window of fixed size. The configures read in one frame report the window once, so they give one resize at most, as mutter's fullscreen, sent first at the old size, does.
- On X11 the window is on the display `DISPLAY` names. The title is `_NET_WM_NAME` in UTF-8, and `WM_NAME`; `WM_CLASS` is the executable's file name, which a bundle's `.desktop` entry is named after; the window manager's `_NET_WM_PING` is answered. The minimum size and resizability are `WM_NORMAL_HINTS`: a window that isn't resizable has its size as both minimum and maximum, but while fullscreen is asked, so the window manager can size it to the screen. Fullscreen is `_NET_WM_STATE_FULLSCREEN`, asked of the window manager, which applies it: `cog_is_window_fullscreen` reads true while the window's `_NET_WM_STATE` holds it, so on a bare X server, with no window manager, the window never goes fullscreen. The surface presents in FIFO mode, which paces the frames; a frame that presents nothing, as while minimised, sleeps until the next frame has work, as a windowless one does.
- On Windows, the process is made per-monitor v2 DPI aware before the window exists, the scale is the window's DPI over 96, and a change of DPI applies the size Windows suggests for it as a resize. The window class takes the executable's own icon, resource 1, which the `.rc` that `cogtool bundle windows` writes gives it. While the window shows, its FIFO presents pace the frames; a frame that presents nothing, as while minimised, waits as a windowless one does.
- On Windows, fullscreen is borderless over the monitor holding the window, as SDL's is, with no change of the display's mode: `cog_is_window_fullscreen` reads true from the next update, and leaving gives back the windowed style and frame. The minimum size answers `WM_GETMINMAXINFO`, turned from the client area's size to the frame's at the window's DPI, so the user's resizes and `SetWindowPos` stop at it too; a window that is not resizable has no sizing border and no maximise box. The changes applied at one frame report the window once, so they give one resize at most.
- Window icon and position come later.

Cursor:

- The cursor setters change the cursor over the window. They do not create the window: set before it opens, they apply as it opens, like the window's setters at the start of the next frame.
- The shape is one of a few standard system cursors. Custom image cursors come later. A hidden cursor keeps its shape for when it shows again.
- A locked cursor is hidden and held in place, and mouse delta keeps reporting movement: what mouse-look needs. The user or the OS can release the lock, for example with Esc on web or when focus is lost, so the game checks `cog_is_cursor_locked` and locks again when it wants.
- A lock is held only while the window has focus. One asked without focus waits for it; losing focus lets the lock go and forgets it, so `cog_is_cursor_locked` reads false from the next update until the game locks again.
- On macOS, the content view's cursor rect shows the cursor: the shape's `NSCursor`, or an invisible one while hidden or locked, so hiding covers the window only. The two resize cursors are macOS 15's `frameResizeCursorFromPosition:inDirections:` where it exists; on macOS 13 and 14 they, and wait everywhere, come from HIServices' cursor files as SDL loads them, else the arrow. A lock warps the cursor to the content's centre and detaches it from the mouse with `CGAssociateMouseAndMouseCursorPosition(false)`, as SDL's relative mode does.
- On Windows, the window procedure sets the cursor at `WM_SETCURSOR` over the client area only, leaving the frame's resize cursors to Windows: the shape's `IDC_` cursor, or none while hidden or locked. A lock clips the cursor with `ClipCursor` to the one pixel at the client area's centre, clipped again after each move and resize. Windows drops a clip as focus goes, so a focus loss lets the lock go, and cog releases only a clip still its own, never one the application now in front set.
- On X11, the window's own cursor shows the cursor: the cursor theme's, through `libXcursor.so.1` loaded at run time, by CSS name (`default`, `text`, `pointer`, `crosshair`, `ew-resize`, `ns-resize`, `not-allowed`, `wait`), else the core cursor font's, or a blank one while hidden or locked, since XFixes' hide covers the whole screen on X.org. A lock is a pointer grab confining the pointer to the window, with the blank cursor, as the Go engine's host held it: a grab the server refuses is asked again each frame, and unmapping the window, which ends the grab, holds none until the window is back.

Display:

- The display getters describe the display the window is on, or the main display when there is no window: its size in pixels, and its refresh rate.
- Like the window's getters, they read the state as of the start of the current update's job, so a move of the window to another display, or a change of the display's mode, shows from the first update after the frame that saw it. Before the first update, as in `main()` before `cog_run`, they give 0, so a game sets its rate from the refresh rate in an update. Frames follow the display the window is on.
- On macOS the size is the screen's frame times its backing scale, and the rate its `maximumFramesPerSecond`; the display link moves to the window's display when the window changes screens or the screens' parameters change.
- On Windows the size is the monitor's current mode, `EnumDisplaySettingsW`'s, in pixels whether or not the process is DPI aware yet, and the rate its `dmDisplayFrequency`, 0 where Windows gives the hardware's default. It is read again when the window moves to another monitor or a `WM_DISPLAYCHANGE` comes. Without a window, the primary monitor is read once, as `cog_run` starts.
- On X11 the monitors are RandR's, through `libXrandr.so.2` loaded at run time, each an active CRTC: the display is the one holding the window's centre, or with no window the primary output's, else the first, read as `cog_run` starts. Its size is the CRTC's, and its rate its mode's dot clock over the mode's total pixels, as `xrandr` computes it, 0 for a mode that gives none, as Xvfb's. The monitors are read again at RandR's events, and the display reported again as the window moves. Without RandR the display is the X screen, at a rate of 0.
- Choosing a display for the window and listing displays come later.

## Window events and lifecycle

Something that happens is an event, delivered to a `cog_on_*` callback. Something that is, is state, read with a getter from the update snapshot.

- Events are recorded on the main thread and delivered on the update's thread at the start of the next update, before the update callback, in the order they happened. Event callbacks are therefore never called concurrently with each other or with the update.
- With no update callback, events are still delivered on the update's thread when an update would have run, so closing still quits while updates are stopped.
- Each `cog_on_*` setter replaces the previous callback; NULL removes it. An event goes to the callback set when it is delivered, so one removed after the event happened drops it. An event with no callback is dropped, except close, whose default is to quit.
- Input is state, not events: it is read from the snapshot (see Input).

Window events:

- **Close:** the user asked to close the window, for example with the close button or Back on Android. With no callback, the main loop exits. With one set via `cog_on_window_close`, the engine only calls it, and the game calls `cog_quit` when ready, for example after asking "save before quitting?". On web, closing the tab cannot be intercepted.
- **Resize:** `cog_on_window_resize` gets the new size in pixels whenever it changes, a change of display scale included, for example to rebuild render targets. Opening the window is no resize.
- **Focus:** `cog_on_window_focus` gets whether focus was gained or lost, so a game can pause or mute itself.

Window state:

- `cog_has_window_focus`.
- `cog_is_window_minimized`. Nothing is rendered while minimised: the render callback is not called. Updates keep running at their rate.
- `cog_get_window_scale` gives the display's scale factor, such as 2 on high-DPI displays, so UI can be drawn at a readable size. Window sizes and input positions are always in pixels.
- On Wayland, a toplevel's close is the close event, a configure's size the window's, focus follows its `activated` state, and minimised is its `suspended` state, which xdg-shell 6 adds; where the compositor does not offer it, the window never reads minimised. The scale is the compositor's fractional scale, the surface shown at its logical size through a viewport, where it offers fractional-scale and the viewporter; else the surface's preferred buffer scale, which `wl_surface` 6 tells; else the largest integer scale of the outputs the surface is on. A change of scale keeps the logical size, so it gives a resize.
- On X11, focus follows `FocusIn` and `FocusOut`, but those of a grab, of a child window and of the pointer, as SDL ignores them; minimised is `_NET_WM_STATE_HIDDEN`, which only a window manager sets, so on a bare X server a window never reads minimised; and the scale is `Xft.dpi` over 96 from the root window's `RESOURCE_MANAGER`, else `GDK_SCALE`, else 1, read again whenever the root's resources change.

App lifecycle:

- **Suspend:** on mobile when the app goes to the background, and on web when the tab is hidden. Desktop apps are never suspended. Before suspending, the engine runs one last update that calls `cog_on_app_suspend` before the update callback, so the game can save, and waits for it and for pending file writes, as far as the platform allows; in single-thread mode the wait runs the pending background work itself. Then updates and rendering stop, and events wait for the resume. A suspend while suspended, or a resume while running, is ignored.
- **Resume:** `cog_on_app_resume` is called at the start of the first update after resume, before the events that waited. The time spent suspended is not caught up: updates carry on from where they stopped, and the scene clocks do not count it.
- **Low memory:** `cog_on_app_low_memory` is called when the OS warns that memory is low, so the game can free caches. On macOS, the system's memory-pressure warning sends it. On Windows, a `LowMemoryResourceNotification`, asked as each frame begins, sends it once as memory turns low, not again while it stays low.
- **Losing the window's surface** while suspended is handled by the engine; the game sees nothing.
- **Losing the GPU device** loses every GPU resource. Managed resources are reloaded automatically; unmanaged ones are the game's (see Resources).
- **Quitting:** after `cog_quit`, the running update finishes and the file writes in flight complete before `cog_run` returns or `cog_test_step` returns false, so a save started just before is never cut short. Where apps cannot quit themselves, such as on iOS, `cog_quit` does nothing.

## Input

Input is polled from a snapshot taken when each update starts, so values do not change during an update.

- **Down** is the state when the update started.
- **Pressed** and **released** mean it went down, or up, at least once since the previous update. A tap between two updates shows as pressed and released but not down, so it is never lost.
- Mouse movement, wheel and typed text add up over everything since the previous update.
- The snapshot is meant for the update and the high-priority jobs it waits for, not for background jobs.
- When the window loses focus, everything still down counts as released, so nothing stays stuck.

Keyboard:

- Keys are physical positions, named after the US layout: `COG_KEY_W` is the key above `S` on any layout, so WASD works on AZERTY too. `COG_KEY_INTL_BACKSLASH` is the key ISO keyboards add between left Shift and Z.
- A key the system repeats while it is held is not pressed again: `cog_is_key_pressed` is the physical press only, and `cog_is_key_repeated` tells a field that repeats Backspace or the arrows. Typed text repeats as the system repeats it.
- `cog_key_get_label` gives what the key shows in the current layout, for UI such as "Press Z to jump": what the layout types on a letter, digit or punctuation key with no modifier, upper-cased as on its cap. On AZERTY, `COG_KEY_Q` gives `A`. Keys that type nothing or a space, such as F1, Enter and Space, give their US name on every layout, `F1`, `Enter` and `Space`, from one table every system shares, as every key does where the layout is unknown. A change of layout shows from the next update.
- On X11 a key event's keycode is the key's evdev code plus 8, read through a table of evdev codes Wayland's keys share; a code with no `cog_key` is dropped. XKB's detectable autorepeat is set as the window opens, so a held key comes as one press and then its repeats; where the server refuses it, a release followed by a press of the same key at the same time is the server's repeat, and the release is dropped. The labels come from the server's keymap, taken through xkbcommon-x11 on the connection libX11-xcb gives, both loaded at run time beside xkbcommon: each key's keysym at its first level in the group in force, as text, upper-cased. They are read again after a frame whose events told of a new keyboard, keymap or group. Without those libraries, or the server's XKB, keys show their US labels, and that is logged once.
- Typed text is separate from keys: `cog_get_text_input` gives the UTF-8 text typed since the previous update. Control keys such as Enter and Backspace are read as keys.
- Text input is off by default, since an active IME would swallow game keys. `cog_set_text_input_enabled(true)` turns it on while a text field is focused, and shows the on-screen keyboard where there is one. Called from any thread, it takes effect at the next frame. Turning it off drops a composition the IME has not committed.
- IMEs give committed text only, and each shows its composition where it can draw it itself, such as IBus's preedit, IMM32's composition window and the phones' keyboards. The text comes from IMM32 through `WM_CHAR` on Windows, an `NSTextInputClient` on macOS, IBus over D-Bus then `text-input-v3` then the locale's Compose on Linux, `CogActivity`'s field on Android, a `UIKeyInput` view on iOS, and a hidden input element committing at `compositionend` on web. So composing CJK text is not shown in the game on macOS, under `text-input-v3`, on iOS or on web, and candidates may appear away from the game's field; drawing it and placing candidates come with the UI library's text fields.
- Linux's first choice, IBus, which Fcitx 5 serves too, is reached over D-Bus through `libdbus-1.so.3` loaded at run time, as SDL loads it. Each time text input turns on, IBus is looked up again as its clients find it: its portal, `org.freedesktop.portal.IBus`, on the session bus, then `IBUS_ADDRESS`, then the address file IBus writes under `$XDG_CONFIG_HOME/ibus/bus/`, named after the machine's D-Bus id and `WAYLAND_DISPLAY`, else `DISPLAY`. An input context is made on the first that answers, with the focus capability alone, so IBus draws its own preedit, and it follows the window's focus. While text input is on, each key going down and up goes to its `ProcessKeyEvent` with its keysym, its evdev code and its core modifiers, and is still read as a key at once, as on macOS; no candidate position is set. What the keys type is held, in typing order, until IBus answers: a key it passes over types its own character, `CommitText` commits its text, and `ForwardKeyEvent` reports the key it names, typing its keysym's character as it goes down. The main thread never waits on the bus: the connection authenticates, and every call is answered, as later frames read it. A key unanswered for 0.2 s of the loop's time lets every held key through, and IBus counts as gone until text input next turns on, Compose typing meanwhile; a lookup finding nothing, an error answered to a key and a lost connection do the same at once. Turning text input off lets the held keys through and closes the connection. With no session bus, or nothing answering for IBus, Compose types, and nothing is logged.
- Linux's last resort, the locale's Compose, is xkbcommon's: while text input is on, each key going down, and each of a held key's repeats, feeds its keysym, with the modifiers and group in force, to a Compose state built from the locale's table as the first key is typed. The locale comes from `LC_ALL`, `LC_CTYPE`, then `LANG`, and the user's `~/.XCompose` counts as xkbcommon reads it. A finished sequence commits its result, a key outside any sequence its own character, and a cancelled one nothing; turning text input off, or a focus loss, drops a sequence in progress. Where the locale has no Compose table, keys type their own characters, and that is logged once. On X11 the modifiers and group come from XKB's state events, applied to the keymap the labels are read from, so without xkbcommon-x11 or the server's XKB no text is typed.

Mouse:

- Position in window pixels, origin at the top left. Delta and wheel are totals since the previous update.
- The wheel is in notches, +Y away from the user and +X to the right, whatever natural scrolling says. A precise device, such as a trackpad, gives fractions of a notch.
- Cursor visibility, lock and shape are window settings; see Window.
- On macOS, the event pump reads AppKit's mouse events before AppKit handles them. A move inside the content, and any drag, gives the position: the content view's points, flipped and times the backing scale. Each event's `deltaX` and `deltaY` add up into the delta, which goes on while the lock holds the cursor still and the position stays. A button counts going down inside the content, never on the title bar, and going up anywhere; `buttonNumber` 0 to 4 are left, right, middle, back and forward. A scroll inside the content gives `scrollingDeltaY` and `scrollingDeltaX` in notches, a line each, or ten of a precise device's points each, as SDL counts them, turned back to the device's own direction where `isDirectionInvertedFromDevice` says natural scrolling inverted them.
- On Windows, the window procedure reads the mouse's messages. `WM_MOUSEMOVE` gives the position in client-area pixels, and its change from the last position adds up into the delta; the first move after the window opens or the lock goes places the mouse with none. While the lock holds the cursor, the position stays and the delta comes from raw input's `WM_INPUT`, registered for the window only while the lock is held: the device's own counts, unaccelerated and not stopped by the screen's edge, or for a device that places the pointer, as a remote desktop's does, its change of position in pixels. The left, right and middle buttons' messages and the X buttons', `XBUTTON1` as back and `XBUTTON2` as forward, give the five buttons; a button going down captures the mouse with `SetCapture`, so its release outside the window still arrives, and the capture is let go once none is down. `WM_MOUSEWHEEL` and `WM_MOUSEHWHEEL` give their deltas over `WHEEL_DELTA`, 120, so a precise touchpad's fractions add up: a positive vertical delta is away from the user and a positive horizontal one to the right.
- On X11, the mouse is XInput 2's, through `libXi.so.6` loaded at run time: its motion and buttons are selected on the window, which stops the core events of the same kinds. Motion gives the position in window pixels, and its change from the last position adds up into the delta; the first move after the window opens or the lock goes places the mouse with none. While the lock holds the cursor, the position stays and the delta is XI2's raw motion, selected on the root only then: the device's own counts, unaccelerated and not stopped at the window's edge; the server sends the client holding the lock's grab each raw event twice, so one with the time, device and counts of the one before is dropped, as SDL drops it. Buttons 1, 2 and 3 are left, middle and right, and 8 and 9 back and forward. Buttons 4 and 5 are a notch each on Y, 4 away from the user, and 6 and 7 a notch each on X, 7 to the right; a device with scroll valuators, as a touchpad, scrolls by a valuator's change over its increment, counted from its first value and from its first after the pointer enters the window, and the buttons the server emulates from them, marked `XIPointerEmulated`, are dropped, so no notch counts twice, as is the valuators' motion it emulates from a wheel's buttons. Without libXi or the server's XI2, the window reads no mouse, and that is logged.

Touch:

- `cog_get_touches` lists every finger that is down, plus fingers lifted since the previous update, once more with released set. Pressed marks a finger that went down since the previous update, so a tap between two updates is listed once with both set.
- cog gives each finger its own id, the same while it is down and never reused, whatever id the system gave it, so a finger lifted and another put down with the system's same id are two touches.
- By default the first finger, one that goes down while no other is down, also drives the mouse, moving it and holding the left button until it lifts, so mouse-only games work on touch screens. Fingers that go down beside it leave the mouse alone. `cog_set_touch_drives_mouse(false)` turns this off, letting go of the left button if a finger holds it.
- A focus loss lifts every finger, as it releases keys.

Gamepads:

- Four slots. A newly connected gamepad takes the lowest free slot, and its disconnection frees it. A slot of 4 or more reads false, 0 or `""` and sets the last error.
- One standard layout. Face buttons are named by position (south, east, west, north), since their labels differ between brands. `cog_gamepad_get_name` lets a game pick matching button prompts.
- Sticks go from -1 to 1, positive Y down; triggers from 0 to 1. Values are raw; the game applies its own dead zone.
- `cog_gamepad_rumble` drives the two motors, low and high frequency, for a duration. From any thread, it is queued to the main thread and handed to the pad in the slot at the next frame. Strengths are clamped to 0 to 1 and a negative duration reads as 0; a pad without motors, or a slot without a pad, ignores it.
- Connecting and disconnecting are events, delivered to `cog_on_gamepad_connect` at the next update, in order, with the slot and whether it connected. `cog_is_gamepad_connected` is the state, read from the snapshot like the buttons and axes. A disconnected pad's buttons count as released, and its axes and name read 0 and `""`.
- Each system's backend hands its pads to shared code in `src/platform/input.c` on the main thread: a connection with the device's name and its rumble, a disconnection, and button and axis changes. `cog_test.h`'s gamepad calls act as a backend would (see Testing).
- Each system reads gamepads through its own API. On Windows that is XInput, plus DirectInput for pads XInput does not take; on Linux, evdev, with plugging noticed through inotify. DirectInput's and evdev's pads are mapped to the standard layout through SDL_GameControllerDB, embedded and updated with cog's releases, and their code follows GLFW's. XInput's report is the standard layout itself, so its pads map directly, read on the main thread each frame from `xinput1_4.dll`, loaded at run time: the sticks from -32768..32767 to -1..1 with Y turned over, the triggers from 0..255 to 0..1, and the Guide button from `XInputGetStateEx`, ordinal 100, as SDL reads it. Polling an empty XInput index is slow, so the empty ones are polled only as the engine starts and after `WM_DEVICECHANGE`, heard on a hidden top-level window of the gamepad code's own, so pads work with no game window; a message-only window hears no broadcasts. A pad is named from its XInput subtype, as GLFW names it. Its rumble is `XInputSetState`, the left motor the low-frequency one and the right the high; XInput has no duration, so both are set back to 0 once it has passed in the engine's time, and as the pad is disconnected. DirectInput's pads come from DirectInput 8 in `dinput8.dll`, loaded at run time: the game controllers attached are enumerated as the engine starts and after each `WM_DEVICECHANGE` on the same hidden window, which is also their cooperative level's window, non-exclusive and in the background. A device XInput takes is skipped, as GLFW skips it: a raw input device with the same vendor and product has `IG_` in its name. A device's GUID is built from the vendor and product in DirectInput's product GUID and from its product name, which also names the pad, and a device no line maps is not opened. Its axes, each set to the range -32768..32767, are numbered by their place in `DIJOYSTATE`, then its sliders, buttons and POV hats in the order it gives them, as GLFW and SDL number them, and each POV angle reads as the eighth of a turn it falls in, as in GLFW. Each frame reads every pad with `Poll` and `GetDeviceState`; after `DIERR_INPUTLOST` it is acquired again and read once more, and a device still failing disconnects alone, as one detached does. DirectInput drives no plain motors, so its pads have no rumble. On Linux they are the `/dev/input/event*` nodes with keys and absolute axes, found without udev, opened without blocking, read-write where allowed so that they can rumble, and read each frame on the main thread; plugging is heard through inotify on `/dev/input`, a node that cannot be opened when it appears, as before udev grants access to it, is tried again at its next attribute change, and a read failing with `ENODEV` disconnects that pad alone. Their buttons are numbered as SDL numbers them by key code and their absolute axes in code order, with `ABS_HAT0X` to `ABS_HAT3Y` as hats, each axis scaled from its range to -1 to 1, and rumble is an `FF_RUMBLE` effect, strong for the low-frequency motor and weak for the high, the duration its length. macOS and iOS use the GameController framework, which maps Xbox, PlayStation, Switch Pro and MFi pads itself, in shared code under `apple/`: it takes the controllers with an extended gamepad profile, named by their `vendorName`, maps A, B, X and Y to south, east, west and north and Options, Menu and Home to back, start and guide, and records each element's change as its handler hears it, with the value it changed to, so a press shorter than a frame is not lost. The handlers run on the main queue, which the main thread's run loop serves as it reads the window's events, so on macOS pads are read once the window is open. Rumble plays on the controller's haptics, the left handle's for the low-frequency motor and the right's for the high, as SDL does. Android uses NativeActivity's input events, mapped by Android's key layouts. On web it is the Gamepad API with the browser's `standard` mapping; a pad the browser does not map is read in its raw order.
- SDL_GameControllerDB is in the Windows and Linux libraries alone, its lines read as SDL reads them. A device's line is found by the GUID SDL builds from its bus, vendor, product, version and name, among the lines for `platform:Windows` or `platform:Linux`: the line whose `crc:` field is the name's CRC, else the first without one, and failing both the same ignoring the version; the `xinput` line maps an XInput device no other line does. A line whose `hint:` is on SDL's button labels is read with them off, so of two lines differing in it the positional one is taken, and `a`, `b`, `x` and `y` are south, east, west and north. `misc1`, the paddles and the touchpad are dropped; comments, other platforms' lines and malformed ones are skipped. The inputs a backend gives, numbered as SDL numbers them on that system, are applied as GLFW's `glfwGetGamepadState` applies them, `bN`, `aN` and `hN.M`, with `+`, `-` and `~`, and `+` and `-` outputs, sticks keeping the system's direction, +Y down, and triggers read from 0 to 1. Where GLFW reads a `-` half into an axis from its far end and ignores `~` into a button, they read as SDL reads them: from rest, and reversed. A device no line maps gets no slot.

## Platform info and device

- `cog_get_platform_info` returns one struct describing the platform: OS name and version, device vendor and model, CPU name and cores, GPU vendor and name, total and available RAM, and the user's preferred language. Anything the platform does not tell is empty or 0; web in particular tells little. GPU fields are filled once the window, and with it the GPU device, exists, or the offscreen target's device in a test; they come from gfx's adapter. Available RAM is as of the call.
- The system's answers are read once, at the first call, and kept, so the strings any call gives stay valid and unchanged, whatever thread calls next. The locale is a tag such as `en-US` for the user's first preferred language: the system's name for it with any encoding dropped and `_` made `-`, and empty for `C` or `POSIX`.
- `cog_open_url` opens a URL in the system browser; on web, in a new tab at the next click or key press, since browsers allow it only then. From any thread, it is queued to the main thread and opened at the next frame. A NULL or empty URL, or one without a scheme of two or more characters such as `https:`, does nothing and sets the last error, since Windows would run a bare path as a program and a single letter is a drive.
- Keep-awake is on by default, so the screen does not dim or sleep while the game runs, even when it is played only with a gamepad. `cog_set_keep_awake(false)` returns to the OS's normal behaviour, from the next frame, and `true` takes it again. It is taken as the engine starts and goes when it stops.
- `cog_vibrate(strength, seconds)` drives phone haptics. Where strength cannot be controlled, only the duration is used; where there is no vibration, it does nothing. Patterns are made by calling it in sequence. A strength outside 0 to 1 or negative seconds sets the last error.
- **macOS:** the OS version, model, CPU name, logical cores and total RAM come from sysctl (`kern.osproductversion`, `hw.model`, `machdep.cpu.brand_string`, `hw.logicalcpu`, `hw.memsize`), available RAM is the free and inactive pages, and the language the first of CoreFoundation's preferred languages. The GPU vendor is Apple's, since wgpu-native's Metal adapter names none and cog's Macs are arm64. `NSWorkspace` opens URLs. Keep-awake is IOKit's `PreventUserIdleDisplaySleep` assertion, as SDL holds it. A Mac does not vibrate.
- **Windows:** the OS version is `RtlGetVersion`'s major, minor and build, such as `10.0.26100`, since `GetVersionExW` lies to programs without a manifest. The device's vendor and model are the registry's BIOS values, `SystemManufacturer` and `SystemProductName`, and the CPU's name its `ProcessorNameString`, on x86_64 and arm64 alike, with the spaces at either end dropped. The cores are the logical ones across processor groups, `GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)`, total and available RAM come from `GlobalMemoryStatusEx`, and the language is the first of the user's preferred UI languages. `ShellExecuteW` opens URLs on the main thread, with COM initialised there around it, as Microsoft asks. Keep-awake is the main thread's execution state, `SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED)` from the first frame, window or not, and `ES_CONTINUOUS` alone once let go. A PC does not vibrate.
- **Linux:** on X11 and Wayland alike, the OS version is `uname`'s release, since distributions share no version. The device's vendor and model come from DMI, `sys_vendor` and `product_name`, or the device tree's model where DMI names none, as on arm64; the CPU's name is `/proc/cpuinfo`'s model name, empty where arm64 gives none; the cores are those online; total and available RAM are `/proc/meminfo`'s `MemTotal` and `MemAvailable`; and the language is the first of `LC_ALL`, `LC_MESSAGES` and `LANG` that is set. `xdg-open` opens URLs, started by a child that exits at once, so the game waits for nothing and is left no zombie, as SDL starts it. Keep-awake is the session's `org.freedesktop.ScreenSaver` inhibited over D-Bus wherever the session answers, through `libdbus-1.so.3` loaded at run time, over a connection of its own: taking it waits for the bus's answer to `Hello` alone, and letting it go reads the cookie `Inhibit` answered, hands it back with `UnInhibit` and closes the connection, which ends an inhibition not answered yet; beside it, while the window is open, X11's screensaver reset every 30 seconds, as SDL resets it, and an idle inhibitor (`idle-inhibit-unstable-v1`) on the Wayland window's surface where the compositor offers it. Only D-Bus keeps a game awake over XWayland under GNOME. With no session bus, or no screensaver on it, keep-awake does nothing more, logging nothing. Linux does not vibrate.

## Files

Games reach files through file systems mounted at paths. There are two interfaces:

- **Read-only:** read, stat, list, release and destroy (a `cog_fs_reader`).
- **Read-write:** everything a read-only file system has, plus write and remove (a `cog_fs_writer`).

Each kind has its own handle type, `cog_fs` and `cog_fs_rw`, so the compiler rejects a read-only file system wherever a writable one is needed. Destroy and unmount come in two versions; the read-write one has `_rw` in its name.

Each kind is either built in or provided by the game:

| | Read-only | Read-write |
|---|---|---|
| Disk, native | A folder | A folder |
| Disk, web | HTTP from a base URL | IndexedDB |
| Memory | A pack file the game already has in memory, such as downloaded assets (see Pack files) | — |
| Pack | A pack file read through the file space on its first operation, then held in memory, such as the assets a web game ships | — |
| Game-provided | A `cog_fs_reader` struct of callbacks plus a payload, for example encrypted packs | A `cog_fs_writer` struct, for example a cloud save service or a synced folder |

Disk roots:

- The root passed to a read-only disk file system is relative to where the game's files ship. An empty root means that place itself.
- A read-write disk file system takes an app name and a root: `cog_fs_rw_create_disk(app_name, root)`. The root is relative to the app's user data folder, a folder named after the app inside the OS's per-user data folder. NULL as the app name means `cog-engine`. The engine creates folders as needed on the first write.
- A disk root that is absolute or contains `..`, or an app name that is empty or contains `/` or `..`, makes the create return 0 and set the last error, so a file system never reaches outside its folder. Windows reads `\` as a separator and `:` as a drive or a stream, so there a root or an app name holding either does the same, and a disk fails a path holding either, logging why, without looking it up.
- A native disk file system runs each operation as a background job item, so no call blocks; in single-thread mode it runs in a frame's background work, within the budget. A missing file answers not found; any other error of the system fails, logged with the path and the system's reason. A write goes to a hidden file beside its target, renamed over it once written, so a save is never left half written.
- The app name must not change after release, or players lose their saves. Since several games can share a user account on desktop or an origin on web, every shipped game should pass its own.

| Target | Read-only disk root is relative to | User data folder |
|---|---|---|
| Windows | The executable's folder | `%APPDATA%\<app>` |
| Linux | The executable's folder | `$XDG_DATA_HOME/<app>`, or `~/.local/share/<app>` |
| macOS | The app bundle's `Resources` folder, or the executable's folder when not bundled | `~/Library/Application Support/<app>` |
| iOS | The app bundle | `Library/Application Support/<app>` in the app's sandbox |
| Android | The APK's assets | `<app>` in the app's internal storage |
| Web | The page's URL | An IndexedDB database named after the app |

Mounting:

- `cog_fs_mount_read_only(fs, mount_path, priority)` makes a file system's files visible under `mount_path`. An empty mount path means the root.
- `cog_fs_mount_read_write(fs, mount_path, priority)` does the same for a writable file system, which then also receives writes under that path. A read-write mount is always readable too.
- Mount paths keep file systems apart: saves mounted at `saves/` can never shadow an asset, because asset paths do not start with `saves/`.
- `cog_fs_unmount` removes a mount, for example to drop a downloaded pack and free its memory.
- At start, cog mounts a read-only disk file system at the root, with priority 0, rooted where the game's files ship, so a game reads its files with no setup. It is there from the first call, in `main()` before `cog_run` too: the first call that reads, writes or mounts makes it, so `cog_set_allocator` can still come first and every mount the game makes comes after it. `cog_fs_get_default` gives it, so a game that wants another layout unmounts it.

Priority:

- A path is matched against every mount whose mount path is a prefix of it. Matching mounts are asked from highest priority down; with equal priority, the later mount is asked first.
- An explicit priority means order does not depend on when things are mounted. For example: base assets 0, patch 10, downloadable content 20, mods 100. Content mounted late, such as a pack downloaded during play, still slots in below mods.

Reading and writing through the mounts:

- `cog_file_read` and `cog_file_stat` ask the matching mounts in order; the first one that does not answer "not found" decides the result.
- If every mount answers "not found", the file's state is `COG_FILE_NOT_FOUND`, separate from `COG_FILE_FAILED` for real errors.
- `cog_file_list` merges the directory from every matching mount. When several have the same name, the highest one wins, matching what a read would return. Mount paths themselves show up as directories in their parent. The entries come sorted by name.
- A list is ready when any matching mount lists the directory, or a mount path lies beneath it; not found when every one answers "not found"; and failed otherwise. A mount that fails is left out while another lists the directory, so a pack still lists over the web's disk, whose list always fails.
- `cog_file_write` and `cog_file_remove` go to the highest-priority read-write mount that matches the path. With none, they fail.
- A write's data is copied at the call. Closing a pending write or remove abandons its result, not the change: its file system still completes it, and suspending waits for it (see Window events and lifecycle).
- On web, the read-only disk file system fetches each read, and a 404 means not found. Stat sends a `HEAD` request, so its size is the response's `Content-Length`, which is wrong where the server compresses. It cannot list, since HTTP cannot: a list fails and says so. Listing, exact sizes and mounts layered without a request per lookup come from packs.
- On web, the read-write disk file system keeps each file as one record of an IndexedDB database named after the app, keyed by its path under the root, so it lists and its sizes are exact. IndexedDB stores bytes as they are, has room for saves and is in every target browser, where `localStorage` holds a few megabytes of strings and the origin-private file system writes synchronously only in workers.

Pack files:

- A pack is a plain archive: a table of contents, then the files' bytes one after another, uncompressed. All numbers are 32-bit unsigned, little-endian:
  - the number of files;
  - for each file: its path's length in bytes, the path in UTF-8 without a terminator, then its data's offset from the start of the pack and its size;
  - the data of every file, one after another.
- Paths are relative and use forward slashes, as everywhere; directories exist only as path prefixes. 32-bit offsets limit a pack to 4 GB; larger content is split into several packs.
- Reads hand out pointers into the pack, with no copy.
- `cog_fs_create_memory(pack)` reads the table of contents at the call. A pack that is truncated, whose data runs past its end, or with a path that is empty, absolute, contains `..`, has an empty component, appears twice or is a file and a directory both, is refused: the call returns 0, with the reason logged and in `cog_get_last_error`.
- `cogtool pack <folder> <out.pack>` writes a pack (see Build). It takes every file under the folder, recursively, with paths relative to it and forward slashes, and skips every name that starts with a dot, folders' too. Paths are sorted by their UTF-8 bytes and no timestamps are written, so the same folder gives the same bytes on every host. Each file's data starts on a 16-byte boundary, padded with zeros, so data a game casts to floats or structs stays aligned; the offsets say where it is, so the format allows it. A name the reader would refuse, such as one containing `..`, an unreadable folder or file, or content past 4 GB fails with a one-line message and exit code 1, and leaves no partial pack: the pack is written beside its path and moved there once whole. `cogtool list <pack>` prints a pack's paths in its order, each with a tab and its size, and refuses one whose table is cut off, whose data runs past its end, or with a path that is empty, absolute, contains `..` or has an empty component. Wrong arguments exit with 2.
- `cog_fs_create_pack(path)` makes a pack file system that reads its pack through the file space on its first operation. Operations under its mount wait until the pack has loaded, and from then on it answers as a memory pack does. Its own read skips every pack file system, itself included, so a pack mounted at the root can read its file from the mounts beneath it, and two packs never wait on each other's load; a pack held inside another is read by the game and given to `cog_fs_create_memory`. A pack that fails to load fails every operation on it, no mount beneath it asked, and the reason is logged once. The pack stays in memory until the file system is destroyed.

One file space:

- Once mounted, file systems lose their identity: the game sees a single tree of paths and never addresses a file system directly. File system handles are used only to mount, unmount and destroy.
- File systems that wrap each other also go through the tree. A game-provided cloud-save file system, for example, keeps its local copy by mounting a disk file system at a private path such as `.cloud-cache/` and reading and writing there.

Rules:

- Every operation is asynchronous and returns a `cog_file` the caller polls. A backend may complete at once, inside its callback, or later from any thread; the path it was given stays valid until it completes. Suspending and quitting wait for its writes and removes, so it completes them through its own work, such as a background job or a thread of its own, never by waiting for a later update or frame.
- Data a backend hands over on a read stays valid until the engine releases it, which happens when the game closes the file. A memory pack can hand out pointers into the pack without copying.
- Destroying a file system unmounts it at once, but its backend is destroyed only after its pending requests complete.
- Paths are UTF-8, use forward slashes, are relative, are case-sensitive, and may not contain `..`. On Windows, a disk file system reaches them through the wide-character calls, with `\\?\` before them, so a path past `MAX_PATH` works too, and lists names in UTF-8. On disks that ignore case, as macOS's and Windows' do by default, the disk file system checks each name's exact case and answers not found on a mismatch, so a game that runs on one system finds its files on all.

## Jobs

A job is work split into items and spread across threads, and for background jobs across frames too. The engine does not know what an item is: the game's item function computes, reads files, decodes, generates data or creates resources as it likes.

- `cog_job_run(fn, payload, count, priority)` calls `fn` once per index from 0 to `count - 1`. The game maps each index to its own data, ids, paths or generators.
- An item returns true when it is finished, or false to be called again later. This lets an item wait for something asynchronous, such as a file read, without blocking a thread: it starts the read, returns false, and finishes on a later call once the data is ready. Compute items simply return true.
- There are two priorities:
  - **High:** for splitting work inside the current update, such as physics over many bodies. The caller usually waits for it right away.
  - **Background:** for work over many frames, such as loading a level. The caller polls it.
- With worker threads, high-priority items always run before background items, so the update job never waits behind a long load. A thread waiting in `cog_job_wait` runs the job's own items, whatever their priority, and of other jobs only high-priority items meanwhile, so a wait on a background job finishes even when every worker waits too.
- In single-thread mode, high-priority items run inline when waited on; any left when the update callback returns run right after it. Background items run on the main thread each frame until the background budget is used. The budget is a soft limit: an item that has started is not interrupted, so one large item can exceed it.
- One global budget, set with `cog_set_background_budget` and 4 ms by default, covers all background jobs, so running several at once never adds up to more main-thread time. With 0, no background item runs on the main thread, so in single-thread mode background jobs never progress. A negative budget does nothing and sets the last error.
- Cancelling a job starts no new items. Items already started still finish, including one that returned false: it is called again until it returns true, so it can close what it holds, such as a pending file read.
- The game must never wait on a job whose items can return false. In the single-threaded web build, a file read can only complete after control returns to the browser, so waiting would hang forever. Such jobs are polled with `cog_job_get_progress` and `cog_job_is_done`. A wait on one is logged, and in single-thread mode it returns with the job unfinished instead of hanging.
- A job's handle answers `cog_job_is_done` and `cog_job_get_progress` until the game releases it with `cog_job_release`, and goes stale then, as an unmanaged resource's does when destroyed (see Resources): a call given it does nothing, returns its zero value and logs the stale use. A finished job is retired at once; a running one is detached, as `pthread_detach` detaches a thread: its items, those returning false too, run to the end, and its memory goes when it finishes. A job never released keeps answering done with its count, at the cost of its slot in the jobs' handle table, so a game that releases its jobs keeps the table at the size of its jobs alive at once. Releasing job 0 does nothing; releasing a job twice is a stale use.
- The engine makes no progress callbacks, so game code is never called from several threads at once except inside its own items.
- Resources created by items follow the rules in Resources below: managed ones belong to their id, unmanaged ones are destroyed explicitly. Loading managed resources by id already runs as background job items, through loaders.

## Threading

- **Main thread:** handles window events and input, owns the GPU device, uploads resources and runs the render callback. It never waits on game work: while an update runs, it skips rendering.
- **Worker threads:** one per remaining CPU core, running jobs. Update is one of these jobs.
- **Update job:** runs the update callback and game logic. It can split work into high-priority jobs and wait for them; while it waits, its thread runs high-priority items itself.
- **Update and render:** never run at the same time, so render reads game state directly, with no frame data or handoff between threads. Update and render therefore do not overlap on the CPU; the update job does overlap with presenting and waiting for the display. Render may use high-priority jobs for CPU work such as culling; only gfx calls are bound to the main thread.
- **Background jobs:** may run during render, so they must not change state that render reads. They produce resources, which are handles.
- **Main-thread-only work:** GPU, window and platform calls happen only on the main thread. Update code reaches them through command queues, and reads input from a snapshot taken at the start of its update. Render code calls gfx directly, since it runs on the main thread.
- **Thread-safe public API:** functions marked `COG_THREADSAFE` in `cog.h` may be called from any thread at once. The rest, such as arena and random-generator functions, must not be used on the same object by two threads at once. A function whose effect belongs on the main thread records it in a queue and returns at once; it never blocks the caller. Creating a resource, for example, fills the handle it is given, copies the data and queues the GPU or audio upload. The handle is usable immediately and draws or plays nothing until the upload is applied.
- **Sync primitives:** the public API offers atomics and a mutex for game data shared between job items. Internally the engine also uses threads and a wait-and-wake primitive to park idle workers. In single-thread mode the mutex does nothing.
- **Locks on the main thread:** the main thread only holds locks for very short sections. In a threaded web build the browser's main thread cannot block, so a lock taken there spins.
- **Single-thread mode:** the same API on one thread. The update job runs inline after rendering, and other jobs run inline on the thread that waits for them. Used wherever threads are unavailable.

### Threads on web

The web build starts single-threaded, since it runs on any page. A threaded build is added later, when a game needs the extra cores.

The points below were checked against the specs, and in Chrome and Firefox, by the [web research](https://github.com/dvoyni/cog/issues/1428); Safari was not run.

- The main thread maps directly onto the browser's main thread, where DOM input, gamepads and the canvas's WebGPU context live. No `OffscreenCanvas` is needed: a worker could draw to the canvas only through one.
- WebAudio is controlled only from the main thread, but the browser renders audio on a thread of its own, where `AudioWorklet` code runs too.
- The browser's main thread cannot block, which the design already respects: `Atomics.wait` throws there.
- Workers are Web Workers sharing WASM memory. Sharing it with a worker needs `SharedArrayBuffer`, which browsers enable only on cross-origin isolated pages: COOP `same-origin` with COEP `require-corp` or `credentialless`, and Safari has no `credentialless`. Some hosts cannot set these headers, such as GitHub Pages; Netlify and Cloudflare Pages can, and itch.io offers them as an option.
- A module with shared memory still loads and runs on a page without the headers; only posting its memory to a worker fails. A threaded build therefore fails when it starts its workers, not when it loads, and `crossOriginIsolated` tells beforehand which kind of page it is on. Whether such pages get a second, single-threaded build, or the threaded build falls back to single-thread mode, is for the threaded build to decide.

## Graphics (gfx)

gfx is a simplified layer over WebGPU, public so games can do custom rendering; scene is built on it. It is the only module that uses `webgpu.h`.

Resources:

- Five GPU handle types: buffer, texture, sampler, shader and pipeline. There are no bind group, layout or command buffer objects. Atlases, sprites and fonts are built on textures, and readbacks are polled results.
- Every create function takes the handle it creates into first: an id's, or one from `cog_new_resource_id` for an unmanaged resource (see Resources).
- Creating, updating and destroying resources is thread-safe and queued: the handle is usable at once, and the work is applied on the main thread before the next render. Inside the render callback, it applies at once.
- The GPU device is made with the window, or with a test's offscreen target, so GPU resources created before the window opens wait for it: they read PENDING until the window, and with it the device, exists, and are uploaded then, in the order they were created. An id holding one stays PENDING until then, so a game that waits for its ids to be ready before opening its window waits forever. In a windowless run they never become ready.
- WebGPU applies all buffer and texture updates of a frame before that frame's draws. Updating one buffer several times during a render therefore leaves only the last contents for every draw. Per-draw data belongs in `data` bindings.
- Destroying a resource still used by the GPU is safe: it is freed once the GPU is done with it.
- A buffer takes any mix of usages, or all of them, and is always a copy source and destination too, for its updates and readback. A buffer created without data is zero-filled by WebGPU, with no upload. WebGPU writes buffers 4 bytes at a time: the initial data is padded, and an update whose offset or size is no multiple of 4, or that ends past the buffer, is refused at the call. Updates are queued like creates, after them; one to a buffer whose id still loads, or reloads after a device loss, is held until its loader's create and applied after its data, in order. A buffer destroyed before its upload never reaches the GPU, and one destroyed in the render callback, after draws that used it, is released once that frame's commands are submitted.
- A render target created with size `{0, 0}` follows the screen size, scaled by `screen_scale`, each side rounded and at least 1: the size the window last reported, or a test's offscreen target's. The engine recreates it when the window is resized, before the next render, at the new size and cleared, and its handle stays the same; a resize to the size it has recreates nothing. It is made once there is a window or an offscreen target, and reads PENDING and size `{0, 0}` until then. A cube, mips or data cannot follow the screen, so such a desc is refused at the call. This is gfx's shared code, reading the platform's window state, so every system's window reuses it. Its old texture is unmade as an atlas's growth unmakes one, dropping the cached bind groups that hold it, so a draw binding it by its handle after the resize samples the new one.
- Compressed texture formats differ between desktop (BC) and mobile (ETC2, ASTC); `cog_gfx_is_format_supported` tells which the device has. The device requests every texture compression the adapter has; a compressed texture whose compression the device lacks fails once uploaded, its reason logged with its id.
- A texture is 2D, a 2D array, a cube, whose six faces are layers in WebGPU's order, +X, −X, +Y, −Y, +Z, −Z, or 3D, whose `layers` are its depth. It has mips, up to a full chain; 4 samples make it multisampled, which only a 2D render target of one mip can be; and it can be a render target and a storage texture, which compute writes. A desc WebGPU forbids is refused at the call, naming the field at fault: a compressed render target, storage or multisampled texture, a storage texture in an sRGB or depth format, a 3D texture in a compressed or depth format, a cube of other than six layers. Compressed sizes are whole 4×4 blocks.
- A texture's `data` fills mip 0 of every layer. An update writes a region of one mip of one array layer, cube face or 3D slice, compressed in whole blocks; WebGPU writes a DEPTH16 texture a whole mip at a time, and never writes DEPTH32F, DEPTH24_STENCIL8 or multisampled ones, whose contents only passes give. Updates are queued like creates, after them, so an update to a texture still uploading lands after its data; one to a texture whose id still loads, or reloads after a device loss, is held until its loader's create and applied after its data, in order.
- A texture from a PNG or JPEG file is created at once, its file copied, and decoded by a background job item under the background budget: until then it reads PENDING with size `{0, 0}` and draws nothing. It is RGBA8_SRGB, or RGBA8 when linear, at the image's size, with a full chain of mips generated from its pixels. Greyscale, palette and 16-bit PNGs decode to 8-bit RGBA, grey in R, G and B, and alpha opaque where the file has none. A file that does not decode fails the texture later, logged with its id. Its updates are held until it has decoded, and applied after its pixels and mips, in order.
- Generating a texture's mips renders each mip below mip 0, of each layer, from the one above, averaging in linear space: an sRGB format decodes as it is read and encodes as it is written. A texture of more than one mip is therefore rendered into as well as sampled. Compressed, integer, depth, multisampled and 3D textures have no mips generated: the call does nothing and sets the last error. Generating is queued as an update is, in order with the updates, so like them it lands before the frame's draws.
- The render callback's target is a texture resource like any other, which only cog destroys: its state reads READY and its size the screen's.
- A sampler has one filter for magnification and minification, a mip filter, one address mode for u, v and w, an optional comparison, which only WGSL's `sampler_comparison` binds, and anisotropy. WebGPU allows anisotropy only with every filter linear, so a sampler asking for it with a nearest filter or mip filter is refused at its create.

Shaders and pipelines:

- Shaders are WGSL only, the one language both browsers and `wgpu-native` accept.
- One shader is one WGSL module with any number of entry points. A pipeline picks its entry points and fixed state: vertex layout, primitive, culling, blending, depth and target formats.
- Several pipelines from one shader give one geometry several passes. A shadow pass usually reuses the color pass's vertex entry point with no fragment stage, which writes depth only.
- Blending is one of a few presets, not the full WebGPU blend state. Faces wound counter-clockwise are in front, as in WebGPU, which is what culling goes by.
- A pipeline's desc is checked at its create, which returns 0 and logs why for what WebGPU would refuse: no vertex or compute entry point, a vertex stride not a multiple of 4, an attribute past its stride, a location used twice, a depth bias on lines or points, blending into an integer format, or samples other than 1 or 4. A compute pipeline keeps only its shader and compute entry point. A depth-only one, with no fragment entry point, has no fragment stage; given colour targets, so it can draw in a pass that has them, it gets an empty fragment stage of gfx's own that writes none of them, which WebGPU allows of a target whose write mask is 0.
- Shader sources go through a preprocessor first: `#include`, `#define` flags, `#const` values and `#if` conditions over the flags. Directives can be written `//#`, so a file stays valid WGSL in an editor. Each file is included once, so shared files never declare things twice, and every line keeps its number, so errors point into the right file.
- The same file gives several variants through defines passed at creation, such as `SKINNED` or `MAX_LIGHTS=16u`. Each variant is its own shader, created into its own handle, such as a sub-id's when one loader makes several. A value is WGSL text, passed through as written, so `16` and `16u` differ. A define with an empty name or value, or a newline, fails the create at the call.
- Includes are read through the file system, which is asynchronous, so a shader is created at once but becomes ready later; it compiles on the main thread once there is a device, so one created before the window opens waits for it. It can be used at once: pipelines made from it draw nothing until it is ready. If preprocessing, reflecting or compiling fails, the error is logged once, on one line, with the file and line it points to, the device's compile errors mapped back from the preprocessed module's lines, and the shader fails (see Errors). A managed shader's own source is named by its id; an unmanaged one's lines read `line N`. A managed shader's id is ready only once the shader is, as for every object a loader creates (see Resources).
- A shader keeps only its reflection: its source is freed once it has compiled, and a reload compiles it again from its loader.
- Includes starting with `cog:` name embedded WGSL sources, such as the scene's shader declarations; they need no file system.
- A game using gfx directly knows its own `@group` and `@binding` numbers and passes them as slots. Finding bindings by name is internal: scene uses it to resolve material bindings once a shader is ready.
- gfx reflects a shader itself, parsing the preprocessed WGSL in C at the level of declarations. For every module-scope resource it reads its group, binding, name, kind and type: a uniform or storage buffer, read or read-write; a texture's sample type and dimension; a storage texture's format and access; a sampler, comparing or not. For each entry point it reads its stage and name, and a vertex entry point's `@location` inputs. Validating stays the device's. Declarations don't show how a texture is sampled, so an `f32` texture is laid out filterable, unless it is multisampled, and a plain sampler filtering; the device requests `float32-filterable` where the adapter has it, so 32-bit float textures can be bound. A texture of a dimension cog's textures never have, such as `texture_1d` or `texture_cube_array`, or a storage texture of a format outside WGSL's own, fails the shader. Each shader's bind group layouts are built explicitly from every binding it declares, used or not, and shared by every pipeline made from it; a group declared identically by several shaders gets one layout, so their bind groups are interchangeable. A writable storage binding is visible to the fragment and compute stages, and every other binding to every stage. Groups 0 and 2 come from cog's own `cog:wgsl/*` declarations, so every scene pipeline shares them.

Bindings:

- A binding is one of a buffer range, a texture, a sampler, or `data`: a few bytes of uniform data that gfx copies into the frame's uniform memory, so small per-draw values need no buffer of their own. `data` must match the WGSL struct layout, including its padding.
- `cog_gfx_set_binding` sets one slot; `cog_gfx_set_group` sets a whole group from an array indexed by `@binding`. Both write into the current binding state, from which gfx builds and caches WebGPU bind groups. A bind setting more than one of buffer, texture, sampler and `data`, or `data` larger than WebGPU's largest uniform binding, 64 KiB, does nothing and sets the last error; `cog_gfx_set_group` then sets none of its array. A bind setting nothing, every handle 0, is ignored silently, and a stale handle is logged.
- `data` is copied as it is set, so each draw reads the bytes set before it, however many draws a frame makes. The frame's uniform memory is blocks of 64 KiB uniform buffers, each `data` at a multiple of WebGPU's 256-byte offset alignment, written to the GPU as the frame is submitted. A block a frame wrote is not written again until the GPU has finished that frame, as sokol_gfx's per-frame uniform blocks, and the memory grows by a block whenever a frame needs more than the blocks free.
- A draw builds the bind groups its pipeline's shader declares from the bindings set. A binding not ready yet makes the draw draw nothing, silently (see Resources); one missing, or of another kind than the shader declares, makes it draw nothing, and is logged naming the binding.
- One WebGPU validation error loses the whole frame, so a draw checks its bindings before it encodes anything, and draws nothing, sets the last error and logs the binding with its group and number when one would be refused: a buffer lacking the usage its declaration needs, `UNIFORM` or `STORAGE`; a range whose offset is not a multiple of 256, that runs past its buffer, that is larger than 64 KiB for a uniform binding, or whose size is not a multiple of 4 for a storage one; a texture of another dimension than declared (2D, 2D array, cube or 3D, by its type), multisampled or not where the declaration says otherwise, or of a format of another sample type; a storage declaration given a texture not created with `storage`, of another texel format, or of more than one mip; a texture the pass renders into; or a sampler comparing where the shader declares a plain one, or the other way round.
- Bind groups are cached by layout and the objects bound, so a draw binding what an earlier one bound reuses its bind group. A shader's first 8 uniform buffers, by group then binding, WebGPU's limit, take dynamic offsets, so draws differing only in `data`, or in a buffer range's offset, share one. A cached bind group goes once an object in it is destroyed or its GPU object replaced under its handle: a grown atlas, a resized screen target, a new device.
- Bindings stay set until replaced or the pass ends, across pipeline changes. This suggests grouping by how often data changes. Scene does it this way: group 0 for scene and per-pass data such as the camera, group 1 for material data, group 2 for the render pipeline's own data. Drawing the same geometry for another camera then only changes group 0.

Passes and drawing:

- Drawing happens only in the render callback, on the main thread, and goes straight into WebGPU's command encoder: there is no recording and replaying.
- A pass names its render targets: up to four color attachments and one depth attachment, all of one size and one sample count, each a render-target texture or the render callback's target, with a mip level and a layer, which is an array layer, a cube face in WebGPU's order or a 3D slice, an optional MSAA resolve texture, and clear or keep: colour clears to its clear colour and depth to `clear.x`. A four-sample attachment has one mip and one layer, so its mip and layer pick where in its resolve texture, a plain one of its format, it lands as the pass ends.
- A pass is checked as it begins, before anything is encoded, since one WebGPU validation error would lose the whole frame's commands. It is refused and logged for a texture without `render_target`, a colour attachment in a depth format or the reverse, a mip or layer out of range, attachments of different sizes or samples, colour attachments taking more than WebGPU's 32 bytes a sample, a depth clear outside 0 to 1, two attachments writing one mip and layer, or a resolve from a texture not multisampled, from a 32-bit float or integer format, which none resolves, into a 3D texture, or of another format or size. A refused pass draws nothing until it ends, and so, silently, does one with no attachment or with a texture not ready yet; the frame's other passes still draw. Ending a pass when none is begun fails.
- The viewport and the scissor take pixels from the target's top left, +Y down, and must lie inside it; the scissor's edges are rounded to whole pixels. Each pass starts with both the whole target.
- One pass is begun at a time: beginning another before `cog_gfx_pass_end` fails, and a pass the render callback leaves begun is ended when it returns.
- A pipeline set in a pass is checked against the pass's targets, its colour formats, depth format and samples, before anything is encoded, since one WebGPU validation error would lose the whole frame's commands: one that does not match is refused and logged, the pipeline set before stays, and the frame's other draws still show. One set outside a pass is checked by each draw in the next.
- The window is the `target` texture the render callback receives. Pipelines that draw to it use `cog_gfx_get_screen_format`.
- The window's target is always an sRGB format, so shaders write linear colour, blending happens in linear space and the hardware encodes. Natively it is the surface's first sRGB format, BGRA8_SRGB before RGBA8_SRGB: BGRA8_SRGB on Windows, Linux, macOS and iOS, RGBA8_SRGB on Android. Where a surface offers no sRGB format, a plain one is drawn through an sRGB view. On web the canvas takes the browser's preferred plain format, with its sRGB variant as a view format, and the target is the sRGB view. If none of these works, the engine cannot start (see Errors). Games do not choose the screen format; HDR, on the Roadmap, brings RGBA16F.
- Colours given as `cog_color` are sRGB-encoded, as colour pickers and CSS give them, with linear alpha; cog makes them linear wherever they reach a shader or a clear. Light and ambient colours are linear `cog_vec3`, since they are intensities.
- The window is opaque everywhere. The canvas's alpha mode is opaque, so the page never shows through, and alpha drawn to the screen is ignored.
- The screen is configured as a copy source, so it can be read back. Its bytes come in its format, in BGRA order on most platforms.
- A texture can be a render target in one pass and be sampled in a later one, but not both in the same pass: a draw binding a texture its pass renders into does nothing and is logged.
- Compute dispatches run in the render callback outside passes, in order with them, so a frame can run compute and then a pass that uses its output. A compute pipeline is a pipeline with a compute entry point. Each dispatch is a compute pass of its own in the frame's commands, using the pipeline and bindings set outside passes. WebGPU synchronises between passes and dispatches itself, so there are no barriers.
- An indexed draw reads the index buffer set, 16-bit or 32-bit. WebGPU needs a strip pipeline's index format for an indexed draw, and the pipeline's desc has none, so gfx makes the strip pipeline again for the index format bound the first time it is drawn indexed with it, and keeps it with the pipeline. Instancing is a draw's instance count, with per-instance vertex layouts and WGSL's `instance_index`.
- Storage buffers are read-only or read-write as the WGSL declares them; vertex and fragment shaders only read them. Textures created with `storage` can be written by compute.
- Indirect draws and dispatches take their arguments from a buffer, usually written by compute, for GPU culling or particles. The buffer has the `INDIRECT` usage, and the arguments lie at an offset that is a multiple of 4, laid out as WebGPU lays them out. Their first instance stays 0, since the device does not request `indirect-first-instance`.
- Every draw and dispatch is checked before it encodes anything, as bindings are, since one WebGPU validation error would lose the frame. A draw outside a pass or with a compute pipeline; a dispatch inside a pass, with a render pipeline, or of more than 65535 workgroups along a dimension; an indexed draw with no index buffer set, one without the `INDEX` usage, or reading past its end; a draw reading past its vertex buffers, or its per-instance ones past theirs, as WebGPU counts what a buffer holds from its stride and its last attribute's end; and an indirect buffer without the `INDIRECT` usage, an offset not a multiple of 4 or arguments past its end: each does nothing, sets the last error and logs why, and the frame's other draws still show. The counts an indirect buffer holds are read only by the GPU, so they are not checked.

Readback:

- `cog_gfx_read_texture` copies a region of a texture back to the CPU, for screenshots (the render callback's target can be read too) or picking (one pixel of an object-id target under the cursor). `cog_gfx_read_buffer` copies a buffer range, for compute results.
- It is called in the render callback, outside passes, and copies the texture as drawn so far in this frame, so a read between two passes shows the first's pixels and not the second's.
- A texture read is a region of one mip of one array layer, cube face or 3D slice, or the whole mip, in any uncompressed colour format or DEPTH32F, as stored: the screen in its format, BGRA order on most platforms. A compressed, DEPTH16, DEPTH24_STENCIL8 or multisampled texture is refused at the call, as is a region outside its mip; a multisampled texture is read through its resolve texture. WebGPU copies a depth texture a whole mip at a time, so a depth region is cut from its mip's copy. A buffer read is a range whose offset and size are multiples of 4, as WebGPU copies buffers, inside the buffer.
- The data comes with its rows tightly packed, though WebGPU copies rows at 256-byte strides: they are packed once the copy is mapped.
- The result is asynchronous: the game polls it from any thread, usually a frame or two later, reads the data, and closes it. Closing a pending readback abandons it: its staging buffer is freed once its copy completes. One pending when the device is lost reads FAILED (see Resources, Device loss).
- Occlusion queries may come later with the same polled model.

Atlases:

- An atlas packs many images into one texture, so everything drawn from it shares one binding and batches. It has one filter, linear or nearest for pixel art, since a shader cannot choose a sampler per sprite; a game mixing both uses two atlases. It has one format, chosen at creation and never compressed, since images are written into it at run time. One-channel R8 suits SDF fonts and masks; RGBA8_SRGB suits sprites.
- It grows by pages: the layers of one 2D texture array, whose handle never changes. The texture is part of the atlas, not a resource of its own: it goes when the atlas does, and the game never destroys it. WebGPU guarantees 8192-pixel textures and 256 layers, which bounds the page size and the page count. An image goes on the first page with room for it, and a page is added only when none has; since WebGPU cannot grow a texture, gfx makes an array of more layers, copies the old pages in and swaps it in under the same handle, and the old one goes once the GPU is done with it. An image larger than a page is refused, and so is one that fits on none of 256 full pages.
- A sprite is one image in an atlas, together with how it is meant to be drawn: its pivot, its 9-slice borders and whether it wraps, all set when it is inserted. Trimming transparent borders is not done. Scene draws sprites; the atlas only stores them.
- Sprites are inserted from raw pixels in the atlas format, or from a PNG or JPEG file decoded in the background. An insert returns the sprite at once; its upload follows. An image goes into an atlas of 8-bit channels, R8, RG8, RGBA8 or BGRA8, sRGB or not, its channels kept in order: a greyscale image's grey goes into R, and an RGB image keeps its red and green in RG8. Its sprite is placed once it has decoded, and until then has size 0 and reads pending; a file that does not decode, or an image larger than a page, fails it, logged naming the atlas.
- An update rewrites a sprite's pixels at its size. One given before the sprite is placed, while its image decodes or its atlas's id loads, is held and applied in order once it is, its size checked then. Destroying a sprite frees its space for later inserts once its writes have landed, so none lands on a later sprite; freed neighbours merge, so a page emptied takes a page-sized sprite again.
- A sprite is a resource like any other. Inserted into an id's handle it is managed: it belongs to that id and goes when the id is unloaded. Inserted into a handle from `cog_new_resource_id`, it is unmanaged, and the game destroys it. Its atlas may belong to another id; a sprite sheet's frames are sub-ids of the sheet.
- Filtering never bleeds: each sprite gets a border copied from its own edge pixels, corners included. Every write of a sprite's pixels, an insert's, a decoded image's or an update's, fills its border the same way.
- Mipmaps never bleed: with N levels, sprites start on multiples of 2^(N-1) pixels and get at least 2^(N-1) pixels of padding, all of it filled, so even the smallest level keeps neighbours apart. A padding of 0 is one pixel without mips and 2^(N-1) with them; a larger one is kept. An atlas has at most a full chain of its pages' mips, and none in R32U, whose mips are not generated. Mips are regenerated for changed pages once per frame, as the frame's draws are submitted, not per insert.
- Wrapping cannot use the sampler's repeat inside an atlas. A sprite inserted with the wrap flag repeats at its pixel size to fill the size it is drawn at. It gets its padding filled from its opposite edges, so filtering across the seam is right, and the shader wraps the UV inside the sprite's region, keeping the unwrapped derivatives so mip selection stays right. The built-in sprite shader does this per instance, so tiled sprites still batch.
- A 9-slice sprite keeps its corners at their pixel size when stretched; its edges stretch along one axis and its center both ways. Drawn smaller than its two borders together, it shrinks them alike, so they meet with no middle. It is still one quad: the sprite shader maps each pixel to its slice.
- A sprite both 9-slice and wrapped keeps its corners and repeats its edges and center at their pixel size between them instead of stretching them, as a tiled frame. Its padding covers only the whole sprite's seams, so with linear filtering the seams inside its middle read the neighbouring slice.
- `cog:wgsl/sprite` gives custom sprite shaders the built-in one's functions: `cog_sprite_sample` samples a sprite's atlas at a point of its quad, sliced and wrapped, choosing the mip from the unwrapped point, and is called in uniform control flow, before any discard, since it takes derivatives. It and `cog_sprite_position` show a flipbook's current frame while the node plays one; a shader reading the sprite's UV itself, through `cog_sprite_uv` or `cog_sprite_pixel`, first takes `cog_sprite_frame`'s sprite (Scene, Flipbooks).
- Fonts use the same path: a font keeps its glyphs as sprites in its own atlas, rasterized when first needed. That atlas and its glyphs are part of the font, not resources of their own.
- Device loss: an atlas keeps no CPU copy of its pixels, which would double its memory. It keeps its layout instead. After a loss the atlas's texture is made again, empty, on the same handle, and each managed sprite's id is requested again: its insert finds the kept sprite and refills its pixels, taking no new place, and an insert whose size differs fails it, logged once. Until its pixels are written again such a sprite reads PENDING, as a font's glyph does until its font has rasterized it again, and its updates are held and applied after them. Nodes using the sprites never notice. Unmanaged sprites stay READY in their places, drawing transparent black, and are the game's to refill, with `cog_gfx_sprite_update` from `cog_on_gfx_lost`. Fonts refill their glyphs themselves.

Fonts:

- A font is a TTF or OTF file, kept in memory, and an atlas of its own for its glyphs. Glyphs are rasterized in the background the first time a text needs them, and kept; `cog_gfx_font_preload` rasterizes a text's glyphs ahead, to avoid pop-in.
- Fonts are read and rasterized by `stb_truetype`, on web too, inside `game.wasm`, where glyphs are rasterized on the main thread and preloading matters most. It reads TrueType and CFF outlines, so TTF and OTF files, but not CFF2 fonts, the axes of a variable font, of which it draws the default instance, hinting or embedded bitmaps. Glyphs are kept by glyph index, not by character, so shaping, when it comes with localization, replaces the character map and kerning without touching the atlas. One font's `stb_truetype` state serves layout and rasterizing on any number of threads at once, and a malformed glyph failing one of `stb_truetype`'s own checks is logged rather than stopping the game.
- A font is ready once its file is read, so its metrics and layout need no device and work in a windowless run. A glyph's sprite is placed in the atlas the first time a text asks for it, and is ready once a background job item has rasterized it and it is uploaded.
- Each font chooses how its glyphs are rendered, and one size it rasterizes them at, its raster size: an em, in pixels.
  - SDF (the default) stores distance fields in an R8 atlas: drawn at any size it stays sharp, and outlines cost nothing extra. The field is built from a coverage raster at twice the raster size through a distance transform, which is right for every outline. It holds distances only up to its spread, which the font sets from the widest outline it allows, 1/8 em unless it asks for more; a wider outline is clamped.
  - Bitmap stores antialiased coverage in an R8 atlas: the sharpest small text, exact when drawn at its raster size and softer when scaled. A game wanting crisp text at two sizes creates two fonts from the same file.
  - Pixel stores hard-edged glyphs with nearest filtering, for pixel fonts: crisp at whole multiples of its raster size, which is then the font's design size. Glyphs are rasterized with the pen and baseline on whole pixels and their coverage thresholded at half, and layout keeps pens and baselines on whole design pixels.
- One raster size per font means atlas memory depends only on which glyphs are used, never on how many sizes are drawn, so glyphs are never evicted.
- Font atlases have no mips. The text shader widens each glyph's edge by its screen-space derivatives, so SDF text drawn small stays smooth; small still text that must be crisp uses a bitmap font at its size.
- Fallback fonts give the glyphs a font lacks, such as CJK or symbols, and chain. A glyph comes from the first font of the chain that has it, and a character none has is the font's own missing glyph. Fallback glyphs are rasterized into the atlas of the font in use, at its raster size and in its rendering, and kept by fallback font and glyph index, so a text always draws from one atlas; layout uses the fallback's metrics.
  - A font's fallback is kept by handle, so an id's font, still loading or unloaded, can be one, giving glyphs while it is loaded; a font made into a handle from `cog_new_resource_id` and destroyed leaves every chain, its own fallback taking its place. A fallback closing a cycle, a font as its own included, is refused.
- A font's metrics are in ems, from its `hhea` table: its ascent above the baseline and its descent below it, both positive, and its line height from baseline to baseline.
- Layout and measuring use only the font's metrics, never the glyph pixels, so they are synchronous and exact at once, on any thread. Text is UTF-8, laid out left to right with the font's kerning, wrapped at word boundaries and at line breaks, and aligned left, center or right. Right-to-left and complex scripts, such as Arabic and Indic, come with localization.
  - Kerning is the `kern` table's or GPOS's pair adjustments, through `stb_truetype`, between two characters drawn from the same font of the chain.
  - A line breaks at every `'\n'`, and, with `max_width` set, before a word that would end past it, so a line breaks at spaces and never inside a word; a word wider than `max_width` keeps a line of its own and overflows it. Spaces are U+0020 alone: other control characters place nothing, and a text with no spaces, such as Chinese, wraps only at line breaks until localization brings Unicode's line breaking.
  - A line's width runs to the end of its last character other than a space, so trailing spaces, such as those a wrap leaves at a line's end, widen nothing, though they keep their places for carets. `letter_spacing` adds to every character's advance, the last's included.
  - Each line's box is the font's line height times `line_height`, its ascent, descent and line gap centred in it, so baselines are `line_height` font line heights apart and the block is its lines' boxes high. It is `max_width` wide when it wraps, else as wide as its widest line. Lines align within that width, and `pivot` places the block around the origin as for sprites: from its centre, in block sizes, +Y up.
  - A pixel font keeps everything on whole design pixels: its kerning, letter spacing and line height, and each line's place in the block and the block's around the origin, as well as its pens and baselines.
- `cog_gfx_font_layout_text` gives each glyph's sprite, place and byte offset, so UI outside the engine can place carets, select text or draw glyphs its own way.
- The built-in loader for `*.ttf` and `*.otf` creates SDF fonts. A game wanting bitmap or pixel fonts registers its own loader for a more specific pattern, such as `fonts/pixel/*.ttf`.
- `cog:fonts/default` is JetBrains Mono, an SDF font rasterized at 32 pixels per em from a Latin-1 subset of about 16 KB, so debug text works with nothing loaded. It is under the SIL Open Font License, so a shipped game carries its copyright and license text beside cog's own notice.
- Device loss: a font keeps its file, so it re-rasterizes its glyphs itself, in the background, fallback glyphs included, each into its kept place, under the same sprite: its layout gives the same sprites as before.
- Later: rich text (inline colors, styles and icons), MSDF for sharper corners at large sizes, color emoji in an RGBA atlas, and BMFont and image fonts.

## Audio

Three concepts:

- **Sound:** audio data, a resource created into a handle like any other. Sounds are created from an encoded file: Ogg Vorbis, MP3 or WAV. Ogg Vorbis is the recommended format.
- **Voice:** one playing instance of a sound. Playing a sound five times gives five voices. Most voices are fire-and-forget: a voice ends by itself unless it loops, and its handle then goes stale, so later calls on it do nothing.
- **Bus:** a mixing group with its own volume and pause, such as music, effects or UI. Buses form a tree under the master bus, so "music at 50%" or "pause all effects in the pause menu" is one call. Voices and buses are runtime objects, not resources, so they take no resource id.

Decoded or streamed:

- A sound is either decoded once into memory, for short effects that play often and many at once, or kept compressed and decoded while playing, for music and long ambience. The game chooses with the `stream` flag.
- Decoded sounds start instantly and cost no CPU to play. Streamed sounds use about a tenth of the memory, and each playing one costs a little CPU: a three-minute track is about 3 MB compressed against 35 MB or more decoded, and about 69 MB on web, where decoding gives 32-bit floats.
- Streamed sounds stream from memory, not from disk: the compressed file stays in memory with the sound.
- A sound's format is told by its bytes, whatever its id's extension: Ogg Vorbis by its first page, WAV and MP3 by miniaudio's decoders, each of which takes only its own. Bytes of none of the three fail the sound, logged with its id. A decoded sound reads `READY` once it is all decoded, a streamed one once its header is read, and its duration is known from then on.
- Natively, each voice of a streamed sound decodes its own place, ahead of the mix, into a ring of about half a second that a background job item refills whenever less than half of it is left, so nothing decodes on the output's thread. A looping voice's decode goes back to the start right after the last frame, so its seam has no gap. A voice whose ring has run dry renders silence, holding its place, until it is refilled. Without a device, as in tests, the thread rendering the mix decodes each voice's frames as it needs them, so what it renders never depends on how fast a job ran.

Playing:

- Every audio function can be called from any thread. Calls are queued and applied by the audio backend; nothing waits.
- Natively, the mix is miniaudio's engine, rendered on its output's own thread, which applies the queued calls before each render. Each voice and each bus is a node of its graph, a voice's mixed into its bus's and a bus's into its parent's, the master's into the engine's endpoint. The engine runs at 48 kHz, which miniaudio converts for an output at another rate, and apart from its output, so the output can close and another open with every voice kept where it was. The output opens once the first voice is played, so a game that plays nothing opens none. Native single-thread mode, whose locks do nothing, opens no output: its voices play nothing.
- Volume changes and stops take a fade time, so the game needs no per-frame ramping, and starting or stopping never clicks. Fades are linear in amplitude, on every platform.
- Pitch scales the rate: 2 is an octave up, playing the sound in half the time. Natively each voice resamples its own sound, by linear interpolation, at its pitch and its sound's rate over the mix's, so at pitch 1 a sound at the mix's rate plays back sample for sample.
- A paused voice renders silence and holds its place and its fade; it is still playing, and goes on from the same sample when unpaused. A stop ends at once a voice that renders nothing, paused, itself or by a bus above it, or still waiting for its sound, and while a stop fades, volume changes are ignored. A voice that has ended, by itself or stopped, is stale: calls on it do nothing and log nothing.
- A voice's level is its own volume times the volume of every bus up to the master. A bus's volume fades as a voice's does, linear in amplitude, and goes on fading with nothing playing under it.
- Pausing a bus pauses every voice and bus under it, each holding its place and its fade, without changing their own pauses: a voice paused on its own stays paused when its bus is unpaused, and the others go on from the same sample.
- Bus 0 is the master: a bus created under 0 nests under it, and setting the volume or pause of 0 sets the master's. The master cannot be destroyed, so destroying 0 does nothing. Destroying a bus stops its voices at once, their handles going stale, and moves its child buses to its parent, each keeping its volume, fade and pause.
- A destroyed bus is stale: calls on it do nothing and are logged, and `cog_sound_play` on it and `cog_bus_create` under it return 0 and set the last error.
- A value out of range, such as a negative volume, fade or distance, a minimum distance above the maximum, a pitch not above 0, a pan outside −1 to 1 or a position that is not finite, makes the call do nothing and sets the last error, and makes `cog_sound_play` return 0.
- Spatial voices are positioned in 3D relative to the listener, usually set from the camera, or kept in place by a scene node with a listener attachment. Volume falls off between the voice's minimum and maximum distance, and the voice is panned by direction.
- cog computes a spatial voice's gain and pan itself, from the listener and the voice, with the same code on every platform, so a sound plays alike natively and on web. The backends receive only volume and pan: natively, miniaudio's spatializer is off and cog applies its own gain per channel; on web, a voice is its source, a gain node, a channel splitter with a gain per side and a merger, then its bus.
- Falloff is inverse and clamped, as OpenAL's and miniaudio's default: gain = min / d, with the distance d clamped to the voice's minimum and maximum. The voice is at full volume up to the minimum and holds the maximum's level beyond it, −40 dB at the defaults of 1 and 100, so a far voice is quiet but not silent; a game that wants silence beyond a range stops the voice.
- Direction: the listener faces −Z with +Y up, as a camera does. A spatial voice's pan is the sideways part of its direction in the listener's frame, so a voice on the listener's right pans right, and one ahead, behind, above or below stays centred. The gain and pan follow the listener and the voice's position from the next render on; moving either never changes the pitch.
- Pan: a mono sound pans with equal power, −3 dB per side at the centre. A stereo sound balances: the far side fades and the near side stays. A sound of more than two channels is mixed down to stereo as it is decoded. A spatial voice mixes a stereo sound to mono, the average of its sides, before panning it by direction, and ignores its own pan. There is no doppler, since WebAudio has none.
- On web, decoded sounds are decoded by the browser's `decodeAudioData`, off the main thread; a file the browser refuses is decoded by cog's own decoders in `game.wasm`. Streamed sounds play through an `AudioWorklet` fed by those decoders, so their formats and gapless loops match native: cog decodes ahead each frame and keeps about half a second queued, so a long frame does not starve it. The worklet's processor ships inside `cog.js`.
- Audio pauses by itself while the app is suspended and resumes with it: as the app suspends, its output closes and the mix holds each voice where it was; at the resume the default output, as it is then, opens, and each voice goes on from the same sample. Pauses the game set, on voices or buses, stay as they were. On focus loss the game decides, through `cog_on_window_focus`.
- When the system's audio output changes, for example when headphones are unplugged, playback moves to the new default output. The system tells cog, Core Audio on macOS, and the main thread closes the output and opens the default anew, the voices going on from where they were. That part is shared: each system adds only its notices.
- On iOS the audio session's category is Ambient: the game's sound mixes with other apps' audio and follows the silent switch.
- With no audio output at all, a warning is logged once and the game runs silent: sounds still load, voices play nothing, and sound starts if an output appears later. Natively, miniaudio's null backend stands in for the output, pulling the mix at the pace of real time, so voices still advance and end. The warning comes again only once an output has opened and gone.
- On web, browsers allow audio only after the first click or key press. Voices started before that begin at the first input.

Later: effects on buses (low-pass, reverb, echo), starting voices at an exact time, loop points inside a sound, and creating sounds from raw samples.

## Scene

Scene only draws. It holds what should be seen as a tree of nodes, and renders it. Game logic and game state live outside scene, in whatever form the game chooses, and the game mirrors what should be seen into nodes from its update. Scene has no update of its own.

Scenes and nodes:

- A game can have several scenes, such as the world and the UI, each rendered by a render pipeline into a target. Each scene has its own nodes.
- A node is an id: a 32-bit slot index plus a 32-bit counter, like pool ids. The index gives direct access to the node's data, which stays packed in arrays as slots are reused; the counter makes a destroyed node's handle stale, so calls with it do nothing.
- Nodes form a tree within their scene. Each node has a local transform relative to its parent: position, rotation and scale. Its world transform combines its parents' transforms with its own.
- Destroying a node destroys its children. Moving a node to another parent keeps its local transform, so it moves with its new parent.
- A hidden node hides its children too. Layers are a bit mask per node; a camera draws only nodes whose layers share a bit with its own mask.
- Each node holds one 64-bit value of the game's own, such as an entity id or a pointer, so a node a raycast finds leads back to the game's object. Scene never reads it.
- Every scene has a root node, which cannot be destroyed or moved; nodes created without a parent go under it. The tree can be walked from the root through first children and next siblings, in creation order.
- A node's position, rotation and scale can be set together or one at a time. Its world transform is computed on request when it or a parent changed, so the game can read it from its update.

Picking:

- `cog_scene_raycast` finds the nearest node whose world bounds a ray enters, and `cog_scene_raycast_all` finds every such node, nearest first. Together with `cog_node_get_camera_ray`, this picks what is under the mouse or a touch.
- Only visible nodes with a mesh are tested, and only those whose layers share a bit with the given mask, so a game can pick the world without the UI or the reverse.
- The test is against bounds, not triangles: meshes live on the GPU, and keeping their triangles on the CPU would double their memory. Triangle-precise picking may come later, for meshes that ask to keep a CPU copy.
- A hit is where the ray enters a node's bounds. Bounds holding the ray's origin are never entered, so a camera inside a room's bounds still picks what is in the room, and bounds behind the origin are not hit. A node whose mesh is not ready yet, such as one whose id still loads, has no bounds and is not hit.
- World bounds are the mesh's bounds under the node's world transform, computed on request as the transform is, so a raycast sees the nodes the update moved before it.

Debug drawing:

- Debug shapes are the one immediate-mode exception: lines, wireframe boxes and spheres, and text, in world space or as an overlay at a target pixel. They live for a frame or a few seconds, come from code that owns no nodes, such as physics, AI and raycasts, and never take part in batching or culling, so nodes would be the wrong shape for them.
- The calls are thread-safe, so jobs running during update can draw too. Shapes are collected during an update and drawn by every render until the next update starts, which clears them: several renders between updates show the same shapes, and several updates per render show only the last one's. A shape given seconds stays that long, for one-off events such as a raycast.
- Shapes are depth-tested, and their hidden parts are drawn faint, so they read both in front of and behind geometry without a flag.
- Text uses `cog:fonts/default` at 16 pixels per em times the window's scale, whatever its distance. Its block's top left lies at its target pixel: the one given for an overlay, which spans the whole target whatever the camera's viewport, as mouse positions do; and for world text, the one where its position appears, so it faces the camera and keeps its size near and far, depth-tested at that position. Its lines break at `'\n'`, and it is copied at the call, so a buffer freed right after it still draws.
- Only cameras whose layers share a bit with the scene's debug layers draw debug shapes, all by default, so a UI camera can leave world shapes out.
- They have their own embedded shader, `cog:shaders/debug`: colored lines, and glyphs from the default font's atlas. It is not a material shader and needs nothing from the pipeline, so `cog_scene_draw_debug` works in any color pass.
- The forward pipeline draws them last in each color pass; a custom pipeline calls `cog_scene_draw_debug` after a color pass's `cog_scene_draw`, which draws them in a gfx pass of its own over what the pass's targets hold, so it is never called inside a gfx pass the game began.
- Debug drawing stays in release builds and costs nothing unused; a game that wants it gone wraps the calls.
- Later: rays, arrows, crosses and frustums, as wrappers around lines.

Meshes:

- A mesh is a resource: one interleaved vertex buffer, optional indices, and bounds. It draws a triangle list.
- Its layout is up to 16 vertex formats, one byte each, where the array index is the shader's `@location`. Any formats WebGPU supports can be mixed, and locations can be skipped. Offsets are implied: attributes follow each other in location order, each aligned to its size up to 4 bytes, and the stride is rounded up to 4.
- Location 0 is the position. Scene computes the bounds from it for culling and picking, in any format: floats, half floats and normalized values as the shader reads them, integers as their values, and components the format lacks as 0.
- Indices are always given as 32-bit; scene stores them as 16-bit when they all fit, and decides again at each update.
- An update keeps the layout and may change the counts. It makes new buffers, and the mesh draws, and its bounds give, what it had until they are uploaded, at the next frame or at once inside the render callback; updates land in the order they were made. A gfx vertex layout holds 8 attributes, so a shader reading more of a mesh's locations reads the rest through a second layout over the same buffer.
- Separate vertex streams and custom offsets are not supported in scene; gfx still offers full vertex layouts.
- Per-node data for instancing, such as world transforms, does not use vertex attributes, so a mesh always has all 16 locations.

Materials:

- A material is a resource: a shader, its render state (blend, culling, depth) and its bindings. Bindings are set by name with `cog_gfx_bind`, so a material can hold any uniform data, textures, samplers or storage buffers its shader declares. Setting a name again replaces its binding, and data is copied at the call. Names are resolved once the shader is ready; a name the shader does not declare is logged then.
- Its blend mode also decides draw order: opaque materials draw front to back, the others back to front, by the centre of each node's world bounds along the view. Blended nodes at equal depth draw in tree order, depth first, so sprites at one z draw as the tree orders them; a material that writes depth hides what is drawn after it at its own depth, so scene's sprite and text materials write none. A blended run starts a new instanced draw wherever that order changes mesh or material, so the order always holds and nodes batch as far as it allows.
- Built-in and user shaders follow the same contract. Group 0 belongs to scene: the scene data (camera, time, ambient light), the per-node data (world transform, animation start), the material instance data and the lights. Group 1 belongs to the material. Group 2 belongs to the render pipeline. Vertex inputs are whatever the mesh layout declares. A shader declares group 0 with `#include cog:wgsl/scene`, and only declares the material instance data binding itself, with its own struct.
- The built-in shaders are ordinary shader resources with reserved ids: `cog:shaders/unlit`, `cog:shaders/lit`, `cog:shaders/sprite` and `cog:shaders/text`. They read vertex attributes at fixed locations (position, normal, UV, tangent, color, joints, weights) and adapt to the ones a mesh has: scene makes one variant of the shader, from defines, for each set of those attributes the meshes drawn with it have, shares it between meshes with the same set, and draws a mesh with a new set once its variant is ready. A location a shader does not read, or one in an integer format where it reads a float, is left out. WebGPU fills the components a format lacks with 0, and alpha with 1, so a 2-component position or a 3-component colour reads as the shader's vector. Unlit multiplies the material's colour, its texture and the vertex colour; a mesh without UV leaves the texture out, and one without colour draws as if white. A node with a mesh and no material uses the `cog:materials/default` material, white and lit. Lit uses the metallic-roughness model, matching glTF: the BRDF of the glTF 2.0 specification under each visible light whose layers share a bit with the node's, with KHR_lights_punctual's range falloff and spot cone, each light scaled by its colour times its intensity, plus the scene's ambient light times the base colour, plus the material's emission. The base colour is the material's times its texture and the vertex colour; metallic and roughness are the material's times the B and G of their texture, and a normal texture tilts the normal in tangent space. A mesh without UV leaves the textures out, one without normals, UV or tangents leaves the normal texture out, and one without normals is shaded flat, each triangle by its own normal, as glTF has it. `cog:wgsl/lighting` holds lit's lighting functions, so a custom shader lights the same way. A simpler lit shader may be added later. The built-in shaders provide the passes of every built-in pipeline.
- Passes are names. A pass named `color` uses the entry points `vs_color` and `fs_color`; a pass whose fragment entry point is missing draws depth only, as shadows need. A material without the pass's vertex entry point is skipped in that pass. Pipelines can invent their own passes, such as `outline`.

Instancing:

- Nodes that share a mesh and a material are drawn as one instanced draw. Shaders find each node's data with `instance_index`.
- Per-node values that the shader needs, such as an atlas frame or a tint, are material instance data: raw bytes per node, up to the size the material declares, starting zeroed. Each write gives an offset and changes only its own bytes, so several writers share one block: a sprite owns the start, and a custom material its fields after it. The game keeps its C structs in step with the WGSL structs. This keeps per-node values out of the material, so a thousand sprites with different frames and tints still share one material and one draw. The nodes of one draw have their instance data packed one after another, so a material's instance size is its shader's instance struct as WGSL lays it out, padding included.

Cameras:

- A camera is an attachment. Its node's world transform places and aims it: it looks down the node's -Z axis with +Y up. The camera itself only describes the projection and where the image goes.
- Perspective cameras take a vertical field of view. Orthographic cameras take the world height they show; 0 means the viewport's height in pixels, so one world unit is one pixel, for pixel-perfect 2D.
- The aspect ratio always comes from the viewport's size in pixels. Scene keeps a depth buffer for each target the forward pipeline draws cameras into, sized to it and made again when that size changes, and every camera drawing into that target shares it; it goes once no camera draws into the target for a frame. A custom pipeline passes its own depth target.
- A camera draws into the target given to the render pipeline, or into its own render-target texture, for minimaps or mirrors, which other materials can then bind. A viewport picks part of the target, for split screen, measured from the target's top left, each edge rounded to a whole pixel, so viewports sharing an edge neither overlap nor leave a gap.
- A camera draws only nodes whose layers share a bit with its own. Cameras of a scene draw in ascending order. Each clears color and depth unless told to keep them, so a later camera can draw a UI layer over the world. A UI can also be its own scene, rendered after the world.
- A camera keeping depth tests against what the earlier cameras drew into its target in the frame. The first camera drawing into a target in a frame clears all of its depth even so, whatever its viewport, since what the buffer holds is the last frame's.
- A camera clears only its viewport. A pass's load clears the whole target, so where the viewport leaves part of it out, the forward pipeline keeps the target and draws `cog:shaders/clear` over the viewport instead. A custom pipeline drawing split screen through `cog_scene_draw` clears its viewports itself.
- Target pixels are positions in the target a camera draws into: (0, 0) is its top-left corner and (w, h) its bottom-right, with +Y down, as mouse positions and gfx's viewport and scissor are. A camera's viewport does not change them, so the mouse position over the window is already a target pixel for every camera that draws to the window.
- `cog_node_get_camera_ray` turns a target pixel into a world ray for picking. It returns whether the pixel is inside the camera's viewport and gives the ray either way, extended past the viewport's edge, so split-screen picking asks each camera until one says yes. The ray starts on the near plane, so a raycast along it never finds what is nearer than the camera shows.
- `cog_node_get_camera_target_pixel` gives the target pixel where a world position appears, for anchoring UI to objects. It returns whether the camera shows the position: inside its viewport and between its near and far planes. Whether geometry hides it is not tested, and layers do not apply to a position. The pixel is given either way. A perspective projection would mirror a position behind the camera through the centre, so its pixel is mirrored back onto the position's side: clamped to the edge, it places an off-screen marker that points the right way. A position in the camera's own plane gets a pixel far outside the target in its direction.
- Both use the target size of the camera's last render; before its first render, both return false and give zeros.
- Later: multisampling and HDR, with post-processing.

Lights:

- A light is an attachment of three fixed types: directional, point and spot. Its node places it; directional and spot lights shine down the node's -Z axis.
- A light only describes itself: color, intensity as a plain multiplier, range, cone angles, layers, and whether it should cast shadows. Nothing in it names a rendering technique; shadow map sizes and similar settings belong to the render pipeline, and a pipeline without shadows ignores the request.
- A light affects only nodes whose layers share a bit with its own, so a UI or a first-person weapon can stay unlit by the world. `CogNode` and `CogLight` in `cog:wgsl/scene` carry their layers, and the lit shader skips a light whose layers share no bit with the node's.
- Each scene also has an ambient light: a flat color. Environment lighting from an image may come later.
- Hiding a light's node, or a node above it, switches the light off: it gives no light and no camera lists it, until the node is shown again.
- Scene collects the lights, computes their world positions and directions, culls them per view by range, and gives shaders the visible ones in one array in group 0. Every pipeline reads the same array. A camera's visible lights are listed in no particular order.

Render pipelines:

- Scene owns the data: nodes, attachments, transforms, lights. A render pipeline owns the technique: which passes are drawn, into which targets, and how shadows are made. Lights are therefore the same for every pipeline.
- A render pipeline is a plain function that renders a scene into a target. cog provides the forward pipeline, `cog_scene_render_forward`, and a deferred one later. A game's own pipeline is its own function, built from the same public calls as the built-in ones, so it can do anything they do.
- Every pipeline first calls `cog_scene_prepare`, which does the work all pipelines share: it advances the scene clock, computes world transforms, moves sound emitters and the listener, and culls and uploads lights. It does this once per frame per scene, so a scene drawn by two pipelines, or prepared by the game first, is never prepared twice.
- A pipeline then draws passes with `cog_scene_draw`. A pass has a name, a view (a camera node, or explicit matrices such as a light's shadow view), targets, and the pipeline's own bindings in group 2. Scene culls the nodes for that view by their world bounds, their meshes' bounds under their world transforms, sorts them by their materials' blend modes, batches them into instanced draws, and draws them in one gfx pass.
- Each material draws through one gfx pipeline for each pass name, mesh layout and set of target formats and samples it is drawn with, carrying its render state: blending, culling, depth comparison and depth writes. It is made the first time it is drawn so and reused on later frames, so a pass's targets need not be known before it is drawn. A material whose shader is not ready yet draws nothing, and starts drawing once it is.
- To plan its passes, a pipeline reads the scene's cameras in order, the lights visible to each camera, and their attachments and world transforms.
- The forward pipeline draws a `color` pass per camera, in order, and has no group 2 of its own. It has no shadows yet; they come in v0.4 (see Roadmap).
- Different scenes can use different pipelines in the same frame, such as a deferred world and a forward UI.

Attachments:

- Each node can carry at most one of each kind: mesh, material, light, camera, sound emitter, sound listener and animation. A node that needs two meshes gets a child node for the second.
- The set of kinds is fixed. A way to add custom kinds, such as particles, may come later.
- Each kind keeps its records in a table of its own, packed and indexed through the node, and a node holds a bit per kind it carries. A pass walks only the tables it needs, so a node costs only what it carries. Every kind implements the same private interface: removing a node's record, clearing its scene, and its part in preparing, drawing and bounds. Adding a kind is a new table, with no change to nodes or to the other kinds.
- Sprites, models and text are helpers that set the right combination of attachments, not kinds of their own. A flipbook is not even a helper: it is a sprite playing a flipbook animation. Beside a sprite node, scene privately keeps only what the helper needs: the sprite it waits for, and whether its color is set.

Sprites:

- `cog_node_set_sprite` turns a node into a sprite in one call: it sets the quad mesh, writes the sprite's description at the start of the material instance data, and sets the sprite material for the sprite's atlas unless the node already has a custom material.
- Scene keeps one sprite material per atlas: the built-in sprite shader, alpha blending writing no depth, the atlas texture, and a sampler with the atlas's filter, nearest for pixel art. All sprites of one atlas therefore share a mesh and a material, and draw as one instanced draw, whatever their pages, sizes and colors.
- The size is in world units, and defaults to the sprite's pixel size, so one unit is one pixel with a pixel-perfect camera. A 9-slice sprite stretches to the size while its corners keep their pixel size, and a wrapped one repeats at its pixel size to fill it (Atlases, in Graphics); other sprites scale. Mirroring is a negative node scale.
- The pivot, from the sprite's desc, is the point of the sprite that sits at its node: measured from the sprite's centre in sprite sizes, +Y up, so (0, -0.5) stands the sprite on its node. A sprite node is culled by where it draws: its mesh's bounds scaled to its size around its pivot.
- A color multiplies the sprite, for tints and fading. It is white until one is set, and stays when the sprite changes.
- A sprite not placed yet, its image still decoding or its id still loading, is set on its node once it is placed, as if given then, with no further call from the game: at its own pixel size for a size of {0, 0}. Until then the node has no mesh, so it draws nothing. A later sprite replaces the one it waits for.
- A custom sprite material, such as a dissolve or an outline, extends the sprite rather than replacing it. Its shader includes `cog:wgsl/sprite` and declares its instance struct as `CogSprite` followed by its own fields; its instance size is `COG_SPRITE_INSTANCE_SIZE` plus theirs. It places the quad with `cog_sprite_position` and samples the atlas, bound as `atlas_texture` and `atlas_sampler`, with `cog_sprite_sample`, so its 9-slice and wrapped sprites draw as the built-in shader draws them. The game writes those fields from that offset, and changing the sprite later rewrites only the sprite's part and keeps the material. Nodes sharing a custom material still batch.

Flipbooks:

- A flipbook animation is a list of frames, each a sprite of one atlas, with a duration per frame or one frame rate for all. Uneven timings, as exported by tools like Aseprite, are kept exactly. The frames go to the GPU as a table: each frame's page, UV, size, pivot and end time.
- A flipbook is a sprite node playing a flipbook animation. While it plays, the sprite shader finds the current frame from the time since the start and takes the page, UV, size and pivot from it; color, 9-slice and the fields of a custom material still come from the node's instance data. So flipbooks batch with still sprites of the same atlas, and a custom sprite material works on them unchanged. `cog:wgsl/sprite`'s `cog_sprite_position` and `cog_sprite_sample` find the frame through `cog_sprite_frame`: scene writes each sprite instance's index in its draw into its `CogSprite` as it uploads it, so they read the node's animation themselves, and a flipbook's data starts with a mark that tells it from other formats, so a sprite node playing any other animation shows its own sprite. The frame is the first whose end lies past the time into the flipbook, else the last.
- With size {0, 0}, each frame keeps its own pixel size, so frames of different sizes don't stretch. Culling uses the largest frame.
- A flipbook is played on a sprite node of its frames' atlas, since the node's material binds that atlas.
- `cog_animation_create_flipbook` returns at once, as other creates that take resources do, and waits for frames not placed yet, decoding or their id loading; its table is filled once all are, on the main thread. A frame that fails, or frames then found in several atlases, fail the animation, logged with no last error; frames placed already in several atlases, a stale frame, or no duration nor frame rate fail the call. Until it is ready, nodes playing it show their own sprite and `cog_animation_get_flipbook_frame` gives 0.
- Flipbooks cut from one animation to the next: a fade is ignored, since blending two frames reads as a smear.
- `cog_animation_get_flipbook_frame` tells game logic which frame is shown at a time, from the end times kept on the CPU, for hitboxes or footstep sounds.
- Later: an Aseprite loader, ping-pong playback, and billboarding.

Text:

- `cog_node_set_text` turns a node into text in one call: it gives the node a mesh of glyph quads, which the node owns and which is rebuilt whenever the text, font or style changes, and only then, writes the text's description at the start of the material instance data, and sets the text material for the font unless the node already has a custom material. The mesh goes with the node, or once the node is given another mesh, which ends its text. The glyph mesh holds each corner's position at location 0, its UV on the atlas's page at location 2, and the page, a `u32`, at location 7.
- The text is laid out with `cog_gfx_font_layout_text`, its wrapping, alignment, spacing, pivot and kerning, once its font is ready: at once, or, for a font whose id still loads, which is no error, by the first frame that finds it ready, with no call from the game. A font that fails, or goes, lays out nothing.
- Scene keeps one text material per font: `cog:shaders/text`, alpha blending writing no depth, the font's atlas, and the sampler its rendering needs, nearest for pixel fonts. Each text node is one draw.
- The size is the em size in world units, so one unit is one pixel with a pixel-perfect camera. The pivot places the text block around the node, as for sprites.
- A color multiplies the text, white by default. SDF fonts also take an outline, with its own color and a width in ems, clamped to the font's widest outline, `max_outline`; bitmap and pixel fonts ignore it. Both are kept through changes of text, and given to a node with no text they log.
- A text node appears once every glyph it needs is rasterized, fallback glyphs included, never half drawn: its laid-out glyphs wait until then, and a change keeps the text drawn before until the new one is whole.
- `cog:shaders/text` draws the three renderings through `cog:wgsl/text`'s `cog_text_color`, by the rendering `CogText` carries: an SDF glyph's edge, and its outline's, widened by the field's screen-space derivatives to about a pixel, so it stays sharp drawn large and smooth drawn small; a bitmap glyph's coverage as it is; and a pixel glyph's hard edges, whole or nothing.
- A custom text material, such as a gradient or a wave, extends `CogText` as custom sprite materials extend `CogSprite`: its shader includes `cog:wgsl/text`, declares its instance struct as `CogText` followed by its own fields, and reads its glyphs' colour with `cog_text_color`; its instance size is `COG_TEXT_INSTANCE_SIZE` plus theirs, and it binds the font's atlas as `atlas_texture` and `atlas_sampler`. The game writes its fields from that offset, and changing the text rewrites only `CogText`.

Time and animation:

- Each scene has a clock. `cog_scene_prepare` advances it by the real time since the previous frame, multiplied by the scene's time scale. A time scale of 0 pauses the scene. A scene that is not rendered keeps its time.
- An animation is a resource: a block of data on the GPU plus a duration. Scene does not interpret the data; the material's shader does. So built-in and user animations are the same thing: `cog:shaders/sprite` reads the flipbook format, `cog:shaders/lit` will read the skeletal format, and a user shader can define its own, such as vertex animation textures or a waving flag.
- An animation's data also stays in CPU memory, since keyframes are small: each `cog_scene_prepare` packs the data of every animation its nodes play into group 0's `animation_data`, each once, and so packs it again after a device loss. A node's `data_offset` is where its animation's data starts there, in `u32`s.
- Playing an animation only stores its start time, taken from the scene clock, with its speed and whether it loops. Shaders get the scene time and each node's animation fields, and compute the frame or pose from the time since the start. Nothing changes on the CPU while an animation plays.
- The speed is the node's: 1 by default, and kept for the animations it plays next. The time into an animation is the scene time times its speed less its stored start, so a speed of 0 holds it and a negative one plays it backwards; it wraps at the duration when the animation loops, and is held between 0 and the duration when it does not. `cog:wgsl/scene`'s `cog_animation_time` computes it on the GPU as `cog_node_get_animation_time` does on the CPU, so shaders need not know how the start is stored.
- Playing a new animation can fade from the previous one over a given time; shaders get both animations and the fade, which `cog_animation_fade` gives from 0 to 1. Fading from no animation is a cut. Changing the speed moves the stored start time, so the animation continues from the same point instead of jumping. Stopping leaves the node with no animation, which shaders see as a duration of 0, at time 0.
- `cog_node_get_animation_time` computes on the CPU how far into its animation a node is, for game logic such as footstep sounds.
- An animation is ready as soon as it is created, from any thread. A managed one still loading can be played: shaders see it, and its time counts, once it is ready, from when it was played. Until then, and once it is destroyed or its id unloaded, the node plays nothing, silently, and its time reads 0.
- The skeletal format and how poses are computed are decided with the glTF loader and during implementation; skeletal animation may be computed on the CPU instead. Attaching objects to joints, such as a sword in a hand, needs a CPU query of a joint's transform, which comes with the skeletal format.
- Animating node transforms, such as a door swinging or a platform moving, is not scene's job: it changes hierarchy, culling and game state, so the game sets transforms from its update.

Threads and sound:

- Render pipelines run on the main thread, inside the render callback.
- `cog_scene_prepare` moves sound emitter voices and the listener to the world positions of their nodes, and the listener to its node's world rotation, so 3D sound follows the scene without the game doing anything. Visibility is drawing's, so a hidden node's sounds follow it too. A scene that is not rendered leaves its emitters and the listener where they were, and an emitter or the listener removed keeps its last place. An emitter whose voice has ended is dropped silently, since voices end by themselves.
- Audio has one listener, so at most one node, in any scene, is the listener: `cog_node_set_sound_listener(node, true)` takes it from whichever node had it, and false on a node that is not the listener does nothing. While a node is the listener, each prepare of its scene sets the listener over what the game gave `cog_set_listener`.
- Mesh, material and animation functions are thread-safe and queued, like gfx resource functions, so loaders running as background jobs can create them. Node functions are not thread-safe. The game calls them from its update, or from `main()` before `cog_run`, and render reads the nodes; the two never run at the same time, so no locks or copies are needed. Background jobs must not change nodes; a node function called from one's item, or from an item of a job one started, whatever its priority, does nothing (see Errors).

## Resources

Every resource (buffer, texture, sampler, shader, pipeline, sprite, sound and so on) is created into a handle that exists before it does.

- **Managed:** the resource of an id, a name the game chooses, usually a path. An id gets its handle the first time it is used and keeps it for the life of the process. The engine loads, shares, unloads and recovers the resource.
- **Unmanaged:** a resource created into a handle from `cog_new_resource_id`. The game destroys it, and recovers it itself after device loss.

Getting and loading:

- `cog_gfx_texture_get(id)`, `cog_sound_get(id)` and the other gets give an id's handle at once, and start loading the id if it is not loaded. A get that starts the load holds the id as one `cog_resources_load` would; a get of an id already loaded or loading adds nothing. A get returns 0 only when the id already holds a resource of another type. So a game names what it uses, and never waits for a load or stores a handle itself.
- `cog_resources_load` loads ids ahead of their use, such as a level's assets behind a loading screen, and `cog_resources_unload` releases them. Ids are names chosen by the game, not necessarily paths.
- `cog_resource_id(id)` gives an id's handle without loading anything, for a loader creating under a sub-id.
- Using a resource before it is ready is never an error. A draw that needs it, through its mesh, material, bindings or pipeline, is skipped, so a node given a sprite still loading is in its scene but draws nothing until the sprite is ready. A voice played before its sound is ready starts once the sound is. Creates that take other resources wait for them: an insert into an atlas, a material from a shader, a pipeline, a flipbook from its frames. Queries give empty values until it is ready. A resource that fails is logged once, when it fails.
- Every call works in `main()` before `cog_run` too, so a game can name its resources while it sets up.
- Ids starting with `cog:` are reserved for embedded resources: built into the engine and always loaded. Each is created by a loader of its own, which no pattern replaces, so device loss reloads it into the same handle as any id. They are default textures and samplers, the built-in scene shaders, a default material, basic meshes (quad, plane, cube, sphere) and a default font. The full list is in api.md.
- `cog_get_resource_state` gives one id's state, for example to start a level once its ids are ready, or to notice that one failed.
- `cog_on_resource_progress` is an event with one overall progress value for everything in flight, dependencies included: the ids done loading, ready or failed, over those that started loading since loading began, so it steps back as more start. It fires once per update while loading, then once with `loading` false. A game shows its loading screen from it.

Loaders:

- Loaders are registered by pattern with `cog_on_resource_request(pattern, read_file, fn, payload)`. A pattern is a path in which `*` matches any characters, including `/`. When several patterns match an id, the most specific one wins: the one with the most literal characters. So a game can choose loaders by extension, folder, prefix or exact name:

| Pattern | Matches |
|---|---|
| `*.png` | every PNG |
| `levels/*.json` | maps, while other JSON files go elsewhere |
| `*.json` | all other JSON, such as configs |
| `ui/logo.png` | one file with its own treatment |
| `gen/noise_*` | generated resources, registered without `read_file` |
| `*` | everything no other pattern matches |

- With the built-in `*` loader removed, an id that no pattern matches fails, and is logged.
- Patterns are matched once, when a request starts. Two patterns with the same number of literal characters that both match an id are ambiguous; this is logged, and the later registration wins.
- With `read_file`, the engine treats the id as a path, reads the file first and passes its bytes to the loader, valid during the call, and closes the file when the loader returns; if the file is missing, the read fails or the id is no valid path, such as one containing `..`, the id fails without calling the loader, logged with the id. Without it, the loader gets no file and no read is made, for generated resources such as a noise texture with an id like `gen/noise_256`. Waiting for the file blocks no thread: the request stays pending as a background job item, under the background budget.
- A loader is called with the id's handle and creates the id's resource into it. It runs as a background job item under the background budget, and returns nothing: the id is done once the loader, and every read it started, have returned, and ready once everything it created is ready.
- A loader that needs another file reads it with `cog_resource_read(res, path, fn, payload)`, and `fn` does the rest: it gets the bytes, valid during the call, or the file's not-found or failed state, and creates, reads on or fails the id. `fn` runs under the background budget, as the loader does. Reads started from `fn` count for the id too. A read from anywhere but its id's loader or read callbacks, or of a path containing `..`, does nothing and sets the last error. A loader that needs other resources gets them, which loads them as its dependencies, and its creates wait for them.
- Unloading an id while its file or one of its reads is pending closes the read: neither its loader nor its callback is called.
- A loader that finds its data wrong fails the id with `cog_resource_fail(res, reason)`, which logs the reason with the id. An id whose work ends without creating anything under it fails the same way.
- A file holding many resources, such as a glTF model or a sprite sheet, is a container. Its loader creates each of them in one pass into the handle of a sub-id, `cog_resource_id("<id>#<label>")`, such as `hero.glb#mesh/0` or `run.png#frame/3`. A sub-id's id is the part before its first `#`, so an id of its own holds no `#`. Sub-ids belong to their id: they load, unload, fail and reload with it, and getting or loading a sub-id loads its id. A loader creates only into its id's handle and its sub-ids', never an unmanaged resource, which would outlive the id.
- Registering a loader replaces the previous one for the same pattern; NULL removes it. Built-in loaders are ordinary registrations, so a game overrides them for all files with the same pattern, or for some files with a more specific one.

Built-in loaders, all reading their file:

| Pattern | Resource | Get |
|---|---|---|
| `*.png`, `*.jpg` | texture, decoded, with a full mip chain | `cog_gfx_texture_get` |
| `*.ogg`, `*.mp3`, `*.wav` | sound; streamed if the file is larger than `COG_SOUND_STREAM_SIZE` (1 MB) | `cog_sound_get` |
| `*.wgsl` | shader | `cog_gfx_shader_get` |
| `*.ttf`, `*.otf` | font, SDF | `cog_gfx_font_get` |
| `*.bin` | GPU buffer with every usage | `cog_gfx_buffer_get` |
| `*` (anything else) | CPU data: the file's bytes kept in memory | `cog_data_get` |

- Containers such as glTF, where one file holds many resources, have no built-in loader: the game registers its own, which creates them under sub-ids.

Sharing and lifetime:

- Loading an id that is already loaded or in flight only increments its reference count; the loader runs once.
- Unloading an id that is not loaded is an error: it does nothing, and sets the last error (see Errors).
- When the count reaches 0, the id's resource and its sub-ids' are destroyed. Their handles stay the ids': until they are loaded again, calls with them do nothing, and loading the id again fills the same handles. If that happens while the id's work is still running, what it creates is dropped.
- When an id fails, every resource it created is destroyed, its sub-ids' included, so a failed id leaves nothing half-loaded.
- An id is ready only once its work is done and every resource it created is ready, its sub-ids' included, such as a texture decoded or a shader compiled. If one of them fails, even after the work is done, the id fails.
- A loader may get or load the ids it depends on, from its call or from a read's callback. The engine records each as a dependency of the id being loaded, once, whether it was loaded already or not, holding it for that id, and releases it when that id is unloaded, or when the loader unloads it; any other unload a loader makes is the game's. Two models sharing a texture share it this way: it stays while either holds it. The loader never waits for a dependency: the handle comes at once, and the creates that take it wait for it. A loader's own sub-ids are not its dependencies: they load, unload and fail with its id anyway, so a container's loader getting one, such as `model.glb#mesh/0` to hand one of its resources to another, gets its handle and nothing more, and loading or unloading one there changes nothing. Cycles are not allowed: a dependency that would close one, an id getting itself included, fails the id that asked for it, and the cycle is logged.
- Creating into a handle that is neither the loading id's nor one of its sub-ids', or into one that already holds a resource outside its own reload, is an error: the create returns handle 0 (see Errors). Creating into a handle from `cog_new_resource_id` makes an unmanaged resource.
- Handles are 64-bit ids that are never reused: an id keeps its handle, and an unmanaged resource's handle goes stale when it is destroyed, so a handle never reaches a different resource. Using a stale handle is a no-op: nothing is drawn or played, and the use is logged. Calls with the handle of an id that is not loaded, or of an unmanaged resource lost with the device, do nothing and are not logged, as with one still loading. Handle 0 is ignored silently (see Errors).
- A managed resource goes only when its id is unloaded: destroying it directly is an error, and does nothing (see Errors).

Reloading:

- The engine can request any loaded id again. Device loss does this, and hot reload of changed files can later.
- The loader is called with the same handle, so the handles the game stored stay valid with nothing to match. It receives `reload` true, and must then not write game state: the handles are already known, and update may be reading them at the same time.
- During a reload, a create into a handle whose resource is still alive, such as a sound after device loss, keeps it and drops the new data. Only lost resources are made again, and lost pixels: a sprite's insert during a reload after a loss refills the kept sprite. Dependencies got, loaded or unloaded during a reload do not change reference counts: the reload holds what its id held already.
- A reload that does not create an id it created before, or creates it with another type, logs an error, and that resource fails.
- A reload makes a resource as its loader makes it, so a loader must make the same resource every time: a generated texture, for example, seeds its own random numbers.
- A reload shows in `cog_on_resource_progress` like any loading, so the game's loading screen covers it.

Device loss:

- When the GPU device is lost, for example when a mobile browser drops a background tab's GPU process, the engine creates a new device and requests again every loaded id that owns GPU objects. If no new device can be created, the engine logs the error and exits, as at startup (see Errors).
- The loss is taken as the next frame renders: that frame skips its submit and present, and renders nothing. The engine makes the new device on the old adapter, or on a new one if the old refuses, configures the window's surface or the test's offscreen target for it, makes its own objects again, and requests the ids again; updates keep running meanwhile. `cog_on_gfx_lost` is called once, at the start of the next update, before the update callback.
- Unmanaged GPU resources are lost: until the game creates them again, calls with their handles do nothing. `cog_on_gfx_lost` tells the game to create them again, into the same handles, so nothing holding them changes. A create into a lost resource's handle makes it again; once it is made, its handle holds a live resource, and another create into it fails as any does.
- A render target following the screen is lost like any: it no longer follows the screen until the game creates it again, and then it is made at the screen's size of that moment.
- A readback pending at the loss reads FAILED.
- A loss keeps what cog holds on the CPU: materials and their bindings, nodes and their instance data, animations' data, sounds, CPU data, atlas layouts, and fonts, which rasterize again. It loses what only the GPU held. A managed resource comes back as its loader makes it, without the changes made after loading: buffer and texture updates and the mips made from them, sprite and mesh updates, and anything the GPU wrote, such as a render target's contents or a compute pass's results. `cog_on_gfx_lost` is where a game makes those changes again.
- An update to a resource that is still loading, or reloading after a loss, is held and applied after the loader's data, in order, so changes made again in `cog_on_gfx_lost` are never overwritten by the reload.
- Atlases keep their layout and sprites, and their textures are made again, empty. A managed sprite's id is requested again like any id, and its insert refills the kept sprite's pixels rather than being dropped; an insert whose size differs from the kept sprite fails it, and is logged. Unmanaged sprites are the game's to refill from `cog_on_gfx_lost`. Font atlases are refilled by their fonts.
- Scene's own GPU objects, which no id holds, come back by themselves before scene draws again: group 0's buffers and debug drawing's are made again, the built-in shaders' variants compiled again, the pipelines per material and pass made again on first use, as at start, and each camera's depth buffer as it draws. A mesh holding GPU buffers is lost like any resource, so a managed one, the embedded `cog:meshes/*` among them, comes back with its id, and an update to it waits for that reload. A text node's glyph mesh is made again in its handle once its font's glyphs are back, and until then the node draws nothing, so it never shows part of them. Nodes, materials and their bindings, and instance data stay as they were.

## Errors

A call that cannot do what it was asked never stops the game: it reports the error, and the game carries on. Debug and release builds behave the same; `COG_ASSERT` is the only difference between them.

At the call:

- A call that can fail at the call returns handle 0 or false: every create function, a get of an id holding a resource of another type, `cog_sound_play`, `cog_gfx_read_texture` and `cog_gfx_read_buffer` outside the render callback, and the file operations given a bad path, such as one containing `..`. Polling file handle 0 reads `COG_FILE_FAILED`, so code that only polls still works.
- A void call given bad arguments does nothing.
- Either way, `cog_get_last_error` gives the reason: the calling thread's last error, or `""` if there was none. It stays until the same thread's next failing call; successful calls leave it. There are messages only, no error codes.
- Every call ignores handle 0 silently, as `free` ignores NULL, so a failed create does not turn every later call into another error.
- A bool that answers a question, such as `cog_scene_raycast` hitting nothing or `cog_mutex_try_lock` finding the mutex taken, is not an error.

Found later:

- Creation is queued, so some failures come after the handle was returned: a PNG or a sound that does not decode, a shader that does not compile, a format the device turns out not to support, GPU memory running out. The object then fails: it draws or plays nothing, and the reason is logged. No last error is set, since no call failed.
- Textures, sprites, fonts, shaders, pipelines and sounds tell it through their state functions, such as `cog_gfx_texture_get_state`: pending, ready or failed. Handle 0 and stale handles read failed.
- An id fails when any object its loader created fails (see Resources).

Logging:

- Every error is logged at `COG_LOG_ERROR`, in every build. A message is one line of plain English. It starts with the call that failed and names what it was given, such as `cog_file_read: "../save.dat": paths may not contain ".."`; a failure found later starts with the id or path, such as `"ui/logo.png": texture: not a PNG or JPEG`.
- Each distinct error message is logged at most once a second. Repeats in between are counted and reported with the next one, as `(repeated 59 times)`. The last error is still set every time.
- These mistakes are caught in every build:
  - using a stale resource handle, or a destroyed bus; a stale voice is not logged, since voices end by themselves;
  - creating into a handle that is not the loading id's or one of its sub-ids', or that already holds a resource, which returns 0;
  - two loader patterns matching an id equally well, where the later registration wins;
  - a dependency cycle, where the load that would close it fails;
  - replacing the allocator once cog has allocated, which does nothing;
  - gfx drawing outside the render callback, and changing a node from a background job, which do nothing;
  - waiting on a job whose items return false, which would hang the single-threaded web build. In single-thread mode the wait returns with the job unfinished.
- An arena used by two threads at once is not caught.

Ending the process:

- Logging at `COG_LOG_FATAL` writes the message and then ends the process with `abort()`, whoever logs it, so a debugger or crash reporter catches it.
- Running out of memory is fatal: `cog_alloc`, `cog_realloc` and arenas never return NULL. A replacement allocator that returns NULL is fatal the same way. The game sets one with `cog_set_allocator` first thing in `main()`; cog and the C libraries compiled into it then allocate through it, while `wgpu-native` and the system's libraries keep their own.
- `COG_ASSERT(cond)` logs the failed condition with its file and line at `COG_LOG_FATAL`. Like `assert`, it is compiled out when `NDEBUG` is defined. In the game's own code, the game's build decides; inside cog, it checks in the debug libraries and not in the release ones (see Build).
- If the engine cannot start or go on, because there is no GPU adapter or device, the window or its surface cannot be created, or a lost device cannot be recreated, it logs the reason at `COG_LOG_ERROR` and exits the process with code 1. On web, where a page cannot exit, it logs to the console and stops. Having no audio output is not such a case: the game runs silent (see Audio).

Data:

- The files the engine decodes are trusted input. A file that is merely wrong fails as above, but a malformed or crafted one may crash a decoder: `stb_image`, `stb_vorbis`, miniaudio's MP3 and WAV decoders and `stb_truetype` are not hardened against them. Mods and downloaded content are the game's to vet. Hardened decoders are on the Roadmap.

Version:

- `COG_VERSION` is the version of `cog.h`, as a number from `COG_VERSION_NUM(major, minor, patch)`, so it compares in `#if`. `cog_get_version` gives the linked library's, for bindings that carry their own copy of the header. The engine logs its version when it starts.
- Until 1.0, a minor release may break the API; a patch release never does.

## Platform code

| Target | Window and input | Language |
|---|---|---|
| Windows | Win32 | C |
| Linux | X11 and Wayland, loaded at run time | C |
| macOS | Cocoa | C, and Objective-C for what talks to AppKit |
| iOS | UIKit | C, and Objective-C for what talks to UIKit and for miniaudio |
| Android | NativeActivity, through cog's subclass `CogActivity` | C, and one Java class |
| Web | Browser, through `cog.js` | C, and JavaScript in `cog.js` |

- **Wayland or X11:** chosen as the window first opens. Wayland is chosen when `WAYLAND_DISPLAY` is set, a compositor answers there offering xdg-shell and `fifo-v1`, which keeps frame pacing from blocking while a window is hidden, and the window can be decorated: server-side through `xdg-decoration` where it is offered, otherwise client-side through libdecor, loaded at run time like the other Wayland libraries, with its Cairo plugin or the GTK one where it is installed. A `libwayland-client.so.0` too old to have every function cog loads counts as no Wayland. Otherwise the window is X11's, XWayland included. With no X11 display to fall back to, since `DISPLAY` is unset or its display does not open, cog takes Wayland anyway where the compositor offers xdg-shell, paced by frame callbacks, and logs why once.
- **Objective-C on Apple:** only the code that talks to AppKit or UIKit is Objective-C: the window, the view that hosts the `CAMetalLayer` and takes text, the keys, read from AppKit's events as the main thread takes them, before AppKit sees them, input, the gamepads, through the GameController framework, the app and scene delegates, the display link, opening URLs, and `cog_run` with the delegate classes beside it. It sits in `.m` files with ARC, compiled by `zig cc` against Apple's SDK, so cog's Apple libraries build on a Mac, and it gives the rest of cog a C interface: gfx gets the `CAMetalLayer` as a `void *` and stays C. miniaudio's iOS build must be compiled as Objective-C, so its implementation compiles from a `.m` file there. On Apple platforms miniaudio is built with `MA_NO_RUNTIME_LINKING` and links CoreAudio and AudioToolbox, since loading frameworks at run time may fail Apple's notarization.
- **Java on Android:** an IME types only into a View that gives it an input connection, which NativeActivity's view does not, and a callback when the insets change is an interface implementation, which JNI from C cannot make. So cog's NativeActivity subclass, `com.dvoyni.cog.CogActivity`, holds only the hidden text field with its watcher, showing and hiding the keyboard, and the insets listener; its natives, registered with `RegisterNatives`, hand what it learns to C. The game's manifest names it.
- **C through JNI on Android:** everything else. Orientation and fullscreen run on the UI thread through a pipe on its looper; low memory comes from NativeActivity's own `onLowMemory`; key labels, the display's size and its refresh rate are read through JNI.
- **Without `CogActivity`:** a manifest that names the framework's NativeActivity still runs. cog logs it once at start, and typed text and safe-area changes do not work.
- **The dex:** `src/platform/android/CogActivity.java` with its `classes.dex` committed beside it. `zig build dex` rebuilds the dex with a pinned JDK and d8, and CI rebuilds it and fails where it differs from the committed one, so cog's build and a game's need no JDK.

## External libraries

On web the browser provides everything but fonts and the decoding of streamed sounds, reached through `cog.js` glue.

| Used by | Native | How it is linked | Web |
|---|---|---|---|
| gfx | `wgpu-native` | Prebuilt static library per target, inside cog's libraries | Browser WebGPU |
| audio | miniaudio, with its MP3 and WAV decoders, and `stb_vorbis` | Compiled from source into cog | WebAudio; `decodeAudioData` for decoded sounds; the same decoders, compiled into `game.wasm`, for streamed sounds and for files the browser refuses |
| gfx (image decoding) | `stb_image` | Compiled from source into cog | Browser (`createImageBitmap`) |
| gfx (fonts) | `stb_truetype` | Compiled from source into cog | The same, compiled into `game.wasm` |

## Build

Zig builds cog into libraries for every target, and a game links them with its own toolchain.

- **Language:** the engine is written in C23, with Objective-C for the code that talks to AppKit and UIKit and one Java class on Android (see Platform code). The public headers, `cog.h` and `cog_math.h`, are plain C11 inside `extern "C"`, so C and C++ games include them, and games in any language that binds to C can use them.
- **Toolchain:** Zig (`zig cc` and `build.zig`) is cog's compiler and build system for all targets. Zig is used only for building, not as an engine language, and a game's own build does not need it.
- **Zig version:** exactly 0.17.1. The minimum in `build.zig.zon` is only advisory, and each of Zig's last four minor releases broke build scripts, so `build.zig` checks the version at compile time and CI installs the same one. Upgrading Zig is a change of its own, with the build migration it needs.
- **Options:** Zig's own `-Dtarget`, one target per run; when the triple leaves out an OS version, cog fills in the oldest one in Targets below, since Zig's defaults are newer. Zig's own `-Doptimize`. `-Dsingle-thread` builds cog in single-thread mode natively, to run and debug the web's job behaviour; the web build always is.
- **SDKs:** on a Mac, the build finds Apple's SDK with `xcrun` and writes the libc file iOS needs itself; `-Dsdk` names another SDK. Of Android's NDK only the sysroot is used, found through `-Dndk`, then `ANDROID_NDK_HOME`, then `ANDROID_NDK_ROOT`. Neither is committed, and a missing one fails at configure time with a message saying what to install or pass.
- **Cross-compiled:** cog's libraries for all targets build from one Mac. From Linux or Windows, all but the Apple targets build, since Apple's SDK may be used on Apple hardware only, so CI builds those on a macOS runner. A game links for macOS on any host with `zig cc`: against `libcog.dylib` alone, or against `libcog.a` with the framework stubs in cog's macOS zip, our own text files listing the symbols and Objective-C classes it needs from Apple's frameworks. A game's iOS build needs a Mac.
- **Windows ABI:** `zig cc` targets the GNU ABI on Windows by default, so cog's Windows libraries have it and link a GNU build of `wgpu-native`. The DLL works from any toolchain through its import library, MSVC included, since both use the UCRT; the static library works only from MinGW-ABI toolchains such as `zig cc`, MinGW gcc and llvm-mingw. Upstream's releases have a GNU `wgpu-native` for x86_64 only; arm64 has only an MSVC build, which `zig cc` cannot link, so our fork's CI adds an `aarch64-pc-windows-gnullvm` build (see Targets).
- **Web:** Zig compiles cog straight to `wasm32`, without Emscripten. `cog.js` is our own glue: it implements the part of `webgpu.h` that gfx uses on top of the browser's WebGPU, plus input, file loading, decoding and WebAudio.
- **Web libc:** the web build targets `wasm32-wasi` and uses wasi-libc, which ships with Zig 0.17, for `malloc`, string and math functions. A web game must not call file or console functions such as `printf`, so the linker drops them and the module imports nothing from WASI. With Zig 0.17.1 a release build imports nothing from WASI; a debug build does, through the undefined-behaviour sanitizer's runtime and the stack protector, unless built with `-fsanitize-trap=undefined` and `-fno-stack-protector`, as cog's debug library is and a game's debug build must be. Zig 0.18 drops wasi-libc, so cog stays on Zig 0.17.x until an upgrade worth having needs `wasm32-freestanding` with our own minimal libc.
- **No Rust toolchain:** cog's build fetches prebuilt `wgpu-native` static libraries lazily from our fork's release zips, only its target's own and always the release build. Each must match its target exactly: CPU, OS and, on Windows, the ABI. Rust is needed only to build one for a target that has no prebuilt release.

### Targets

| Platform | CPUs | Oldest | Notes |
|---|---|---|---|
| Windows | x86_64, arm64 | Windows 10 | GNU ABI throughout. arm64 comes from an `aarch64-pc-windows-gnullvm` build of `wgpu-native` in our fork's CI; if that cannot be built, arm64 waits for a later release, and Windows on Arm runs the x64 build under emulation meanwhile |
| Linux | x86_64, arm64 | glibc 2.28 | `wgpu-native`'s own floor |
| macOS | arm64 | macOS 13 | Intel Macs may come in a later release |
| iOS | arm64, and the arm64 Simulator | iOS 15 | The Simulator has a zip of its own |
| Android | arm64, x86_64 | API 29, Android 10 | Vulkan only: no GLES and no 32-bit. Without Vulkan, cog fails to start and logs why |
| Web | wasm32 | Browsers that ship WebGPU by default | Chrome and Edge 113+ on Windows, macOS and ChromeOS; Chrome 121+ on Android; Safari 26+ on macOS and iOS; Firefox 141+ on Windows and 145+ on Apple-silicon Macs. On Linux, only where Chrome enables WebGPU itself |

- `cogtool` is built for the desktop hosts: macOS arm64, Windows x86_64 and arm64, and Linux x86_64 and arm64.

### Libraries

- **Kinds:** every target gets cog as a static library, `libcog.a`. Windows, Linux, macOS and Android also get a dynamic one: `cog.dll` with its import library, `libcog.so` or `libcog.dylib`. iOS takes a dynamic library only as a signed framework inside the app, and the web build has no dynamic linking, so those two get the static library only.
- **Contents:** both hold cog, its vendored libraries and `wgpu-native`, so a game links one library and its system libraries. The vendored libraries are compiled with internal linkage, and Linux's Wayland protocols' code under names of cog's own, so a game with its own `stb_image`, miniaudio or Wayland protocols does not clash with cog's.
- **Exports:** the dynamic library exports cog's functions only. Each function in `cog.h` carries `COG_API`, and on Linux and Android a version script hides `wgpu-native`'s symbols. Zig's Mach-O linker ignores export lists, so `libcog.dylib` exports `wgpu-native`'s symbols too, which is harmless under macOS's two-level namespace.
- **Debug and release:** each target's libraries come in both. Debug is Zig's Debug mode: no optimization, debug info, `COG_ASSERT` checking, and undefined-behaviour checks in trap mode, which needs no runtime inside a library that another toolchain links. Release is ReleaseFast natively and ReleaseSmall on the web, where download size counts, without debug info. Both link `wgpu-native`'s release build.
- **Published:** CI packs each target and build into a zip, `cog-<version>-<target>-<debug|release>.zip`, `<target>` naming the OS and CPU as `wgpu-native`'s zips do: `macos-aarch64`, `ios-aarch64`, `ios-aarch64-simulator`, `linux-x86_64`, `linux-aarch64`, `windows-x86_64`, `android-aarch64`, `android-x86_64` and `web-wasm32`. It holds `include/` with `cog.h`, `cog_math.h` and `cog_test.h`, `lib/` with both kinds of library, `cog.js` on the web, `classes.dex` on Android, the framework stubs in `stubs/` on macOS, `NOTICES.txt` with the licences of everything inside, and a README with the target's link line. `cogtool`, which writes packs and bundles games, comes in a zip of its own for each desktop host, `cog-tools-<version>-<host>.zip`, whose `NOTICES.txt` holds cog's licence and the notices of the stb libraries inside it. Each `v*` tag publishes the zips as a GitHub release, and every CI run uploads them as workflow artifacts.

| Platform | A game ships |
|---|---|
| Windows, Linux, macOS | Its executable, with `libcog.a` linked in, or with `cog.dll`, `libcog.so` or `libcog.dylib` beside it |
| iOS | Its executable, with `libcog.a` linked in |
| Android | Its shared library, with `libcog.a` linked in, or with `libcog.so` beside it |
| Web | `game.wasm` (game + `libcog.a`) + `cog.js` |

### Entry points

- On every target the game writes `main()`, which sets its callbacks and calls `cog_run()`. On desktop and iOS the C runtime calls `main()`.
- On Android, the manifest names cog's `CogActivity`, which loads the game's shared library by the name in the manifest and calls cog's `ANativeActivity_onCreate`, which runs `main()` on a thread of its own, since NativeActivity's callbacks run on the UI thread and must return quickly. With `libcog.so` beside the game's library, `libcog.so` exports `ANativeActivity_onCreate` and `CogActivity`'s native methods too, and cog finds the game's `main` with `dlsym` in the game's library.
- On iOS cog uses UIKit's scene life cycle, which Apple requires of apps built with the SDKs after iOS 26's: a scene delegate beside the app delegate, named in the bundle's scene manifest.
- On web, `cog.js` calls libc's `_initialize`, then cog's start export, which calls `main()`; then it calls cog's frame export on every animation frame. Clang names `main` after its signature on wasm, `__main_void` or `__main_argc_argv`, so a weak `__main_void` in cog passes the call on to the other. A web game links as a reactor, with `-mexec-model=reactor`.
- These entry points, the other exports `cog.js` calls, and the app and scene delegate classes that UIKit and AppKit look up by name sit in the same object file as `cog_run`. Every game calls `cog_run`, so a static link brings them along with no flag and no extra header.

### Repository

- `include/` holds `cog.h`, `cog_math.h` and `cog_test.h`. `cog.h` is written by hand in api.md's order; the bodies of math's inline functions come after its declarations.
- `src/<module>/` holds core, platform, gfx, audio and scene. A module's code for one OS sits in `src/<module>/<os>/`: `windows`, `linux`, `macos`, `ios`, `android` or `web`. Code for several sits in `posix/` (Linux, Android, macOS, iOS), `apple/` (macOS, iOS) or `native/` (all but the web), which the build adds to each of their targets. A file in one of them that only some of its systems build, such as `native/`'s gamepad mappings for Windows and Linux, names them in `build.zig`.
- What one module offers another is declared in `src/<module>/<module>.h`, never in `cog.h`; other private headers sit beside their sources.
- Each module's JS sits in its `web/` directory, and the build joins them in a fixed order into one `cog.js`, with no bundler and no npm.
- `vendor/<name>/` holds third-party code, committed at a pinned version with its licence:
  - miniaudio, `stb_vorbis`, `stb_image` and `stb_truetype`;
  - `webgpu.h` and `wgpu.h` from the pinned `wgpu-native` release, used by every target, the web included;
  - Linux's X11, Wayland, libdecor and xkbcommon headers, with `wayland-scanner`'s output for each protocol, the core one included, since it holds the interface tables the loaded library would otherwise give; cog compiles it in one file, `src/platform/linux/wayland_protocols.c`, under names of cog's own, so it clashes with no copy a game links;
  - SDL_GameControllerDB, the gamepad mappings for Windows and Linux;
  - the default font's Latin-1 subset, with its OFL text and the command that made it;
  - test fonts, for gfx's tests alone, never in a library, a zip or `NOTICES.txt`: ProggyClean, a pixel font, small subsets of Noto Sans SC and Noto Sans Symbols 2 for fallbacks, and one of Lato, which kerns, with their licences and the commands that made them;
  - `stb_image_resize2` and `stb_image_write`, with which `cogtool` makes icons from PNGs it decodes with `stb_image`, all three compiled into `cogtool` alone. cog's own icon, the one bundles carry when a game gives none, sits in `tools/cogtool/`, which embeds it; cog's licence covers it.
- Embedded sources stay plain files, pulled into the library by C23's `#embed`: scene's `cog:wgsl/*` sources and built-in shaders in `src/scene/wgsl/`, gfx's own in `src/gfx/wgsl/`, and the default font from `vendor/`. The WGSL preprocessor is C in `src/gfx/`.
- `examples/<name>/` holds C programs that cog's `build.zig` builds against the static library: `zig build examples` for `-Dtarget`, and `zig build run-<name>` on the host. Each goes into `zig-out/examples/<name>/` as the folder it ships: its program beside its `files/`, copied as they are, its `data/`, packed into `data.pack` by the host's `cogtool`, and `cog.js` on the web, so its read-only disk root finds them when not bundled. `run-<name>` runs it there, with `HOME` and `APPDATA` in the build's cache and `XDG_DATA_HOME` unset, so its saves stay from run to run in the cache, never in the user's own folder. There is one small example per area, written as the area lands: sprites and flipbooks, text, lit meshes, debug shapes, sound, input, files and packs, and the lifecycle with device loss. One small game exercises all of them at once, as the release's proof. Before them, `slice`, the thin slice's proof, shows a sprite and a line of text in a window and plays a short sound until its window is closed, so `run-slice` is a check by hand, never a suite step.
- `stubs/macos/` holds the framework stubs the macOS zip carries, one `<Framework>.framework/<Framework>.tbd` for each framework `libcog.a`'s line names.
- `tests/<module>/` holds each module's tests, `tests/cogtool/` cogtool's with the folder they pack and the game they bundle for macOS, and `tests/test.h` their harness (see Testing).
- `tools/cogtool/` holds `cogtool`, a command-line program in C that writes and lists packs (see Files) and bundles games (see Shipping), which `build.zig` builds for each desktop host. Its private header, `cogtool.h`, is what its tests reach its icons and files through; what macOS and iOS bundles share, the `Info.plist` writer and `codesign`, is in its `apple.c`.

### Shipping

Games build with their own toolchains, so cog's build stops at the zips. `cogtool bundle <platform>` packages a game that is already built, calling each platform's own tools where signing needs them; its templates live inside it. cog's examples and the release game ship through it too.

- **What it takes:** `cogtool bundle <platform> <flags> <binary>...`, the platform being `windows`, `linux`, `macos`, `ios`, `android` or `web`, and the binaries the game's, already built: the executable, the `.so` for each Android ABI, or `game.wasm`. Every platform takes the common flags below, and some flags of their own; there is no configuration file.
  - `--out <folder>`: where the bundle is written, made where missing. Windows, Linux and web write the bundle's files into it, macOS and iOS `<name>.app`, and Android `<name>.apk`. What the bundle writes replaces what is there by the same name; the rest stays.
  - `--cog <folder>`: the folder the target's cog zip was unpacked into, the zip the game linked against, since each zip's `NOTICES.txt` differs. `cogtool` takes `NOTICES.txt` from it, `cog.js` on web, `classes.dex` on Android, and the dynamic libcog from its `lib/` where the game links one.
  - `--name`: the game's name as players see it, which every platform needs. Bundles are named after it, so it must be a file's name on every host: no `/ \ : * ? " < > |` or control characters, and no dot or space at either end.
  - `--id`: two or more dot-joined words, each an ASCII letter followed by ASCII letters and digits, the form macOS, iOS and Android all accept, as the Go engine's `cogship` checked it. Those three need it and `--version`; the others take `--version` where they have a place for it.
  - `--category`: one of the platform's own list, or its default when not given: the Desktop Menu Specification's main categories on Linux (`Game`), Apple's `public.app-category.` names without the prefix on macOS (`games`), and Android's `appCategory` values (`game`). Windows, iOS and web have no category and refuse it.
  - `--icon <png>`, repeatable (see Icons).
  - `--files <folder>`, copied to where the read-only disk root is (see Files): beside the executable on Windows and Linux, in `Contents/Resources` on macOS, at the bundle's root on iOS, in `assets/` on Android, and beside `index.html` on web. Every file under it keeps its path relative to it, and its walk is `cogtool pack`'s: names that start with a dot are left out, folders' too, and a path cog would refuse fails. `NOTICES.txt` goes beside the files.
  - A dynamically linked libcog goes where the binary finds it.
- **Checks come first:** every input is read and checked before anything is written. A bad one gives one line on stderr naming the flag or the file, exit code 1, wrong arguments included, and nothing written: an unknown platform, which names the six, or flag; a missing flag a platform needs, or a bad value; a missing binary; a `--cog` without `NOTICES.txt`; a `--files` that is not a folder, or that holds a `NOTICES.txt` at its top, in the notices' place; and an `--icon` that is not a PNG, is not square or repeats another's size.
- **Android:** an APK made with the Android SDK's `aapt2`, `zipalign -P 16` and `apksigner`, which needs a JDK.
  - It is signed with the debug key, which `keytool` makes as Android Studio does, or with a release key given by flags.
  - The manifest names `CogActivity`, `singleTask`, handling every configuration change in place, so a turn never restarts the game. It has the fullscreen theme, and the libraries stay unextracted, aligned to 16 KB pages.
  - `minSdkVersion` is 29 and `targetSdkVersion` 35 unless a flag raises it; orientation, permissions and category come from flags.
  - It holds arm64-v8a and x86_64, `classes.dex` and the files in `assets/`. Installing and launching stay with `adb`.
- **macOS:** a `.app` made from an arm64 Mach-O executable, with an `Info.plist` (`LSMinimumSystemVersion` 13.0, high resolution, the category) and an `AppIcon.icns` that `cogtool` writes itself, holding an iconset's ten PNGs, 16 to 512 px and each at 2x.
  - The executable sits in `Contents/MacOS`, with `libcog.dylib` beside it where it loads one, which the rpath of the macOS zip's link line, `@executable_path`, finds there. The files and the notices sit in `Contents/Resources`, and so does the icon, so a `--files` folder holding an `AppIcon.icns` at its top is refused.
  - It is signed ad hoc unless `--sign <identity>` names a keychain identity, which signs with the hardened runtime and a secure timestamp; `libcog.dylib` is signed first, as the app is.
  - `--notarize <profile>`, given only with `--sign`, then submits the app to `notarytool` and waits for it, and staples the ticket with `stapler`. `notarytool` takes its credentials from the keychain, under the profile name that `xcrun notarytool store-credentials <profile>` saved them as once, so no password is passed to `cogtool`.
  - Signing and notarizing run on a Mac, with Apple's tools. Elsewhere the `.app` is written unsigned, with a warning on stderr, and `--sign` and `--notarize` are refused.
- **iOS:** a `.app` with an `Info.plist` (`MinimumOSVersion` 15.0, `UILaunchScreen`, a scene manifest naming cog's scene delegate, `CADisableMinimumFrameDurationOnPhone` so ProMotion screens reach 120 Hz, arm64 and Metal required, orientations from a flag) and its icons in an asset catalog compiled by `actool`. For a device it takes `--profile` and `--sign`; `--simulator` builds an unsigned app for the Simulator. Test apps are made the same way. A free Apple ID's provisioning profile is minted by Xcode once, and installing stays with `xcrun devicectl` and `simctl`.
- **Web:** a folder with `index.html`, `cog.js`, `game.wasm` and the game's files or packs. The page is a full-window canvas with the game's title, and a message where the browser lacks WebGPU.
  - It is served over HTTPS or on localhost, since WebGPU needs a secure context, and with no COOP or COEP headers.
  - `cog.js` compiles from an `ArrayBuffer` when the server sends the wrong type for `.wasm`.
  - `cogtool` has no server.
- **Windows:** a folder with the exe, `cog.dll` when linked dynamically, the files and the notices. An exe's icon and version are resources linked at build time, so `cogtool` writes `icon.ico` and a `.rc` naming it and the version, for the game's build to compile and link.
- **Linux:** a folder with the executable, `libcog.so` found through an rpath of `$ORIGIN`, the files and the notices, plus a `.desktop` entry and `icons/hicolor/<size>/apps/`, named after the executable.
- **Icons:** one square PNG, or several sizes, decoded to 8-bit RGBA. Each size is the PNG of that size, pixel for pixel; else scaled down from the next larger with Catmull-Rom, in linear light with premultiplied alpha; else scaled up from the largest, with a warning on stderr naming the size and the file, once per size. With no PNG, every size comes from cog's own icon, 1024 px, embedded in `cogtool`. `cogtool` writes `.ico`, `.icns`, the hicolor PNGs and the favicon itself; Android's launcher icons go through `aapt2`, and iOS's catalog through `actool`.
- **Notices:** each zip's `NOTICES.txt` holds cog's licence and every third-party notice inside the libraries: `wgpu-native` and its Rust crates, whose notices our fork's CI generates, miniaudio, stb, JetBrains Mono's OFL, and SDL_GameControllerDB's on Windows and Linux. `cogtool bundle` copies it from `--cog` into every bundle beside the game's files, and a game can show it by reading it as a file.

## Testing

- **`cog_test.h`** drives the engine from a test one frame at a time, in place of `cog_run`'s own loop. It is public: it ships beside `cog.h`, its functions are in every build of the libraries, and games may test their own code with it. Its calls are in [api.md](api.md#tests).
- **Running:** `cog_test_run` starts the engine as its desc says and calls the test's body wherever a loop of steps can run. That is directly on desktop, and on cog's own thread on Android. On iOS it is inside UIKit's launch, each step pumping the run loop, as SDL's iOS main does. On web it is through JSPI, which lets wasm wait for the browser's next frame; Chrome and Edge have it since 137, so tests on web run in Chromium. A windowed test's window is shown before the body runs: `cog_test_run` waits until the system shows it, with no time limit, so on a locked screen or a sleeping display it waits for them to come back, and steps never come before the window can be drawn. On macOS the test's window floats above other applications' windows and joins every Space, full-screen ones included, and is shown without bringing the test forward, which macOS refuses a process started in the background while the user works in another application: so the window is shown, and drawn, behind no one's work, and the keyboard stays where it was. Its window is never key unless clicked, so a test needing focus injects it, and it never goes fullscreen. It returns the body's exit code; on iOS, where UIKit never gives control back, it ends the process with it.
- **A step** runs one display frame: the injected events, every update that is due, waited for, the background jobs within the budget, then render and present, which draws what those updates left. Time advances by the desc's frame time, 1/60 s by default, not by the clock, so updates, animations and timeouts counted in frames repeat exactly. The updates due are those whose slots fall within the frame time the step advances over, so at the default rate and frame time every step runs one update, and two at a rate of 120. `cog_test_step` returns false once the engine has quit, and the step whose update quit renders nothing.
- **Offscreen:** with no window, render draws into a texture of the desc's size, in the platform's screen format, which `cog_gfx_get_screen_format` gives from the body on, and no system UI is touched. So on iOS and Android an offscreen test runs as a plain executable through `xcrun simctl spawn` or `adb shell`, with no app bundle or APK. The texture stands for the window: `cog_is_window_created` reads false, but the window's getters read the texture's size, focus, scale 1 and the whole texture as the safe area, and an injected resize resizes the texture. No display is read, so the display getters give 0. A step whose render starts a readback waits for the GPU to finish the frame, so the readback is ready once the step returns, on any adapter.
- **Injected events** are queued as if the system had sent them, and the next step's update sees them: keys, text, mouse, touch and gamepads; the window's resize, focus, close, minimize, scale and safe area; and the app's suspend, resume and low memory. A key injected down while it is down is the system's repeat, and a mouse move's delta is the move from the last position. A gamepad is injected into a slot without one, named `""` and without motors, and its buttons, axes and disconnection need one in the slot; otherwise the call fails. A test reads no real gamepad, so a pad plugged into the machine never takes a slot the test injects into. An injected resize acts as a real one, resizing the window's surface, and resets the safe area to the whole window, as on desktop; a resize to the size the window has, or a focus it has, delivers no event.
- **Device loss:** `cog_test_lose_device` loses the device at the next step, as a real loss would, since no real loss can be caused portably. It is the one call in `cog_test.h` that also works under `cog_run`, from any thread, losing the device at the next frame, so the release game binds it to a debug key.
- **Audio:** with no audio device, `cog_test_audio_render` pulls the next frames of the mix as stereo floats at 48 kHz: from miniaudio's engine running without a device natively, and from an `OfflineAudioContext` on web.

cog's own tests:

- **The harness** is our own, in C. `tests/test.h` registers tests by name, checks with `CHECK` and typed equalities, filters by name, fails a test on any error cog logs that the test did not declare as expected, and calls what a test set to run at its end, passed or not, where it undoes what would outlive it, such as its mounts, so that no test depends on the order the tests run in. Each module's tests are one program in `tests/<module>/`; `zig build test` builds and runs them for the host, and `-Dtest-filter` picks tests. Unit tests may include their module's private header.
- **gfx and scene:** pixels are read back with `cog_gfx_read_texture` at chosen probe points, exact where the format allows. There are no reference images, which differ between adapters. Scene's draws, batches, instance counts and order are read through a private inspection hook. What sits above the GPU, such as the WGSL preprocessor, text layout, atlas packing and glyph rasters, needs no adapter.
- **audio** is checked from the rendered mix: volumes and fades, pan and falloff, buses and pause, voices ending, streamed sounds, suspend and resume, and the silent run on miniaudio's null backend. No output, a new one and a changed default are a fake system's, through audio's private header, whose output the test pulls the mix for; a real headset unplugged is the checklist's.
- **platform:** files, time, jobs and sync are unit tests, and windows are engine tests under CI's display servers. Each system's own translation of input is tested with real events where the system can send them: `SendInput` on Windows, XTest on X11, virtual pads made through `/dev/uinput` for Linux's gamepads, posted `NSEvent`s on macOS and dispatched DOM events on web. Linux's IBus is tested against a stand-in input context, and its keep-awake against a stand-in screensaver, which the test serves on the session bus `dbus-run-session` gives. Wayland and the phones are left to the checklist.
- **Skips:** a test that needs what its machine lacks skips and says why, such as focus for a background process on Windows, a minimize on bare X or Wayland, or Metal in a spawned Simulator process.

CI:

| Job | Runner | Builds the zips for | Runs |
|---|---|---|---|
| Linux | `ubuntu-latest` | Windows, Linux, Android, web, and the tools zips for every desktop host | Unit tests; engine tests on lavapipe under Xvfb, bare and with openbox, with XTest; on Wayland under mutter from GNOME 48 or newer, which offers `fifo-v1`, run from a container where the runner's own is older, and under weston, which lacks it and `xdg-decoration`, for the last resort and libdecor's frame, with its output at scale 1 and at scale 2; web tests in Playwright's Chromium with SwiftShader under Xvfb; Android offscreen tests on an x86_64 API 34 emulator with KVM; the dex check; an example linked by gcc against both libraries; coverage |
| Linux arm64 | `ubuntu-24.04-arm` | none | Unit and engine tests on lavapipe, under Xvfb, and on Wayland under mutter from GNOME 48 or newer from a container and under weston at scale 1 and 2 |
| Windows | `windows-latest` | none | Unit and engine tests on WARP in its interactive session, with `SendInput` |
| Windows arm64 | `windows-11-arm` | none | The same as Windows, and the arm64 `cogtool` from its tools zip |
| macOS | `macos-latest` | macOS, iOS | Unit and engine tests on the runner's paravirtual Metal, with posted `NSEvent`s; iOS offscreen tests spawned in the Simulator, or a minimal Simulator app if a spawned process gets no Metal; an example linked by Apple clang against both libraries |
| macOS from Linux, after macOS | `ubuntu-latest` | none | The macOS link with the framework stubs, from the macOS job's zips |
| MSVC, after Linux | `windows-latest` | none | An example linked by MSVC against the DLL, from the Linux job's zips |

- Every push and pull request runs every job, each building what it tests with the pinned Zig. A `v*` tag publishes the zips only once every job passes. The arm64 jobs test Linux and Windows on arm64, and the Android x86_64 build the emulator runs is the published one.
- **Coverage:** the Linux job runs its tests under kcov with `zig build test -Dkcov`, which merges every test program's report into `zig-out/kcov/`, and uploads to Codecov. kcov reads the tests' debug info, so it needs no instrumentation; Zig ships no runtime for clang's. It passes each program's exit code through, so a failing test still fails the job. `codecov.yml` leaves out what never runs there, `vendor/`, `tests/`, `examples/` and the other systems' per-OS directories, so the figure is of the code that job runs.

Before each release:

- The full suite runs natively on the owner's machines, where nothing skips for want of a GPU or focus: `zig build test` on macOS, Windows and WSL, the offscreen tests on an Android phone through `adb shell`, and a test app on an iPhone once Shipping can sign one.
- The checklist runs the web in Chrome, Edge and Firefox on Windows, in Chrome, Firefox and Safari on macOS, in Chrome on Android and in Safari on iOS.
- `docs/checklist.md` lists what tests cannot judge. Its exact items are written with the release game, and each release copies it into its issue and ticks it there, per platform. It covers:
  - each example and the release game running;
  - every input the platform has, on-screen keyboards and gamepads included;
  - sound heard without clicks, and following an unplugged headset;
  - Ogg Vorbis heard in Safari, on the Mac and on the iPhone;
  - loading from a pack;
  - going to the background and back, on phones and in a hidden tab;
  - closing, minimizing and fullscreen on desktop;
  - rotation and the safe area on phones;
  - a device loss from the release game's debug key;
  - frame pacing on phones.

## Roadmap

Where the design is headed, by release. Everything above is v0.1.0 unless placed later here.

- **v0.1.0**: core, math, platform, gfx and audio as designed; scene with nodes, cameras, lights, meshes, materials and the forward pipeline without shadows; sprites, flipbooks and text from atlases and fonts; debug drawing. It is released once all six platforms pass: CI builds every zip and runs its tests, the full test suite runs natively, and the examples and the release game run through a written checklist on native hardware: macOS, Windows, Linux under X11 and Wayland, the web in the supported browsers, and a real iPhone and Android phone.
- **v0.2.0**:
  - UI as a separate layout library, embeddable into cog through an interface, so it stays fast and efficient and can be used without the engine. Its text fields bring an IME's composition drawn in the game and candidates placed beside the field.
  - Localization, also as a separate library behind an interface: string tables, plural rules, and right-to-left text with complex shaping for fonts.
  - MCP, designed after the v0.1.0 implementation.
  - Profiling: frame stats such as frame time, draw calls and memory.
- **v0.3.0**: 3D and scene structure:
  - The model helper and a glTF loader.
  - The skeletal animation format and joint queries.
  - The deferred pipeline.
  - Prefabs.
  - Particles, as a custom attachment kind or a helper.
- **v0.4.0 and later**:
  - Shadows in the forward pipeline: a `depth` pass from each shadow-casting light into a shadow map array before the color passes, with the shadow maps, a comparison sampler and per-light shadow data in group 2, declared with a shadow lookup function by `#include cog:wgsl/forward`. Directional and spot lights first, a directional light's shadow covering a fixed area around the camera; then cascades, point-light and soft shadows.
  - Rendering: post-processing, multisampling and HDR, environment lighting from an image, triangle-precise picking, occlusion queries.
  - 2D and text: rich text, MSDF, color emoji, BMFont and image fonts, an Aseprite loader, ping-pong flipbooks, billboarding, more debug shapes.
  - Audio: effects on buses, starting voices at an exact time, loop points, sounds from raw samples.
  - Platform: window icon and position, custom image cursors, choosing a display, a threaded web build, hot reload.
  - Files: packs read in place, memory-mapped natively and through HTTP range requests on web, without loading the whole pack.
  - Shipping: Android App Bundles and store uploads, notarizing from Linux or Windows, Authenticode signing, AppImage and Flatpak, and adaptive Android icons.
  - Robustness: decoders hardened against malformed and crafted files, for mods and downloaded content.
  - Save data and preferences, and networking.
