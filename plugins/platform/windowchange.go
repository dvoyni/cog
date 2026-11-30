package platform

// WindowChangeKind says what a WindowChange reports.
type WindowChangeKind uint8

const (
	// WindowChangeOpened reports that a window's operating-system window
	// exists, with its sizes, its scale and its native handle, from the Pump
	// after Open.
	WindowChangeOpened WindowChangeKind = iota + 1
	// WindowChangeClosed reports that a window closed by itself, without its
	// entry being removed.
	WindowChangeClosed
	// WindowChangeCloseRequested reports that the user asked to close a
	// window.
	WindowChangeCloseRequested
	// WindowChangeFocus reports that a window gained or lost the keyboard
	// focus: Focused.
	WindowChangeFocus
	// WindowChangeResize reports a window's new size, framebuffer size and
	// scale: Size, FramebufferSize and Scale.
	WindowChangeResize
)

// WindowChange is one raw change the WindowsSocket reports from its Pump,
// which ProcessEvents folds into the window state and publishes as an event.
// It is pointer-free. It names a Window the WindowsSocket was asked to open
// and has not reported closed; any other panics.
type WindowChange struct {
	Kind   WindowChangeKind
	Window Window
	// Size, FramebufferSize, Scale and Native are the opened window's, for
	// WindowChangeOpened; the first three are the resized window's, for
	// WindowChangeResize.
	Size            Size
	FramebufferSize Size
	Scale           float32
	Native          NativeHandle
	// Focused is a WindowChangeFocus's: false when the focus is lost.
	Focused bool
}
