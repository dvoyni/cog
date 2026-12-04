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
// WindowManager.MonitorMetrics says where gogpu cannot.
type MonitorMetricsEvent struct {
	Window  Window
	Metrics MonitorMetrics
}

// FocusEvent is published when Window gains or loses the keyboard focus.
type FocusEvent struct {
	Window Window
	// Focused is false when the focus is lost.
	Focused bool
}
