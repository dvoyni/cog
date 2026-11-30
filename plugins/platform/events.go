package platform

// WindowOpenedEvent is published once Window's operating-system window exists
// and its native handle is valid.
type WindowOpenedEvent struct {
	Window Window
}

// WindowClosedEvent is published once Window's operating-system window is
// gone: its entry was removed, or it closed by itself. Window names nothing
// from then on.
type WindowClosedEvent struct {
	Window Window
}

// CloseRequestedEvent is published when the user asks to close Window. It
// closes nothing: the window closes once the application removes its entry.
type CloseRequestedEvent struct {
	Window Window
}

// ResizeEvent is published when Window's size, framebuffer size or scale
// changes, with all three as the window state now holds them.
type ResizeEvent struct {
	Window Window
	// Size is in window space.
	Size Size
	// FramebufferSize is in pixels: Size times Scale.
	FramebufferSize Size
	Scale           float32
}

// FocusEvent is published when Window gains or loses the keyboard focus.
type FocusEvent struct {
	Window Window
	// Focused is false when the focus is lost.
	Focused bool
}
