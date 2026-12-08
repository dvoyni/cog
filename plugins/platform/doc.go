// Package platform is what the operating system provides to a kernel,
// declared as sockets implementing plugins bind: the window implementation,
// the writable filesystem, the read mounts and the URL opener.
// platform holds no platform code; it owns what is the same for every
// implementation.
//
// The implementing plugins bind to platform's sockets in Init, wherever they
// are listed in Spawn: the window implementation with
// configurator.BindSocket(kernel.Fill[platform.WindowsSocket](...)), the
// writable filesystem with
// configurator.BindSocket(kernel.Fill[platform.WriteFSSocket](...)), and read
// mounts are attached with
// configurator.AttachSocket(platform.ReadMountSocket{...}). The filesystems
// are adapters the application's own plugin binds and attaches: any fs.FS as
// a read mount, its own resource files among them through package
// filesystems, and a writable filesystem from that package. Every
// socket is optional, so a kernel of the files alone can read the values;
// platform puts the files behind the FS resource, which without a writable
// filesystem writes nothing, failing with ErrNoWriteFS.
//
// A job opens a window with Open on the *WindowManager under its write lock,
// and gets the window's Window at once. It changes the window with Change or
// the setters of one field, and closes it with Close. Nothing reaches the
// operating system until ProcessEvents runs: it applies what changed in the
// request through the WindowsSocket, lets it pump, folds the window changes
// it reports into the manager's window state under the write lock, then
// publishes WindowOpenedEvent, WindowClosedEvent, CloseRequestedEvent,
// FocusEvent, ResizeEvent, SafeAreaEvent and OrientationEvent in the order the
// changes arrived, then a MonitorMetricsEvent for each window whose monitor is
// first known or changed, which the window state answers as MonitorMetrics. A close request
// no handler cancels closes its window, and the last window's close calls
// Kernel.Terminate. Beside the entry, SetCursorShape, SetCursorHidden
// and SetCursorMode request the cursor's shape, visibility and mode;
// RequestedCursorShape answers the shape last set, the default shape before
// any, and nothing else of the request is read back. The window state answers
// the mode in force, EffectiveCursorMode, which ProcessEvents re-applies when
// the focus returns. SetCursorPosition moves the cursor on the next run, and
// AppliedCursorPosition answers the last position applied. Positions are in
// window space, a window's logical points. SafeArea answers the part of a
// window the system leaves uncovered, the whole window until the window
// system reports one, as on desktop. SetOrientations requests the
// orientations the system may turn a window to, and Orientation answers which
// way its display faces, unknown on desktop.
//
// What the user does in the windows with a keyboard and a mouse is package
// input's, which reads the window state; its ProcessInput is scheduled after
// ProcessEvents.
//
// The on-screen keyboard is bound to OnScreenKeyboardSocket, and every plugin
// reaches it through the OnScreenKeyboard resource: under its write lock,
// ElevateOnScreenKeyboard gives the WriteOnScreenKeyboard whose Show opens it
// beside a field, answering whether it opened, and whose Hide closes it;
// CoveredArea answers the rect it covers in a window. Its calls reach the
// binding on the spot, not through ProcessEvents. With none bound, Show
// answers false and nothing is covered.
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
// A job opens a URL under kernel.Read[platform.URLOpener], whose Open hands
// it at once to the URLSocket bound, host's on Windows, macOS and
// Linux, and answers ErrNoURLOpener when none is.
//
// See docs/design.md.
package platform
