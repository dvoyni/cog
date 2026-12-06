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
	// EventWindowMinimized is SDL_EVENT_WINDOW_MINIMIZED.
	EventWindowMinimized EventType = 0x209
	// EventWindowMaximized is SDL_EVENT_WINDOW_MAXIMIZED, which also ends a
	// minimize into a maximized window.
	EventWindowMaximized EventType = 0x20A
	// EventWindowRestored is SDL_EVENT_WINDOW_RESTORED, the window back at its
	// normal size and position from a minimize or a maximize.
	EventWindowRestored EventType = 0x20B
	// EventWindowMouseEnter is SDL_EVENT_WINDOW_MOUSE_ENTER, the pointer come
	// over a window, which takes the mouse's focus.
	EventWindowMouseEnter EventType = 0x20C
	// EventWindowMouseLeave is SDL_EVENT_WINDOW_MOUSE_LEAVE, the pointer gone
	// from a window.
	EventWindowMouseLeave EventType = 0x20D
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
	// EventKeyDown is SDL_EVENT_KEY_DOWN, a key pressed or repeated.
	EventKeyDown EventType = 0x300
	// EventKeyUp is SDL_EVENT_KEY_UP, a key released.
	EventKeyUp EventType = 0x301
	// EventTextInput is SDL_EVENT_TEXT_INPUT, text typed in a window whose
	// text input is on, after the layout, dead keys and input method.
	EventTextInput EventType = 0x303
	// EventKeymapChanged is SDL_EVENT_KEYMAP_CHANGED, the keyboard's layout
	// changed.
	EventKeymapChanged EventType = 0x304
	// EventMouseMotion is SDL_EVENT_MOUSE_MOTION, the mouse moved.
	EventMouseMotion EventType = 0x400
	// EventMouseButtonDown is SDL_EVENT_MOUSE_BUTTON_DOWN, a mouse button
	// pressed.
	EventMouseButtonDown EventType = 0x401
	// EventMouseButtonUp is SDL_EVENT_MOUSE_BUTTON_UP, a mouse button
	// released.
	EventMouseButtonUp EventType = 0x402
	// EventMouseWheel is SDL_EVENT_MOUSE_WHEEL, a scroll.
	EventMouseWheel EventType = 0x403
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

// Scancode is SDL_Scancode, a key by its position, as USB's HID usage page
// numbers it.
type Scancode uint32

// The scancodes of the keys the plugin names, as SDL_SCANCODE_* numbers them.
const (
	ScancodeA              Scancode = 4
	ScancodeB              Scancode = 5
	ScancodeC              Scancode = 6
	ScancodeD              Scancode = 7
	ScancodeE              Scancode = 8
	ScancodeF              Scancode = 9
	ScancodeG              Scancode = 10
	ScancodeH              Scancode = 11
	ScancodeI              Scancode = 12
	ScancodeJ              Scancode = 13
	ScancodeK              Scancode = 14
	ScancodeL              Scancode = 15
	ScancodeM              Scancode = 16
	ScancodeN              Scancode = 17
	ScancodeO              Scancode = 18
	ScancodeP              Scancode = 19
	ScancodeQ              Scancode = 20
	ScancodeR              Scancode = 21
	ScancodeS              Scancode = 22
	ScancodeT              Scancode = 23
	ScancodeU              Scancode = 24
	ScancodeV              Scancode = 25
	ScancodeW              Scancode = 26
	ScancodeX              Scancode = 27
	ScancodeY              Scancode = 28
	ScancodeZ              Scancode = 29
	Scancode1              Scancode = 30
	Scancode2              Scancode = 31
	Scancode3              Scancode = 32
	Scancode4              Scancode = 33
	Scancode5              Scancode = 34
	Scancode6              Scancode = 35
	Scancode7              Scancode = 36
	Scancode8              Scancode = 37
	Scancode9              Scancode = 38
	Scancode0              Scancode = 39
	ScancodeReturn         Scancode = 40
	ScancodeEscape         Scancode = 41
	ScancodeBackspace      Scancode = 42
	ScancodeTab            Scancode = 43
	ScancodeSpace          Scancode = 44
	ScancodeMinus          Scancode = 45
	ScancodeEquals         Scancode = 46
	ScancodeLeftBracket    Scancode = 47
	ScancodeRightBracket   Scancode = 48
	ScancodeBackslash      Scancode = 49
	ScancodeNonUSHash      Scancode = 50
	ScancodeSemicolon      Scancode = 51
	ScancodeApostrophe     Scancode = 52
	ScancodeGrave          Scancode = 53
	ScancodeComma          Scancode = 54
	ScancodePeriod         Scancode = 55
	ScancodeSlash          Scancode = 56
	ScancodeCapsLock       Scancode = 57
	ScancodeF1             Scancode = 58
	ScancodeF2             Scancode = 59
	ScancodeF3             Scancode = 60
	ScancodeF4             Scancode = 61
	ScancodeF5             Scancode = 62
	ScancodeF6             Scancode = 63
	ScancodeF7             Scancode = 64
	ScancodeF8             Scancode = 65
	ScancodeF9             Scancode = 66
	ScancodeF10            Scancode = 67
	ScancodeF11            Scancode = 68
	ScancodeF12            Scancode = 69
	ScancodePrintScreen    Scancode = 70
	ScancodeScrollLock     Scancode = 71
	ScancodePause          Scancode = 72
	ScancodeInsert         Scancode = 73
	ScancodeHome           Scancode = 74
	ScancodePageUp         Scancode = 75
	ScancodeDelete         Scancode = 76
	ScancodeEnd            Scancode = 77
	ScancodePageDown       Scancode = 78
	ScancodeRight          Scancode = 79
	ScancodeLeft           Scancode = 80
	ScancodeDown           Scancode = 81
	ScancodeUp             Scancode = 82
	ScancodeNumLockClear   Scancode = 83
	ScancodeKPDivide       Scancode = 84
	ScancodeKPMultiply     Scancode = 85
	ScancodeKPMinus        Scancode = 86
	ScancodeKPPlus         Scancode = 87
	ScancodeKPEnter        Scancode = 88
	ScancodeKP1            Scancode = 89
	ScancodeKP2            Scancode = 90
	ScancodeKP3            Scancode = 91
	ScancodeKP4            Scancode = 92
	ScancodeKP5            Scancode = 93
	ScancodeKP6            Scancode = 94
	ScancodeKP7            Scancode = 95
	ScancodeKP8            Scancode = 96
	ScancodeKP9            Scancode = 97
	ScancodeKP0            Scancode = 98
	ScancodeKPPeriod       Scancode = 99
	ScancodeNonUSBackslash Scancode = 100
	ScancodeApplication    Scancode = 101
	ScancodeKPEquals       Scancode = 103
	ScancodeF13            Scancode = 104
	ScancodeF14            Scancode = 105
	ScancodeF15            Scancode = 106
	ScancodeF16            Scancode = 107
	ScancodeF17            Scancode = 108
	ScancodeF18            Scancode = 109
	ScancodeF19            Scancode = 110
	ScancodeF20            Scancode = 111
	ScancodeF21            Scancode = 112
	ScancodeF22            Scancode = 113
	ScancodeF23            Scancode = 114
	ScancodeF24            Scancode = 115
	ScancodeInternational3 Scancode = 137
	ScancodeLCtrl          Scancode = 224
	ScancodeLShift         Scancode = 225
	ScancodeLAlt           Scancode = 226
	ScancodeLGUI           Scancode = 227
	ScancodeRCtrl          Scancode = 228
	ScancodeRShift         Scancode = 229
	ScancodeRAlt           Scancode = 230
	ScancodeRGUI           Scancode = 231
	ScancodeACBack         Scancode = 282
	// ScancodeCount is SDL_SCANCODE_COUNT, one past the last scancode.
	ScancodeCount Scancode = 512
)

// Keycode is SDL_Keycode: the Unicode character a key types, or a scancode
// with KeycodeScancodeMask for a key that types none.
type Keycode uint32

// KeycodeScancodeMask is SDLK_SCANCODE_MASK, set in the keycode of a key that
// types no character.
const KeycodeScancodeMask Keycode = 1 << 30

// Keymod is SDL_Keymod, the modifiers in force.
type Keymod uint16

const (
	// KmodNone is SDL_KMOD_NONE.
	KmodNone Keymod = 0
	// KmodShift is SDL_KMOD_SHIFT, either Shift key held.
	KmodShift Keymod = 0x3
	// KmodCtrl is SDL_KMOD_CTRL, either Control key held.
	KmodCtrl Keymod = 0xC0
	// KmodAlt is SDL_KMOD_ALT, either Alt key held.
	KmodAlt Keymod = 0x300
	// KmodGUI is SDL_KMOD_GUI, either GUI key held: Command, or Windows.
	KmodGUI Keymod = 0xC00
	// KmodNum is SDL_KMOD_NUM, Num Lock on.
	KmodNum Keymod = 0x1000
	// KmodCaps is SDL_KMOD_CAPS, Caps Lock on.
	KmodCaps Keymod = 0x2000
)

// MouseID is SDL_MouseID, which names the mouse an event is of.
type MouseID uint32

const (
	// TouchMouseID is SDL_TOUCH_MOUSEID, the mouse SDL makes up from touch.
	TouchMouseID MouseID = 0xFFFFFFFF
	// PenMouseID is SDL_PEN_MOUSEID, the mouse SDL makes up from a pen.
	PenMouseID MouseID = 0xFFFFFFFE
)

// The mouse's buttons, as SDL_BUTTON_* numbers them.
const (
	// ButtonLeft is SDL_BUTTON_LEFT.
	ButtonLeft = 1
	// ButtonMiddle is SDL_BUTTON_MIDDLE.
	ButtonMiddle = 2
	// ButtonRight is SDL_BUTTON_RIGHT.
	ButtonRight = 3
	// ButtonX1 is SDL_BUTTON_X1, the side button usually meaning back.
	ButtonX1 = 4
	// ButtonX2 is SDL_BUTTON_X2, the side button usually meaning forward.
	ButtonX2 = 5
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

// Keyboard answers e as the SDL_KeyboardEvent an SDL_EVENT_KEY_* is.
func (e *Event) Keyboard() *KeyboardEvent {
	return (*KeyboardEvent)(unsafe.Pointer(e))
}

// KeyboardEvent is SDL_KeyboardEvent.
type KeyboardEvent struct {
	_         structs.HostLayout
	Type      EventType
	Reserved  uint32
	Timestamp uint64
	WindowID  WindowID
	Which     uint32
	Scancode  Scancode
	Key       Keycode
	Mod       Keymod
	Raw       uint16
	Down      bool
	Repeat    bool
}

// TextInput answers e as the SDL_TextInputEvent an SDL_EVENT_TEXT_INPUT is.
func (e *Event) TextInput() *TextInputEvent {
	return (*TextInputEvent)(unsafe.Pointer(e))
}

// TextInputEvent is SDL_TextInputEvent: WindowID the window with the
// keyboard's focus, and Text its UTF-8 text, null-terminated, in SDL's own
// memory, which SDL frees at the next PollEvent.
type TextInputEvent struct {
	_         structs.HostLayout
	Type      EventType
	Reserved  uint32
	Timestamp uint64
	WindowID  WindowID
	Text      *byte
}

// Bytes answers e's text without its null, a view of SDL's memory valid
// until the next PollEvent, which the caller copies what it keeps from, and
// nil for none.
func (e *TextInputEvent) Bytes() []byte {
	if e.Text == nil {
		return nil
	}
	length := 0
	for *(*byte)(unsafe.Add(unsafe.Pointer(e.Text), length)) != 0 {
		length++
	}
	return unsafe.Slice(e.Text, length)
}

// MouseMotion answers e as the SDL_MouseMotionEvent an
// SDL_EVENT_MOUSE_MOTION is.
func (e *Event) MouseMotion() *MouseMotionEvent {
	return (*MouseMotionEvent)(unsafe.Pointer(e))
}

// MouseMotionEvent is SDL_MouseMotionEvent: X and Y in the window's SDL
// window coordinates, and XRel and YRel the motion in them.
type MouseMotionEvent struct {
	_         structs.HostLayout
	Type      EventType
	Reserved  uint32
	Timestamp uint64
	WindowID  WindowID
	Which     MouseID
	State     uint32
	X         float32
	Y         float32
	XRel      float32
	YRel      float32
}

// MouseButton answers e as the SDL_MouseButtonEvent an
// SDL_EVENT_MOUSE_BUTTON_* is.
func (e *Event) MouseButton() *MouseButtonEvent {
	return (*MouseButtonEvent)(unsafe.Pointer(e))
}

// MouseButtonEvent is SDL_MouseButtonEvent: Button one of the Button*
// constants, X and Y in the window's SDL window coordinates.
type MouseButtonEvent struct {
	_         structs.HostLayout
	Type      EventType
	Reserved  uint32
	Timestamp uint64
	WindowID  WindowID
	Which     MouseID
	Button    uint8
	Down      bool
	Clicks    uint8
	Padding   uint8
	X         float32
	Y         float32
}

// MouseWheel answers e as the SDL_MouseWheelEvent an SDL_EVENT_MOUSE_WHEEL
// is.
func (e *Event) MouseWheel() *MouseWheelEvent {
	return (*MouseWheelEvent)(unsafe.Pointer(e))
}

// MouseWheelEvent is SDL_MouseWheelEvent: X positive to the right and Y
// away from the user, as the system reports them, and MouseX and MouseY the
// pointer's position in the window's SDL window coordinates.
type MouseWheelEvent struct {
	_         structs.HostLayout
	Type      EventType
	Reserved  uint32
	Timestamp uint64
	WindowID  WindowID
	Which     MouseID
	X         float32
	Y         float32
	Direction uint32
	MouseX    float32
	MouseY    float32
	IntegerX  int32
	IntegerY  int32
}

// Rect is SDL_Rect, a rectangle in a window's SDL window coordinates.
type Rect struct {
	_    structs.HostLayout
	X, Y int32
	W, H int32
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

// mousePosition is what SDL_GetMouseState writes.
var mousePosition [2]float32

// textInputArea and textInputCursor are what SDL_SetTextInputArea reads and
// SDL_GetTextInputArea writes.
var (
	textInputArea   Rect
	textInputCursor int32
)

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
	sdlHideWindow                 uintptr
	sdlRaiseWindow                uintptr
	sdlSetWindowTitle             uintptr
	sdlSetWindowFullscreen        uintptr
	sdlGetWindowFlags             uintptr
	sdlGetDisplayForWindow        uintptr
	sdlSetWindowSize              uintptr
	sdlGetWindowSize              uintptr
	sdlGetWindowSizeInPixels      uintptr
	sdlGetWindowProperties        uintptr
	sdlGetPointerProperty         uintptr
	sdlGetNumberProperty          uintptr
	sdlMetalCreateView            uintptr
	sdlMetalGetLayer              uintptr
	sdlMetalDestroyView           uintptr
	sdlGetError                   func() string
	sdlGetCurrentVideoDriver      func() string
	sdlGetWindowDisplayScale      func(Window) float32
	sdlGetWindowPixelDensity      func(Window) float32
	sdlGetWindowTitle             func(Window) string
	sdlGetDesktopDisplayMode      func(DisplayID) *DisplayMode
	sdlGetDisplayContentScale     func(DisplayID) float32
	sdlGetKeyFromScancode         uintptr
	sdlGetMouseState              uintptr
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
	sdlWarpMouseInWindow          func(Window, float32, float32)
	sdlStartTextInput             uintptr
	sdlStopTextInput              uintptr
	sdlTextInputActive            uintptr
	sdlSetTextInputArea           uintptr
	sdlGetTextInputArea           uintptr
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
	{name: "SDL_GetKeyFromScancode", address: &sdlGetKeyFromScancode},
	{name: "SDL_GetMouseState", address: &sdlGetMouseState},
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
	{name: "SDL_StartTextInput", address: &sdlStartTextInput},
	{name: "SDL_StopTextInput", address: &sdlStopTextInput},
	{name: "SDL_TextInputActive", address: &sdlTextInputActive},
	{name: "SDL_SetTextInputArea", address: &sdlSetTextInputArea},
	{name: "SDL_GetTextInputArea", address: &sdlGetTextInputArea},
	{name: "SDL_GetError", function: &sdlGetError},
	{name: "SDL_GetCurrentVideoDriver", function: &sdlGetCurrentVideoDriver},
	{name: "SDL_GetWindowDisplayScale", function: &sdlGetWindowDisplayScale},
	{name: "SDL_GetWindowPixelDensity", function: &sdlGetWindowPixelDensity},
	{name: "SDL_GetWindowTitle", function: &sdlGetWindowTitle},
	{name: "SDL_GetDesktopDisplayMode", function: &sdlGetDesktopDisplayMode},
	{name: "SDL_GetDisplayContentScale", function: &sdlGetDisplayContentScale},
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
	words[0], words[1] = uintptr(window), boolWord(fullscreen)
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

// GetKeyFromScancode answers the keycode the current layout gives the key at
// scancode with the modifiers of modstate, as the layout has it, not as a key
// event would carry it: SDL_GetKeyFromScancode with key_event false.
func GetKeyFromScancode(scancode Scancode, modstate Keymod) Keycode {
	words[0], words[1], words[2] = uintptr(scancode), uintptr(modstate), 0
	return Keycode(call(sdlGetKeyFromScancode, 3))
}

// GetMouseState answers the pointer's position in the SDL window
// coordinates of the window with the mouse's focus.
func GetMouseState() (x, y float32) {
	words[0], words[1] = uintptr(unsafe.Pointer(&mousePosition[0])), uintptr(unsafe.Pointer(&mousePosition[1]))
	call(sdlGetMouseState, 2)
	return mousePosition[0], mousePosition[1]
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

// StartTextInput turns window's text input on, so that SDL sends
// EventTextInput for the text typed in it, while it has the keyboard's
// focus and again as it regains it, an input method's commits included, and
// answers whether it did.
func StartTextInput(window Window) bool {
	words[0] = uintptr(window)
	return boolResult(call(sdlStartTextInput, 1))
}

// StopTextInput turns window's text input off, and answers whether it did.
func StopTextInput(window Window) bool {
	words[0] = uintptr(window)
	return boolResult(call(sdlStopTextInput, 1))
}

// TextInputActive answers whether window's text input is on.
func TextInputActive(window Window) bool {
	words[0] = uintptr(window)
	return boolResult(call(sdlTextInputActive, 1))
}

// SetTextInputArea sets where text is typed in window, area in its SDL
// window coordinates and cursor the offset of the text's cursor from area's
// left edge in them, for an input method to place its candidates beside, and
// answers whether it did. The zero area clears it.
func SetTextInputArea(window Window, area Rect, cursor int32) bool {
	textInputArea = area
	words[0], words[1], words[2] = uintptr(window), uintptr(unsafe.Pointer(&textInputArea)), uintptr(cursor)
	return boolResult(call(sdlSetTextInputArea, 3))
}

// GetTextInputArea answers the area and cursor SetTextInputArea last set in
// window, and whether SDL could tell them.
func GetTextInputArea(window Window) (area Rect, cursor int32, ok bool) {
	words[0], words[1], words[2] = uintptr(window), uintptr(unsafe.Pointer(&textInputArea)), uintptr(unsafe.Pointer(&textInputCursor))
	ok = boolResult(call(sdlGetTextInputArea, 3))
	return textInputArea, textInputCursor, ok
}
