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
	// WindowHighPixelDensity is SDL_WINDOW_HIGH_PIXEL_DENSITY, a framebuffer
	// at the display's own density.
	WindowHighPixelDensity WindowFlags = 0x2000
)

// EventType is SDL_EventType, an SDL_Event's Type.
type EventType uint32

const (
	// EventDisplayDesktopModeChanged is SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED.
	EventDisplayDesktopModeChanged EventType = 0x155
	// EventDisplayCurrentModeChanged is SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED.
	EventDisplayCurrentModeChanged EventType = 0x156
	// EventDisplayContentScaleChanged is
	// SDL_EVENT_DISPLAY_CONTENT_SCALE_CHANGED.
	EventDisplayContentScaleChanged EventType = 0x157
	// EventWindowResized is SDL_EVENT_WINDOW_RESIZED.
	EventWindowResized EventType = 0x206
	// EventWindowPixelSizeChanged is SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED.
	EventWindowPixelSizeChanged EventType = 0x207
	// EventWindowFocusGained is SDL_EVENT_WINDOW_FOCUS_GAINED, the keyboard
	// focus gained.
	EventWindowFocusGained EventType = 0x20e
	// EventWindowFocusLost is SDL_EVENT_WINDOW_FOCUS_LOST.
	EventWindowFocusLost EventType = 0x20f
	// EventWindowCloseRequested is SDL_EVENT_WINDOW_CLOSE_REQUESTED, the
	// user's close of a window, which SDL closes nothing for.
	EventWindowCloseRequested EventType = 0x210
	// EventWindowDisplayChanged is SDL_EVENT_WINDOW_DISPLAY_CHANGED, the
	// window moved to another display.
	EventWindowDisplayChanged EventType = 0x213
	// EventWindowDisplayScaleChanged is
	// SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED.
	EventWindowDisplayScaleChanged EventType = 0x214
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

// DisplayID is SDL_DisplayID, which names a display; 0 is none.
type DisplayID uint32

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

// DisplayMode is SDL_DisplayMode.
type DisplayMode struct {
	_                      structs.HostLayout
	DisplayID              DisplayID
	Format                 uint32
	W                      int32
	H                      int32
	PixelDensity           float32
	RefreshRate            float32
	RefreshRateNumerator   int32
	RefreshRateDenominator int32
	Internal               uintptr
}

// event is the SDL_Event SDL_PollEvent and SDL_PushEvent are passed, a
// variable of the package, which never moves.
var event Event

// sizes is what SDL_GetWindowSize and SDL_GetWindowSizeInPixels write.
var sizes [2]int32

// The addresses of the functions the binding calls through SyscallN, which
// Load resolves.
var (
	sdlSetHint                uintptr
	sdlSetHintWithPriority    uintptr
	sdlInit                   uintptr
	sdlWasInit                uintptr
	sdlQuit                   uintptr
	sdlPollEvent              uintptr
	sdlPushEvent              uintptr
	sdlCreateWindow           uintptr
	sdlDestroyWindow          uintptr
	sdlGetWindowID            uintptr
	sdlShowWindow             uintptr
	sdlHideWindow             uintptr
	sdlRaiseWindow            uintptr
	sdlSetWindowTitle         uintptr
	sdlSetWindowFullscreen    uintptr
	sdlGetWindowFlags         uintptr
	sdlGetDisplayForWindow    uintptr
	sdlSetWindowSize          uintptr
	sdlGetWindowSize          uintptr
	sdlGetWindowSizeInPixels  uintptr
	sdlGetWindowProperties    uintptr
	sdlGetPointerProperty     uintptr
	sdlGetNumberProperty      uintptr
	sdlMetalCreateView        uintptr
	sdlMetalGetLayer          uintptr
	sdlMetalDestroyView       uintptr
	sdlGetError               func() string
	sdlGetCurrentVideoDriver  func() string
	sdlGetWindowDisplayScale  func(Window) float32
	sdlGetWindowPixelDensity  func(Window) float32
	sdlGetWindowTitle         func(Window) string
	sdlGetDesktopDisplayMode  func(DisplayID) *DisplayMode
	sdlGetDisplayContentScale func(DisplayID) float32
)

// procSymbols is every function Load resolves: its address for SyscallN, or
// the Go function purego.RegisterFunc makes for one taking or answering a
// float, or answering a string or a pointer to a struct of SDL's.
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
	{name: "SDL_HideWindow", address: &sdlHideWindow},
	{name: "SDL_RaiseWindow", address: &sdlRaiseWindow},
	{name: "SDL_SetWindowTitle", address: &sdlSetWindowTitle},
	{name: "SDL_SetWindowFullscreen", address: &sdlSetWindowFullscreen},
	{name: "SDL_GetWindowFlags", address: &sdlGetWindowFlags},
	{name: "SDL_GetDisplayForWindow", address: &sdlGetDisplayForWindow},
	{name: "SDL_SetWindowSize", address: &sdlSetWindowSize},
	{name: "SDL_GetWindowSize", address: &sdlGetWindowSize},
	{name: "SDL_GetWindowSizeInPixels", address: &sdlGetWindowSizeInPixels},
	{name: "SDL_GetWindowProperties", address: &sdlGetWindowProperties},
	{name: "SDL_GetPointerProperty", address: &sdlGetPointerProperty},
	{name: "SDL_GetNumberProperty", address: &sdlGetNumberProperty},
	{name: "SDL_Metal_CreateView", address: &sdlMetalCreateView},
	{name: "SDL_Metal_GetLayer", address: &sdlMetalGetLayer},
	{name: "SDL_Metal_DestroyView", address: &sdlMetalDestroyView},
	{name: "SDL_GetError", function: &sdlGetError},
	{name: "SDL_GetCurrentVideoDriver", function: &sdlGetCurrentVideoDriver},
	{name: "SDL_GetWindowDisplayScale", function: &sdlGetWindowDisplayScale},
	{name: "SDL_GetWindowPixelDensity", function: &sdlGetWindowPixelDensity},
	{name: "SDL_GetWindowTitle", function: &sdlGetWindowTitle},
	{name: "SDL_GetDesktopDisplayMode", function: &sdlGetDesktopDisplayMode},
	{name: "SDL_GetDisplayContentScale", function: &sdlGetDisplayContentScale},
}

// GetError answers SDL's last error on this thread, "" for none.
func GetError() string {
	return sdlGetError()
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

// HideWindow hides window, and answers whether it did.
func HideWindow(window Window) bool {
	words[0] = uintptr(window)
	return boolResult(call(sdlHideWindow, 1))
}

// RaiseWindow brings window above the others and asks the system for the
// input focus, and answers whether SDL asked; the system may refuse.
func RaiseWindow(window Window) bool {
	words[0] = uintptr(window)
	return boolResult(call(sdlRaiseWindow, 1))
}

// SetWindowTitle sets window's title, in UTF-8, and answers whether it did.
func SetWindowTitle(window Window, title string) bool {
	startText()
	words[0], words[1] = uintptr(window), cString(title)
	return boolResult(call(sdlSetWindowTitle, 2))
}

// GetWindowTitle answers window's title, "" when it fails.
func GetWindowTitle(window Window) string {
	return sdlGetWindowTitle(window)
}

// SetWindowFullscreen asks for window fullscreen, on the desktop's own mode,
// or out of it, and answers whether SDL took the request, which some systems
// apply later.
func SetWindowFullscreen(window Window, fullscreen bool) bool {
	words[0], words[1] = uintptr(window), 0
	if fullscreen {
		words[1] = 1
	}
	return boolResult(call(sdlSetWindowFullscreen, 2))
}

// GetWindowFlags answers window's flags.
func GetWindowFlags(window Window) WindowFlags {
	words[0] = uintptr(window)
	return WindowFlags(call(sdlGetWindowFlags, 1))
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

// GetDisplayForWindow answers the display window is on, or 0 when it
// fails.
func GetDisplayForWindow(window Window) DisplayID {
	words[0] = uintptr(window)
	return DisplayID(call(sdlGetDisplayForWindow, 1))
}

// GetDesktopDisplayMode answers a copy of display's desktop mode, and false
// when it fails.
func GetDesktopDisplayMode(display DisplayID) (DisplayMode, bool) {
	mode := sdlGetDesktopDisplayMode(display)
	if mode == nil {
		return DisplayMode{}, false
	}
	return *mode, true
}

// GetDisplayContentScale answers display's content scale, the scale the
// system's settings give its content, or 0 when it fails.
func GetDisplayContentScale(display DisplayID) float32 {
	return sdlGetDisplayContentScale(display)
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
