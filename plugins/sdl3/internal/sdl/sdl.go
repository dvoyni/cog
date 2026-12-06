//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl

import (
	"structs"
	"unsafe"
)

// InitFlags is SDL_InitFlags, the subsystems SDL_Init starts.
type InitFlags uint32

// InitVideo is SDL_INIT_VIDEO, the video subsystem, which starts the events'
// with it.
const InitVideo InitFlags = 0x20

// WindowFlags is SDL_WindowFlags.
type WindowFlags uint64

const (
	// WindowFullscreen is SDL_WINDOW_FULLSCREEN.
	WindowFullscreen WindowFlags = 0x1
	// WindowHidden is SDL_WINDOW_HIDDEN.
	WindowHidden WindowFlags = 0x8
	// WindowResizable is SDL_WINDOW_RESIZABLE.
	WindowResizable WindowFlags = 0x20
	// WindowInputFocus is SDL_WINDOW_INPUT_FOCUS, set while the window has
	// the keyboard's focus.
	WindowInputFocus WindowFlags = 0x200
	// WindowHighPixelDensity is SDL_WINDOW_HIGH_PIXEL_DENSITY, a framebuffer
	// at the display's own density.
	WindowHighPixelDensity WindowFlags = 0x2000
	// WindowMouseRelativeMode is SDL_WINDOW_MOUSE_RELATIVE_MODE, set while
	// the window asks for relative mode and SDL has not refused it.
	WindowMouseRelativeMode WindowFlags = 0x8000
)

// EventType is SDL_EventType, an SDL_Event's Type.
type EventType uint32

const (
	// EventWindowMouseEnter is SDL_EVENT_WINDOW_MOUSE_ENTER, the pointer
	// entering a window.
	EventWindowMouseEnter EventType = 0x20C
	// EventWindowMouseLeave is SDL_EVENT_WINDOW_MOUSE_LEAVE, the pointer
	// leaving a window.
	EventWindowMouseLeave EventType = 0x20D
	// EventWindowCloseRequested is SDL_EVENT_WINDOW_CLOSE_REQUESTED, the
	// user's close of a window, which SDL closes nothing for.
	EventWindowCloseRequested EventType = 0x210
	// EventMouseMotion is SDL_EVENT_MOUSE_MOTION.
	EventMouseMotion EventType = 0x400
)

// SystemCursor is SDL_SystemCursor, a cursor the system draws.
type SystemCursor uint32

// The system cursors the plugin shows, SDL_SYSTEM_CURSOR_*.
const (
	SystemCursorText       SystemCursor = 1
	SystemCursorWait       SystemCursor = 2
	SystemCursorCrosshair  SystemCursor = 3
	SystemCursorNWSEResize SystemCursor = 5
	SystemCursorNESWResize SystemCursor = 6
	SystemCursorEWResize   SystemCursor = 7
	SystemCursorNSResize   SystemCursor = 8
	SystemCursorMove       SystemCursor = 9
	SystemCursorNotAllowed SystemCursor = 10
	SystemCursorPointer    SystemCursor = 11
)

// HintPriority is SDL_HintPriority, how a hint set weighs against the same
// hint set before and against the environment variable of its name.
type HintPriority uint32

// HintOverride is SDL_HINT_OVERRIDE, the priority that sets a hint over the
// environment variable of its name.
const HintOverride HintPriority = 2

// The property names and hints the binding passes, as SDL's headers define
// them.
const (
	// PropWindowWin32InstancePointer is SDL_PROP_WINDOW_WIN32_INSTANCE_POINTER.
	PropWindowWin32InstancePointer = "SDL.window.win32.instance"
	// PropWindowWin32HWNDPointer is SDL_PROP_WINDOW_WIN32_HWND_POINTER.
	PropWindowWin32HWNDPointer = "SDL.window.win32.hwnd"
	// PropWindowX11DisplayPointer is SDL_PROP_WINDOW_X11_DISPLAY_POINTER.
	PropWindowX11DisplayPointer = "SDL.window.x11.display"
	// PropWindowX11WindowNumber is SDL_PROP_WINDOW_X11_WINDOW_NUMBER.
	PropWindowX11WindowNumber = "SDL.window.x11.window"
	// PropWindowWaylandDisplayPointer is SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER.
	PropWindowWaylandDisplayPointer = "SDL.window.wayland.display"
	// PropWindowWaylandSurfacePointer is SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER.
	PropWindowWaylandSurfacePointer = "SDL.window.wayland.surface"
	// HintNoSignalHandlers is SDL_HINT_NO_SIGNAL_HANDLERS.
	HintNoSignalHandlers = "SDL_NO_SIGNAL_HANDLERS"
	// HintQuitOnLastWindowClose is SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE.
	HintQuitOnLastWindowClose = "SDL_QUIT_ON_LAST_WINDOW_CLOSE"
	// HintVideoDriver is SDL_HINT_VIDEO_DRIVER.
	HintVideoDriver = "SDL_VIDEO_DRIVER"
)

// Window is an SDL_Window*, a handle Go passes and never follows; 0 is none.
type Window uintptr

// WindowID is SDL_WindowID, which names a window in its events.
type WindowID uint32

// PropertiesID is SDL_PropertiesID.
type PropertiesID uint32

// Cursor is an SDL_Cursor*, a handle Go passes and never follows; 0 is none.
type Cursor uintptr

// MetalView is an SDL_MetalView, a handle Go passes and never follows; 0 is
// none.
type MetalView uintptr

// Event is SDL_Event, the union of every event's struct, 128 bytes, read
// through the view of its Type.
type Event struct {
	_    structs.HostLayout
	Type EventType
	_    uint32
	_    [15]uint64
}

// Window answers e as the SDL_WindowEvent an SDL_EVENT_WINDOW_* is.
func (e *Event) Window() *WindowEvent {
	return (*WindowEvent)(unsafe.Pointer(e))
}

// WindowEvent is SDL_WindowEvent.
type WindowEvent struct {
	_         structs.HostLayout
	Type      EventType
	Reserved  uint32
	Timestamp uint64
	WindowID  WindowID
	Data1     int32
	Data2     int32
}

// event is the SDL_Event SDL_PollEvent and SDL_PushEvent are passed, a
// variable of the package, which never moves.
var event Event

// sizes is what SDL_GetWindowSize and SDL_GetWindowSizeInPixels write.
var sizes [2]int32

// The addresses of the functions the binding calls through SyscallN, which
// Load resolves.
var (
	sdlSetHint                    uintptr
	sdlSetHintWithPriority        uintptr
	sdlInit                       uintptr
	sdlWasInit                    uintptr
	sdlQuit                       uintptr
	sdlPollEvent                  uintptr
	sdlPushEvent                  uintptr
	sdlCreateWindow               uintptr
	sdlDestroyWindow              uintptr
	sdlGetWindowID                uintptr
	sdlShowWindow                 uintptr
	sdlSetWindowSize              uintptr
	sdlGetWindowSize              uintptr
	sdlGetWindowSizeInPixels      uintptr
	sdlGetWindowProperties        uintptr
	sdlGetPointerProperty         uintptr
	sdlGetNumberProperty          uintptr
	sdlMetalCreateView            uintptr
	sdlMetalGetLayer              uintptr
	sdlMetalDestroyView           uintptr
	sdlGetWindowFlags             uintptr
	sdlClearError                 uintptr
	sdlFlushEvent                 uintptr
	sdlCreateSystemCursor         uintptr
	sdlGetDefaultCursor           uintptr
	sdlGetCursor                  uintptr
	sdlSetCursor                  uintptr
	sdlShowCursor                 uintptr
	sdlHideCursor                 uintptr
	sdlCursorVisible              uintptr
	sdlSetWindowMouseGrab         uintptr
	sdlGetWindowMouseGrab         uintptr
	sdlSetWindowRelativeMouseMode uintptr
	sdlGetError                   func() string
	sdlGetCurrentVideoDriver      func() string
	sdlGetWindowDisplayScale      func(Window) float32
	sdlGetWindowPixelDensity      func(Window) float32
	sdlWarpMouseInWindow          func(Window, float32, float32)
)

// procSymbols is every function Load resolves: its address for SyscallN, or
// the Go function purego.RegisterFunc makes for one taking or answering a
// float or answering a string.
var procSymbols = []procSymbol{
	{name: "SDL_SetHint", address: &sdlSetHint},
	{name: "SDL_SetHintWithPriority", address: &sdlSetHintWithPriority},
	{name: "SDL_Init", address: &sdlInit},
	{name: "SDL_WasInit", address: &sdlWasInit},
	{name: "SDL_Quit", address: &sdlQuit},
	{name: "SDL_PollEvent", address: &sdlPollEvent},
	{name: "SDL_PushEvent", address: &sdlPushEvent},
	{name: "SDL_CreateWindow", address: &sdlCreateWindow},
	{name: "SDL_DestroyWindow", address: &sdlDestroyWindow},
	{name: "SDL_GetWindowID", address: &sdlGetWindowID},
	{name: "SDL_ShowWindow", address: &sdlShowWindow},
	{name: "SDL_SetWindowSize", address: &sdlSetWindowSize},
	{name: "SDL_GetWindowSize", address: &sdlGetWindowSize},
	{name: "SDL_GetWindowSizeInPixels", address: &sdlGetWindowSizeInPixels},
	{name: "SDL_GetWindowProperties", address: &sdlGetWindowProperties},
	{name: "SDL_GetPointerProperty", address: &sdlGetPointerProperty},
	{name: "SDL_GetNumberProperty", address: &sdlGetNumberProperty},
	{name: "SDL_Metal_CreateView", address: &sdlMetalCreateView},
	{name: "SDL_Metal_GetLayer", address: &sdlMetalGetLayer},
	{name: "SDL_Metal_DestroyView", address: &sdlMetalDestroyView},
	{name: "SDL_GetWindowFlags", address: &sdlGetWindowFlags},
	{name: "SDL_ClearError", address: &sdlClearError},
	{name: "SDL_FlushEvent", address: &sdlFlushEvent},
	{name: "SDL_CreateSystemCursor", address: &sdlCreateSystemCursor},
	{name: "SDL_GetDefaultCursor", address: &sdlGetDefaultCursor},
	{name: "SDL_GetCursor", address: &sdlGetCursor},
	{name: "SDL_SetCursor", address: &sdlSetCursor},
	{name: "SDL_ShowCursor", address: &sdlShowCursor},
	{name: "SDL_HideCursor", address: &sdlHideCursor},
	{name: "SDL_CursorVisible", address: &sdlCursorVisible},
	{name: "SDL_SetWindowMouseGrab", address: &sdlSetWindowMouseGrab},
	{name: "SDL_GetWindowMouseGrab", address: &sdlGetWindowMouseGrab},
	{name: "SDL_SetWindowRelativeMouseMode", address: &sdlSetWindowRelativeMouseMode},
	{name: "SDL_GetError", function: &sdlGetError},
	{name: "SDL_GetCurrentVideoDriver", function: &sdlGetCurrentVideoDriver},
	{name: "SDL_GetWindowDisplayScale", function: &sdlGetWindowDisplayScale},
	{name: "SDL_GetWindowPixelDensity", function: &sdlGetWindowPixelDensity},
	{name: "SDL_WarpMouseInWindow", function: &sdlWarpMouseInWindow},
}

// GetError answers SDL's last error on this thread, "" for none.
func GetError() string {
	return sdlGetError()
}

// ClearError clears SDL's last error on this thread, so that GetError
// answers what a call after it sets, "" for none.
func ClearError() {
	call(sdlClearError, 0)
}

// SetHint sets hint name to value, and answers whether it took.
func SetHint(name, value string) bool {
	startText()
	words[0], words[1] = cString(name), cString(value)
	return boolResult(call(sdlSetHint, 2))
}

// SetHintWithPriority sets hint name to value at priority, and answers
// whether it took: SetHint's is below the environment variable of the hint's
// name, HintOverride above it.
func SetHintWithPriority(name, value string, priority HintPriority) bool {
	startText()
	words[0], words[1], words[2] = cString(name), cString(value), uintptr(priority)
	return boolResult(call(sdlSetHintWithPriority, 3))
}

// Init starts the subsystems of flags, and answers whether they started;
// GetError says why not.
func Init(flags InitFlags) bool {
	words[0] = uintptr(flags)
	return boolResult(call(sdlInit, 1))
}

// WasInit answers which of the subsystems of flags are started.
func WasInit(flags InitFlags) InitFlags {
	words[0] = uintptr(flags)
	return InitFlags(call(sdlWasInit, 1))
}

// Quit stops every subsystem, destroying every window left.
func Quit() {
	call(sdlQuit, 0)
}

// PollEvent pumps the operating system's events, and copies the next one
// into e, answering false, with e as it was, when none is pending. It never
// waits.
func PollEvent(e *Event) bool {
	words[0] = uintptr(unsafe.Pointer(&event))
	if !boolResult(call(sdlPollEvent, 1)) {
		return false
	}
	*e = event
	return true
}

// PushEvent adds a copy of e to the end of SDL's queue, and answers whether
// it did.
func PushEvent(e *Event) bool {
	event = *e
	words[0] = uintptr(unsafe.Pointer(&event))
	return boolResult(call(sdlPushEvent, 1))
}

// FlushEvent drops every event of type typ from SDL's queue.
func FlushEvent(typ EventType) {
	words[0] = uintptr(typ)
	call(sdlFlushEvent, 1)
}

// GetCurrentVideoDriver answers the name of the video driver SDL started,
// "windows", "x11", "wayland" or "cocoa" on a desktop, and "" before SDL has
// started its video.
func GetCurrentVideoDriver() string {
	return sdlGetCurrentVideoDriver()
}

// CreateWindow opens a window titled title, width by height in SDL's window
// coordinates, as flags ask, and answers it, or 0 when it fails.
func CreateWindow(title string, width, height int32, flags WindowFlags) Window {
	startText()
	words[0], words[1], words[2], words[3] = cString(title), uintptr(width), uintptr(height), uintptr(flags)
	return Window(call(sdlCreateWindow, 4))
}

// DestroyWindow destroys window.
func DestroyWindow(window Window) {
	words[0] = uintptr(window)
	call(sdlDestroyWindow, 1)
}

// GetWindowID answers the ID window's events name it by, or 0 when it
// fails.
func GetWindowID(window Window) WindowID {
	words[0] = uintptr(window)
	return WindowID(call(sdlGetWindowID, 1))
}

// ShowWindow shows window, and answers whether it did.
func ShowWindow(window Window) bool {
	words[0] = uintptr(window)
	return boolResult(call(sdlShowWindow, 1))
}

// SetWindowSize asks for window's size in SDL's window coordinates, and
// answers whether SDL took the request, which some systems apply later.
func SetWindowSize(window Window, width, height int32) bool {
	words[0], words[1], words[2] = uintptr(window), uintptr(width), uintptr(height)
	return boolResult(call(sdlSetWindowSize, 3))
}

// GetWindowSize answers window's size in SDL's window coordinates, and
// whether SDL could tell it.
func GetWindowSize(window Window) (width, height int32, ok bool) {
	return getSize(sdlGetWindowSize, window)
}

// GetWindowSizeInPixels answers window's size in pixels, and whether SDL
// could tell it.
func GetWindowSizeInPixels(window Window) (width, height int32, ok bool) {
	return getSize(sdlGetWindowSizeInPixels, window)
}

// getSize calls fn, a function writing window's width and height, through
// sizes.
func getSize(fn uintptr, window Window) (width, height int32, ok bool) {
	words[0], words[1], words[2] = uintptr(window), uintptr(unsafe.Pointer(&sizes[0])), uintptr(unsafe.Pointer(&sizes[1]))
	ok = boolResult(call(fn, 3))
	return sizes[0], sizes[1], ok
}

// GetWindowDisplayScale answers how many pixels window's content takes per
// unit of the system's own scale: its pixel density times the display's
// content scale, or 0 when it fails.
func GetWindowDisplayScale(window Window) float32 {
	return sdlGetWindowDisplayScale(window)
}

// GetWindowPixelDensity answers how many pixels window's framebuffer has per
// unit of SDL's window coordinates, or 0 when it fails.
func GetWindowPixelDensity(window Window) float32 {
	return sdlGetWindowPixelDensity(window)
}

// GetWindowProperties answers window's properties, or 0 when it fails.
func GetWindowProperties(window Window) PropertiesID {
	words[0] = uintptr(window)
	return PropertiesID(call(sdlGetWindowProperties, 1))
}

// GetPointerProperty answers the pointer props holds under name, a C pointer
// Go passes and never follows, or fallback when it holds none.
func GetPointerProperty(props PropertiesID, name string, fallback uintptr) uintptr {
	startText()
	words[0], words[1], words[2] = uintptr(props), cString(name), fallback
	return call(sdlGetPointerProperty, 3)
}

// GetNumberProperty answers the number props holds under name, or fallback
// when it holds none.
func GetNumberProperty(props PropertiesID, name string, fallback int64) int64 {
	startText()
	words[0], words[1], words[2] = uintptr(props), cString(name), uintptr(fallback)
	return int64(call(sdlGetNumberProperty, 3))
}

// MetalCreateView adds a view backed by a CAMetalLayer to window, on macOS,
// and answers it, or 0 when it fails.
func MetalCreateView(window Window) MetalView {
	words[0] = uintptr(window)
	return MetalView(call(sdlMetalCreateView, 1))
}

// MetalGetLayer answers view's CAMetalLayer, a C pointer Go passes and never
// follows, or 0 when it fails.
func MetalGetLayer(view MetalView) uintptr {
	words[0] = uintptr(view)
	return call(sdlMetalGetLayer, 1)
}

// MetalDestroyView removes view from its window and destroys it, before the
// window is destroyed.
func MetalDestroyView(view MetalView) {
	words[0] = uintptr(view)
	call(sdlMetalDestroyView, 1)
}

// GetWindowFlags answers window's flags.
func GetWindowFlags(window Window) WindowFlags {
	words[0] = uintptr(window)
	return WindowFlags(call(sdlGetWindowFlags, 1))
}

// CreateSystemCursor answers a new cursor drawn as the system draws id, which
// SDL destroys at Quit, or 0 when it fails.
func CreateSystemCursor(id SystemCursor) Cursor {
	words[0] = uintptr(id)
	return Cursor(call(sdlCreateSystemCursor, 1))
}

// GetDefaultCursor answers the system's default cursor, the arrow, or 0 when
// SDL's video has not started.
func GetDefaultCursor() Cursor {
	return Cursor(call(sdlGetDefaultCursor, 0))
}

// GetCursor answers the cursor SDL shows, or 0 for none.
func GetCursor() Cursor {
	return Cursor(call(sdlGetCursor, 0))
}

// SetCursor makes cursor the one SDL shows over its windows, process-wide,
// and answers whether it did.
func SetCursor(cursor Cursor) bool {
	words[0] = uintptr(cursor)
	return boolResult(call(sdlSetCursor, 1))
}

// ShowCursor shows the cursor over SDL's windows, process-wide, and answers
// whether it did.
func ShowCursor() bool {
	return boolResult(call(sdlShowCursor, 0))
}

// HideCursor hides the cursor over SDL's windows, process-wide, and answers
// whether it did.
func HideCursor() bool {
	return boolResult(call(sdlHideCursor, 0))
}

// CursorVisible answers whether the cursor is shown, as ShowCursor and
// HideCursor last left it.
func CursorVisible() bool {
	return boolResult(call(sdlCursorVisible, 0))
}

// SetWindowMouseGrab confines the mouse to window while it has the focus, or
// frees it, and answers false when the system refused the confinement.
func SetWindowMouseGrab(window Window, grabbed bool) bool {
	words[0], words[1] = uintptr(window), boolWord(grabbed)
	return boolResult(call(sdlSetWindowMouseGrab, 2))
}

// GetWindowMouseGrab answers whether the mouse is confined to window now:
// false while it lacks the focus.
func GetWindowMouseGrab(window Window) bool {
	words[0] = uintptr(window)
	return boolResult(call(sdlGetWindowMouseGrab, 1))
}

// SetWindowRelativeMouseMode puts the mouse in relative mode while window has
// the focus, hiding the cursor and holding it in place, or takes it out, and
// answers false when the system refused relative mode.
func SetWindowRelativeMouseMode(window Window, enabled bool) bool {
	words[0], words[1] = uintptr(window), boolWord(enabled)
	return boolResult(call(sdlSetWindowRelativeMouseMode, 2))
}

// WarpMouseInWindow moves the cursor to x, y in window's SDL window
// coordinates. It answers nothing: SDL sets its error where the system
// refuses.
func WarpMouseInWindow(window Window, x, y float32) {
	sdlWarpMouseInWindow(window, x, y)
}
