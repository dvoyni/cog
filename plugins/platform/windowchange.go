package platform

// WindowChangeKind says what a WindowChange reports.
type WindowChangeKind uint8

const (
	// WindowChangeOpened reports that a window's operating-system window
	// exists, with its sizes, its scale and its native handle, from the Pump
	// after Open. A window the system has given no handle yet opens with an
	// empty one and may open with zero sizes, its first handle coming with a
	// WindowChangeNativeHandle and its sizes with a WindowChangeResize.
	WindowChangeOpened WindowChangeKind = iota + 1
	// WindowChangeClosed reports that a window closed by itself, without its
	// entry being removed.
	WindowChangeClosed
	// WindowChangeCloseRequested reports that the user or the system asked
	// to close a window: Forced.
	WindowChangeCloseRequested
	// WindowChangeFocus reports that a window gained or lost the keyboard
	// focus: Focused.
	WindowChangeFocus
	// WindowChangeResize reports a window's new size, framebuffer size and
	// scale: Size, FramebufferSize and Scale.
	WindowChangeResize
	// WindowChangeApplicationSuspended reports that the application went to
	// the background, where none of its windows is seen. It names no window.
	WindowChangeApplicationSuspended
	// WindowChangeApplicationResumed reports that the application came back
	// from the background. It names no window.
	WindowChangeApplicationResumed
	// WindowChangeSafeArea reports a window's safe area: SafeArea.
	WindowChangeSafeArea
	// WindowChangeOrientation reports which way a window's display faces:
	// Orientation and Reversed. It is reported once after the window opens,
	// with its first value, and on each turn, before the resize and the safe
	// area of the same turn, from the same Pump. Desktop systems never report
	// it.
	WindowChangeOrientation
	// WindowChangeLowMemory reports that the system is short of memory and
	// may end the application. It names no window.
	WindowChangeLowMemory
	// WindowChangeNativeHandle reports a window's new native handle: Native,
	// empty when the system has taken the handle back. The handles of a
	// window alternate: an empty one follows one that is not, and one that
	// is not follows an empty one only after ReleaseNativeHandle let that
	// one go; any other panics.
	WindowChangeNativeHandle
)

// WindowChange is one raw change the WindowsSocket reports from its Pump,
// which ProcessEvents folds into the window state and publishes as an event.
// It is pointer-free. Except the application's suspend and resume and low
// memory, which name none, it names a Window the WindowsSocket was asked to
// open and has not reported closed; any other panics.
type WindowChange struct {
	Kind   WindowChangeKind
	Window Window
	// Size, FramebufferSize, Scale and Native are the opened window's, for
	// WindowChangeOpened; the first three are the resized window's, for
	// WindowChangeResize, and Native is the window's new handle, for
	// WindowChangeNativeHandle.
	Size            Size
	FramebufferSize Size
	Scale           float32
	Native          NativeHandle
	// Focused is a WindowChangeFocus's: false when the focus is lost.
	Focused bool
	// Forced is a WindowChangeCloseRequested's, as CloseRequestedEvent
	// carries it: true for a quit the system carries out whatever the
	// application does.
	Forced bool
	// SafeArea is a WindowChangeSafeArea's, in window space: the part of the
	// window the system leaves uncovered.
	SafeArea Rect
	// Orientation and Reversed are a WindowChangeOrientation's, as
	// OrientationEvent carries them: Orientation holds exactly one flag, and
	// any other panics.
	Orientation OrientationFlags
	Reversed    bool
}
