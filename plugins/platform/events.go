package platform

// WindowOpenedEvent is published once Window's operating-system window exists
// and its native handle is valid, or empty while the system has given it
// none: NativeHandleEvent tells the first then.
type WindowOpenedEvent struct {
	Window Window
}

// NativeHandleEvent is published when Window's native handle changes after it
// opened, with the handle as the window state now holds it: empty when the
// system has taken it back, as Android does while the application is in the
// background, and another when the system gives one again. A plugin holding
// what it made over the old handle, as gfx's surface, schedules its release
// on an empty one, after anything still using it, as a frame in flight:
// platform tells the window system the handle is let go only once every job
// of the event's handlers has finished.
type NativeHandleEvent struct {
	Window Window
	Native NativeHandle
}

// WindowClosedEvent is published once Window's operating-system window is
// gone: its entry was removed, or it closed by itself. Window names nothing
// from then on.
type WindowClosedEvent struct {
	Window Window
}

// CloseRequestedEvent is published when the user or the system asks to close
// Window. Unless a handler sets Cancel, platform removes the window's entry
// once the last handler returns, so the window closes on the next
// ProcessEvents run with a WindowClosedEvent, and when that leaves no entry it
// calls Kernel.Terminate: a game that handles nothing quits from its close
// box. A quit the system asks for, such as macOS's ⌘Q or the end of the
// user's session, is a close request of every open window.
type CloseRequestedEvent struct {
	Window Window
	// Cancel, set by a handler, keeps the window: its plugin takes the close
	// over, and closes the window or terminates the application later, from a
	// job, since a handler reads no resource. On a Forced request it only
	// delays: the window system holds the system until the application
	// terminates or its own deadline passes, and the application ends then
	// whatever it does.
	Cancel bool
	// Forced marks a quit the system carries out whatever the application
	// does, such as the end of the user's session: the time to save, not to
	// ask. macOS's ⌘Q and the user's close of a window are unforced.
	Forced bool
}

// ResizeEvent is published when Window's size, framebuffer size or scale
// changes, with all three as the window state now holds them. A window
// system may report a window resized to zero, such as when it is minimized;
// nothing is drawn into a zero framebuffer.
type ResizeEvent struct {
	Window Window
	// Size is in window space.
	Size Size
	// FramebufferSize is in pixels: Size times Scale.
	FramebufferSize Size
	Scale           float32
}

// MonitorMetricsEvent is published when what the monitor Window is on
// measures is first known, in the run that opens the window when the window
// system tells it at once, after its WindowOpenedEvent, and again whenever it
// changes: the window moved to another monitor, or the monitor's size or
// scale changed. Nothing is published while the window system cannot tell;
// WindowManager.MonitorMetrics says when a window system cannot.
type MonitorMetricsEvent struct {
	Window  Window
	Metrics MonitorMetrics
}

// SafeAreaEvent is published when the window system reports a safe area for
// Window other than the one it had, such as on a turn or when the system bars
// show, with the area as the window state now holds it. A window whose safe
// area no window system reported has the whole window, which follows its size
// with no SafeAreaEvent: ResizeEvent tells that change.
type SafeAreaEvent struct {
	Window Window
	// Area is in window space.
	Area Rect
}

// OrientationEvent is published when the window system reports which way
// Window's display faces: once after the window opens, with its first value,
// and on each turn, before the ResizeEvent and the SafeAreaEvent of the same
// turn, a quarter turn swapping the sizes and a half turn changing only
// Reversed and the safe area. The window state holds it before it is
// published. Desktop systems and headless publish none.
type OrientationEvent struct {
	Window Window
	// Orientation holds exactly one flag: OrientationFlagLandscape, the
	// device turned a quarter counterclockwise from upright portrait, its top
	// edge on the player's left, or OrientationFlagPortrait, the device
	// upright.
	Orientation OrientationFlags
	// Reversed turns Orientation to its other side: landscape a quarter
	// clockwise from upright portrait, its top edge on the player's right, and
	// portrait upside down.
	Reversed bool
}

// ApplicationSuspendedEvent is published when the application goes to the
// background, where none of its windows is seen, as on Android when the user
// leaves it or locks the screen: metronome pauses its tracks and sfx its
// voices by default, what else the user would miss is the application's to
// pause, and what it would lose, to save. Desktop systems report none.
type ApplicationSuspendedEvent struct{}

// ApplicationResumedEvent is published when the application comes back from
// the background, after an ApplicationSuspendedEvent.
type ApplicationResumedEvent struct{}

// LowMemoryEvent is published when the system warns that it is short of
// memory and may end the application, as Android does: what a plugin can
// rebuild, such as a cache, is its to free. Desktop systems report none.
type LowMemoryEvent struct{}

// FocusEvent is published when Window gains or loses the keyboard focus.
type FocusEvent struct {
	Window Window
	// Focused is false when the focus is lost.
	Focused bool
}

// ReleaseNativeHandlesEvent is published once, as the kernel stops, from
// platform's Stop, for each plugin holding what it made over a window's
// NativeHandle, as gfx's surfaces, to schedule its release: every job its
// handlers schedule finishes before any of StopWindowSystemEvent's handlers'
// starts, whatever order the plugins are listed in.
type ReleaseNativeHandlesEvent struct{}

// StopWindowSystemEvent is published once, as the kernel stops, after every
// job of ReleaseNativeHandlesEvent's handlers, for the window system's plugin
// to close the windows left open and stop its system, which closes the
// display those native handles were made on.
type StopWindowSystemEvent struct{}

// stopEvent is platform's own event, published once by Stop, whose handler
// publishes ReleaseNativeHandlesEvent and then StopWindowSystemEvent after
// its jobs.
type stopEvent struct{}
