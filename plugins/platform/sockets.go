package platform

// WindowsSocket is the window seam: it opens, changes and closes
// operating-system windows and pumps their events. At most one plugin fills
// it, in its Init, with
// configurator.BindSocket(kernel.Fill[platform.WindowsSocket](...)); a
// kernel with none, such as one spawned only to read the values, applies no
// window request. Only ProcessEvents calls it, on the main thread.
type WindowsSocket interface {
	// Open creates window's operating-system window as entry asks. It reports
	// the window open with a WindowChangeOpened from a later Pump, at the
	// latest the one of this run.
	Open(window Window, entry WindowEntry) error
	// Change applies to window what differs between previous and next, its
	// entry as last applied and as requested now.
	Change(window Window, previous, next WindowEntry) error
	// SetCursor applies cursor to window's cursor: after Open when it is not
	// the zero request, when it changes, and when the window regains the
	// focus without its requested mode in force.
	SetCursor(window Window, cursor CursorRequest) error
	// EffectiveCursorMode answers the cursor mode in force in window, which
	// differs from the requested one while the window lacks the focus or the
	// platform lacks the mode. ProcessEvents asks it for every window after
	// each Pump.
	EffectiveCursorMode(window Window) CursorMode
	// MonitorMetrics answers what the monitor window is on measures, and
	// false where the system cannot tell. ProcessEvents asks it for every
	// window open after each Pump.
	MonitorMetrics(window Window) (MonitorMetrics, bool)
	// SetCursorPosition moves the cursor to position in window's window
	// space, producing no pointer move, or answers why it cannot.
	SetCursorPosition(window Window, position Point) error
	// Close destroys window's operating-system window. platform publishes its
	// WindowClosedEvent itself; Close reports nothing.
	Close(window Window) error
	// ReleaseNativeHandle tells that nothing uses window's last native
	// handle any more, after a WindowChangeNativeHandle emptied it, so the
	// system may take it: ProcessEvents calls it once for each empty handle,
	// in the first run after every job of its NativeHandleEvent has
	// finished, or in the next run when nothing scheduled any, and never for
	// a window closed before then, whose Close lets go of everything. A
	// window system that never empties a handle, as every desktop one, does
	// nothing.
	ReleaseNativeHandle(window Window)
	// Pump handles the operating system's pending events, appends the window
	// changes they make to changes, the focus and native handle changes among
	// them, the application's suspends and resumes, and the system's warnings
	// of low memory, in the order they happened, and answers it.
	Pump(changes []WindowChange) []WindowChange
}

// DeviceSleepSocket is the device's sleep seam: it keeps the device awake for
// the game, its display from sleeping and its screensaver from starting after
// the system's idle timeout, as a player reads or watches without touching
// it, or lets it sleep. At most one plugin fills it, the window system's, in
// its Init, with
// configurator.BindSocket(kernel.Fill[platform.DeviceSleepSocket](...)); with
// none, the system's idle timeout applies as to any app. Only ProcessEvents
// calls it, on the main thread, at its first run, with
// Config.AllowDeviceSleep.
type DeviceSleepSocket interface {
	// SetDeviceSleepAllowed lets the device sleep after the system's idle
	// timeout, where allowed is true, or keeps it awake from now on, until
	// the binding's plugin stops: while the game runs, or, on a system that
	// keeps a device awake for a window, while one of the game's windows is
	// shown.
	SetDeviceSleepAllowed(allowed bool)
}

// OnScreenKeyboardSocket is the on-screen keyboard: the keyboard the system
// or the storefront shows over the game, for a player with no physical one,
// whose typing arrives as ordinary input. At most one plugin fills it, in its
// Init, with
// configurator.BindSocket(kernel.Fill[platform.OnScreenKeyboardSocket](...));
// with none, the OnScreenKeyboard resource opens nothing and covers nothing.
// platform calls it on the spot, from the job that holds the resource, on any
// thread: a keyboard the system shows from one thread alone takes it there
// itself.
type OnScreenKeyboardSocket interface {
	// Show opens the keyboard over window, beside field, the rect being
	// edited in window space, and answers whether it opened.
	Show(window Window, field Rect) bool
	// Hide closes the keyboard over window, if it is open.
	Hide(window Window)
	// CoveredArea answers the rect the keyboard covers in window, in window
	// space: empty while it is closed there, and where the keyboard does not
	// tell.
	CoveredArea(window Window) Rect
}

// WriteFSSocket is the writable filesystem, which at most one plugin fills in
// its Init with configurator.BindSocket(kernel.Fill[platform.WriteFSSocket](...)), made by
// package filesystems: NewWriteFS. It is
// searched before every read mount, and writes land in it; with none bound,
// every write fails with ErrNoWriteFS. It is no resource: jobs write through
// ElevateFileAccess, so the lock on the FS resource keeps readers from seeing
// a file mid-write.
type WriteFSSocket interface {
	WriteFS
}

// ReadMountSocket is one read-only layer of the FS resource, which any
// plugin attaches in its Init with
// configurator.AttachSocket(platform.ReadMountSocket{...}): an embed.FS, an
// os.DirFS, any fs.FS. Higher priorities are searched first, equal ones in
// plugin order, all after the writable filesystem. With a Prefix, a valid
// path such as "cog.render", the mount's files appear under that folder
// alone: its "mip.wgsl" is read as "cog.render/mip.wgsl", and a higher layer
// holding that name overrides it.
type ReadMountSocket struct {
	FS       FS
	Priority int
	Prefix   string
}

// URLSocket opens URLs for the URLOpener resource, which at most one plugin
// fills in its Init with
// configurator.BindSocket(kernel.Fill[platform.URLSocket](...)): the host
// plugin, through the system's own command on Windows, macOS and Linux, and
// through Intent.ACTION_VIEW on Android. An
// adapter such as a storefront's, listed after it, wraps it with a
// configurator.BindSocket[platform.URLSocket] of its own, handing what it
// does not open to the binding it replaces, never to URLOpener, which
// answers the adapter itself. With none bound, URLOpener answers
// ErrNoURLOpener. platform calls it from any job reading URLOpener, several
// at once, so it takes calls from any goroutine.
type URLSocket interface {
	// Open asks the system to open url with what takes it, such as the
	// default browser for https://, and answers why it could not.
	Open(url string) error
}

// OperatingSystemSocket answers the OperatingSystem resource what system the
// game runs on, which at most one plugin fills in its Init with
// configurator.BindSocket(kernel.Fill[platform.OperatingSystemSocket](...)):
// the window system's plugin, host on Windows, macOS, Linux and Android, and
// the headless plugin with the system its Config names. A plugin that knows
// better, listed after it, binds it again with a
// configurator.BindSocket[platform.OperatingSystemSocket] of its own, handed
// the binding it replaces: one telling a Steam Deck from a Linux desktop
// answers a name of its own and hands the rest on. With none bound, every
// answer is empty. A binding answers the same for as long as the kernel
// runs, and platform calls it from any job reading OperatingSystem, several
// at once, so it takes calls from any goroutine.
type OperatingSystemSocket interface {
	// Name answers the operating system the game runs on: one of the
	// OperatingSystem… constants, or a name of the binding's own.
	Name() string
	// Version answers the system's version as the system tells it, such as
	// 10.0.26100 on Windows, 14.5 on macOS, the kernel's release on Linux,
	// 6.8.0-45-generic, and the release on Android, 15, or "" where it is
	// not known.
	Version() string
	// DeviceModel answers the model of the device the game runs on as its
	// system tells it, such as moto g06, or "" where the system tells none,
	// as on a desktop.
	DeviceModel() string
	// DeviceManufacturer answers who made the device the game runs on as its
	// system tells it, such as motorola, or "" where the system tells none,
	// as on a desktop.
	DeviceManufacturer() string
}
