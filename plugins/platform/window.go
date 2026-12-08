package platform

// Window names one window: an opaque, pointer-free handle, given by
// WindowManager.Open from a counter that is never reused. A Window kept past
// its window's close names nothing, never a window opened later. The zero
// Window names none, but for the getters of the window state and of input's
// State, where it reads the only window the window state knows, and panics
// unless it knows exactly one: a game of one window needs no handle.
type Window struct {
	id uint64
}

// Size is a width and a height: in window space for a window's size, in
// pixels for its framebuffer's.
type Size struct {
	Width, Height int
}

// Point is a pair of coordinates, X rightward and Y downward: a position in
// window space, a window's logical points from its top left corner, or the
// difference between two, or the amounts of a scroll.
type Point struct {
	X, Y float32
}

// Rect is an area of a window in window space: its top left corner at X and
// Y, from the window's top left, and its Width and Height. The zero Rect is
// empty.
type Rect struct {
	X, Y, Width, Height float32
}

// WindowEntry is what the application wants one window to be: its entry in
// the WindowRequest.
type WindowEntry struct {
	Title string
	// Size is the window's size in window space.
	Size       Size
	Fullscreen bool
	// Hidden keeps the window off screen. The zero entry is a visible window.
	Hidden bool
	// Orientations are the orientations the system may turn the window to,
	// within the player's rotation lock. Zero asks nothing: the window system
	// is not asked, and the window keeps those it has, the package's until
	// others are asked. Desktop systems ignore it.
	Orientations OrientationFlags
}

// OrientationFlags is a set of orientations, which way a window's display
// faces the player, each flag both sides of its axis: the orientations a
// window allows, or, holding exactly one flag, the one it faces.
type OrientationFlags uint8

const (
	// OrientationFlagLandscape is landscape: the device turned a quarter
	// counterclockwise from upright portrait, its top edge on the player's
	// left, or, reversed, a quarter clockwise, its top edge on the right.
	OrientationFlagLandscape OrientationFlags = 1 << iota
	// OrientationFlagPortrait is portrait: the device upright, or, reversed,
	// upside down.
	OrientationFlagPortrait
)

// MonitorMetrics is what the monitor a window is on measures: the area
// fullscreen covers and the scale windows take there.
type MonitorMetrics struct {
	// Size is the monitor's size in pixels.
	Size Size
	// Scale is how many framebuffer pixels one window-space point covers
	// there, as the window system reports it.
	Scale float32
}

// WindowSystem names the window system a NativeHandle belongs to, which says
// what its Display and Window hold. The zero WindowSystem names none: a
// window of no operating system, as the headless adapter's.
type WindowSystem uint8

const (
	// WindowSystemWindows is Win32.
	WindowSystemWindows WindowSystem = iota + 1
	// WindowSystemX11 is X11, XWayland included.
	WindowSystemX11
	// WindowSystemWayland is Wayland.
	WindowSystemWayland
	// WindowSystemMacOS is macOS's Cocoa, drawn through Metal.
	WindowSystemMacOS
	// WindowSystemAndroid is Android's NativeActivity, drawn through Vulkan.
	WindowSystemAndroid
)

// NativeHandle is what the operating system names a window by, which gfx
// creates its surface from: the window system, the display or instance, and
// the window. It is empty, its system named and its Window 0, while the
// system has taken the window's handle back, as Android does while the
// application is in the background; IsEmpty tells.
type NativeHandle struct {
	// System is the window system the window belongs to.
	System WindowSystem
	// Display is the HINSTANCE on Windows, the Display* on X11, the
	// wl_display* on Wayland, and 0 on macOS and Android.
	Display uintptr
	// Window is the HWND on Windows, the window's XID on X11, the
	// wl_surface* on Wayland, on macOS the CAMetalLayer of the window's
	// Metal view, and on Android the activity's ANativeWindow*.
	Window uintptr
}

// IsEmpty answers whether h is empty: its System named and its Window 0, so
// the window has no handle to draw into until the system gives it another.
// The zero NativeHandle, of a window of no operating system, is not empty.
func (h NativeHandle) IsEmpty() bool {
	return h.System != 0 && h.Window == 0
}
