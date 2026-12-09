# Platform

Platform is what the operating system provides to a kernel: windows, filesystems, and which system it is. It declares them as interfaces that an implementing plugin fills. This glossary records its domain language.

## Language

### Windows and events

**Window**:
One operating-system window, named by a handle that names nothing once the window is closed.

**Native handle**:
What the window system names a window by, which gfx draws into. It is set when the window opens; on Android it goes while the application is in the background and comes back as another, while the window stays open.
_Avoid_: Surface (gfx's), native window

**Orientation**:
Which way a window's display faces the player: landscape or portrait, each the right way up or reversed. Landscape is the device turned a quarter counterclockwise from upright portrait, its top edge on the player's left, and reversed landscape a quarter clockwise, its top on the right; reversed portrait is upside down.
_Avoid_: Rotation (a sprite's), screen orientation

**Orientations**:
The orientations a window allows the system to turn it to.
_Avoid_: Rotation lock, screen orientation

**Main window**:
The window the implementing plugin opens at start, from its configuration.
_Avoid_: Primary window, root window

**Window request**:
What the application wants its windows to be: which exist, and each one's title, size, fullscreen, visibility, orientations and cursor request.
_Avoid_: Window config, window descriptor

**Window state**:
What a window currently is: open or not yet, its sizes, scale, focus, safe area, orientation, the monitor metrics of the monitor it is on, effective cursor mode and the cursor position last applied.
_Avoid_: Window info, window status

**Close request**:
The user's or the system's ask that a window close. Unless a plugin cancels it, the window closes, and the last window's close terminates the application; a plugin that cancels it takes the close over and closes or terminates later. A quit the system asks for, such as macOS's ⌘Q, the end of the user's session or Android ending the app, is a close request on every open window; a forced one, which the system carries out whatever the application does, a cancel only delays.
_Avoid_: Quit event, close event

**Low memory**:
The system's warning that it is short of memory and may end the application, on which plugins free what they can rebuild.
_Avoid_: Memory pressure, trim, memory warning

**Decorations**:
The frame around a window's content that lets the user move, resize and close it: its title bar, borders and resize edges, drawn by the system or for it. They lie outside the window's size, and a fullscreen window has none.
_Avoid_: Frame, chrome, title bar (one part of them)

**Monitor metrics**:
What the monitor a window is on measures: its size in pixels, the area fullscreen covers, and its scale; unknown where the window implementation cannot tell.
_Avoid_: Monitor, display, screen size

**Application suspend**:
The application going to the background, where none of its windows is seen, as when an Android user leaves it or locks the screen; it resumes when it comes back. Desktop systems report none.
_Avoid_: Pause, which is a metronome track's and sfx's; background

**Device sleep**:
The device's display sleeping, and its screensaver starting, after the system's idle timeout, as for any app. The window system's plugin keeps the device awake while the game runs, unless the game allows its sleep.
_Avoid_: Screensaver inhibit, keep-awake, wake lock

**Pump**:
The pinned task that reads the platform's pending events and publishes them as kernel events; the application schedules it from the tracks it chooses.
_Avoid_: Event loop, message loop, poll

### Coordinates and the cursor

**Window space**:
Coordinates in a window's logical points, independent of the screen's scale; every pointer position is in it.
_Avoid_: Screen space, DIP, logical pixels

**Framebuffer space**:
Coordinates in the pixels of a window's framebuffer: window space times the window's scale.
_Avoid_: Physical pixels, device pixels

**Safe area**:
The part of a window the system leaves uncovered: the window less its display cutout and its visible system bars. On desktop, the whole window.
_Avoid_: Insets, content rect, safe zone

**Cursor request**:
What the application wants a window's cursor to be: its shape, whether it is visible, its mode, and a pending cursor position; part of the window request.
_Avoid_: Cursor state, cursor settings

**Effective mode**:
The cursor mode actually in force, which differs from the requested one while the window lacks focus or the platform lacks the mode.
_Avoid_: Current mode, actual mode

**Cursor position**:
A point in a window the application moves the operating system's cursor to, which the user did not do and so produces no pointer motion; once applied, the window's pointer position.
_Avoid_: Warp, move cursor, wrap

### The on-screen keyboard

**On-screen keyboard**:
The keyboard the system or the storefront shows over the game, for a player with no physical one. What is typed on it arrives as ordinary input. Its **covered area** is the part of a window it covers: empty while it is closed, and where the keyboard does not tell.
_Avoid_: Soft keyboard, virtual keyboard

### The system

**Operating system**:
The system the game runs on, as the player names it: Windows, macOS, Linux, Android, iOS, or the web. Its **version** is the one the system tells, such as Android's release or Linux's kernel release.
_Avoid_: Platform, which is the plugin; GOOS, Go's name for the build's target

**Device**:
The machine the game runs on, known by its model and its manufacturer as its system tells them, such as `moto g06` by `motorola`; a desktop tells none. Not gfx's Device, the GPU, nor sfx's, the sound card.
_Avoid_: Hardware, handset, form factor

### Files

**FileSystem**:
The one overlay of every read mount and the writable filesystem, through which all files are read.
_Avoid_: Storage, VFS, disk

**Read mount**:
One read-only layer of the FileSystem, with a priority among the others, and optionally a prefix: the folder its files appear under, such as `cog.render` for render's built-in assets.
_Avoid_: Mount point, read FS, layer

**Memory mount**:
A read mount held in memory, into which its owner puts files and from which it removes them at run time; nothing in it is persisted.
_Avoid_: Blob, VFS, memory filesystem, in-memory FS

**Resource filesystem**:
A read mount of a plugin's resource files, wherever the build put them: the plugin's own redist tree when run from source, every plugin's merged resource files in a shipped game, the APK's assets on Android.
_Avoid_: Asset filesystem, asset mount, res FS

**Writable filesystem**:
The one persistent layer writes land in, searched before every read mount, kept in a folder the game names on every system: on disk, in the app's data on Android, in `localStorage` in a browser; without it, nothing can be written.
_Avoid_: Permanent filesystem, permanent FS, save directory

**Values**:
The key-value store kept in a file among the files, read once and written back when it changed; what a game reads before spawning its real kernel, through a throwaway one.
_Avoid_: Settings, preferences, config store
