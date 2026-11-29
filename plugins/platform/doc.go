// Package platform is what the operating system provides to a kernel,
// declared as sockets implementing plugins bind: the window implementation,
// the input source, the writable filesystem and the read mounts.
// platform holds no platform code; it owns what is the same for every
// implementation.
//
// The implementing plugins bind to platform's sockets in Init, wherever they
// are listed in Spawn: the window implementation with
// configurator.BindSocket[platform.WindowsSocket], the input source with
// configurator.BindSocket[platform.InputSourceSocket], the writable
// filesystem with configurator.BindSocket[platform.WriteFSSocket] and read
// mounts with configurator.BindSocket(platform.ReadMountSocket{...}). The
// filesystems are adapters the application's own plugin binds: any fs.FS as
// a read mount, and a writable filesystem from package filesystems. Every
// socket is optional, so a kernel of the files alone can read the values;
// platform puts the files behind the FS resource, which without a writable
// filesystem writes nothing, failing with ErrNoWriteFS.
//
// A job opens a window with Open on the *WindowManager under its write lock,
// and gets the window's Window at once. It changes the window with Change or
// the setters of one field, and closes it with Close. Nothing reaches the
// operating system until ProcessEvents runs: it applies what changed in the
// request through the WindowsSocket, lets it pump, collects the input
// changes, folds them into the manager's window state under the write lock,
// then publishes WindowOpenedEvent, WindowClosedEvent and CloseRequestedEvent
// in the order the changes arrived. A close request closes nothing: the
// application calls Close. Beside the entry, SetCursorShape, SetCursorHidden
// and SetCursorMode request the cursor's shape, visibility and mode;
// RequestedCursorShape answers the shape last set, the default shape before
// any, and nothing else of the request is read back. The window state answers
// the mode in force, EffectiveCursorMode, which ProcessEvents re-applies when
// the focus returns. SetCursorPosition moves the cursor on the next run
// without a pointer move. While the cursor is locked the pointer position
// stays and PointerMoveEvent's Delta carries the motion.
//
// Input comes both as levels and as events. The *InputState resource holds
// the keys held, which gameplay polls with IsHeld under the read lock, the
// key labels of the current layout, Label, each window's pointer, PointerPosition and IsPointerInside, and the keys pressed
// and released during the last pump run, JustPressed and JustReleased,
// correct only in the update that ran the pump. KeyEvent, TextEvent,
// FocusEvent, LayoutChangedEvent, PointerMoveEvent, ScrollEvent,
// PointerEnterEvent, PointerLeaveEvent and ResizeEvent carry every change in the order it
// happened, for UI and text; a run's pointer moves in one window coalesce
// into one PointerMoveEvent. Positions are in window space, a window's
// logical points. A Key names a position on a US
// keyboard whatever the layout, or a mouse button, and prints as its name
// ("KeyW"), which ParseKey reads back. Text is not keys: TextEvent carries
// each character typed. Losing focus releases every held key and publishes
// the releases.
//
// ProcessEvents is pinned to the main thread and scheduled nowhere by
// platform. The application schedules it, from the Tasks resource, in the
// track handlers it chooses, and returns it in the out dependency:
//
//	return event, ex.Join(in, ex.Schedule(tasks.ProcessEvents, kernel.NoArg{}).Handle())
//
// A job reads files under kernel.Read[platform.FS], with fs.ReadFile,
// fs.ReadDir and the other fs helpers. Under kernel.Write[platform.FS],
// ElevateFileAccess gives the WriteFS that writes, into the writable
// filesystem; nothing else does. The *Values resource keeps a JSON file in
// FS, named by Config.ValuesFile: Get takes the FS, Set, Delete and Flush
// the WriteFS. The file is read once and kept; changes are written by Flush,
// and by platform itself when a window closes.
//
// See docs/design.md.
package platform
