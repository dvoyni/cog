//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl

import (
	"bufio"
	"bytes"
	"flag"
	"fmt"
	"go/ast"
	"go/parser"
	"go/token"
	"os"
	"os/exec"
	"path/filepath"
	"reflect"
	"regexp"
	"runtime"
	"slices"
	"strconv"
	"strings"
	"testing"
)

// update rewrites testdata/headers.txt from the headers, through clang.
var update = flag.Bool("update", false, "rewrite testdata/headers.txt from the headers, compiling them with clang")

// tablePath is the table of what the headers compile to: the size, alignment
// and member offsets of every C struct the binding mirrors, and the value of
// every integer constant it declares.
const tablePath = "testdata/headers.txt"

// includes are the headers the binding is written from, which the C
// programs include.
var includes = []string{"SDL_events.h", "SDL_init.h", "SDL_video.h", "SDL_metal.h", "SDL_mouse.h", "SDL_hints.h", "SDL_version.h", "SDL_properties.h", "SDL_error.h"}

// structLayout names a Go struct's C struct and the C member each named
// field mirrors, in order.
type structLayout struct {
	cName   string
	goType  reflect.Type
	members []string
}

// layouts are the structs the binding declares.
var layouts = []structLayout{
	{"SDL_Event", reflect.TypeFor[Event](), []string{"type"}},
	{"SDL_WindowEvent", reflect.TypeFor[WindowEvent](), []string{"type", "reserved", "timestamp", "windowID", "data1", "data2"}},
	{"SDL_KeyboardEvent", reflect.TypeFor[KeyboardEvent](), []string{"type", "reserved", "timestamp", "windowID", "which", "scancode", "key", "mod", "raw", "down", "repeat"}},
	{"SDL_MouseMotionEvent", reflect.TypeFor[MouseMotionEvent](), []string{"type", "reserved", "timestamp", "windowID", "which", "state", "x", "y", "xrel", "yrel"}},
	{"SDL_MouseButtonEvent", reflect.TypeFor[MouseButtonEvent](), []string{"type", "reserved", "timestamp", "windowID", "which", "button", "down", "clicks", "padding", "x", "y"}},
	{"SDL_MouseWheelEvent", reflect.TypeFor[MouseWheelEvent](), []string{"type", "reserved", "timestamp", "windowID", "which", "x", "y", "direction", "mouse_x", "mouse_y", "integer_x", "integer_y"}},
	{"SDL_TextInputEvent", reflect.TypeFor[TextInputEvent](), []string{"type", "reserved", "timestamp", "windowID", "text"}},
	{"SDL_Rect", reflect.TypeFor[Rect](), []string{"x", "y", "w", "h"}},
	{"SDL_DisplayMode", reflect.TypeFor[DisplayMode](), []string{"displayID", "format", "w", "h", "pixel_density", "refresh_rate", "refresh_rate_numerator", "refresh_rate_denominator", "internal"}},
}

// constant is an integer constant the binding declares: its C name, its Go
// name, which TestEveryConstantAndStructIsCompared finds in sdl.go, and its
// value.
type constant struct {
	cName, goName string
	value         uint64
}

var constants = []constant{
	{"SDL_INIT_VIDEO", "InitVideo", uint64(InitVideo)},
	{"SDL_WINDOW_FULLSCREEN", "WindowFullscreen", uint64(WindowFullscreen)},
	{"SDL_WINDOW_HIDDEN", "WindowHidden", uint64(WindowHidden)},
	{"SDL_WINDOW_RESIZABLE", "WindowResizable", uint64(WindowResizable)},
	{"SDL_WINDOW_INPUT_FOCUS", "WindowInputFocus", uint64(WindowInputFocus)},
	{"SDL_WINDOW_HIGH_PIXEL_DENSITY", "WindowHighPixelDensity", uint64(WindowHighPixelDensity)},
	{"SDL_WINDOW_MOUSE_RELATIVE_MODE", "WindowMouseRelativeMode", uint64(WindowMouseRelativeMode)},
	{"SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED", "EventDisplayDesktopModeChanged", uint64(EventDisplayDesktopModeChanged)},
	{"SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED", "EventDisplayCurrentModeChanged", uint64(EventDisplayCurrentModeChanged)},
	{"SDL_EVENT_DISPLAY_CONTENT_SCALE_CHANGED", "EventDisplayContentScaleChanged", uint64(EventDisplayContentScaleChanged)},
	{"SDL_EVENT_WINDOW_RESIZED", "EventWindowResized", uint64(EventWindowResized)},
	{"SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED", "EventWindowPixelSizeChanged", uint64(EventWindowPixelSizeChanged)},
	{"SDL_EVENT_WINDOW_MINIMIZED", "EventWindowMinimized", uint64(EventWindowMinimized)},
	{"SDL_EVENT_WINDOW_MAXIMIZED", "EventWindowMaximized", uint64(EventWindowMaximized)},
	{"SDL_EVENT_WINDOW_RESTORED", "EventWindowRestored", uint64(EventWindowRestored)},
	{"SDL_EVENT_WINDOW_FOCUS_GAINED", "EventWindowFocusGained", uint64(EventWindowFocusGained)},
	{"SDL_EVENT_WINDOW_FOCUS_LOST", "EventWindowFocusLost", uint64(EventWindowFocusLost)},
	{"SDL_EVENT_WINDOW_CLOSE_REQUESTED", "EventWindowCloseRequested", uint64(EventWindowCloseRequested)},
	{"SDL_EVENT_WINDOW_DISPLAY_CHANGED", "EventWindowDisplayChanged", uint64(EventWindowDisplayChanged)},
	{"SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED", "EventWindowDisplayScaleChanged", uint64(EventWindowDisplayScaleChanged)},
	{"SDL_EVENT_WINDOW_MOUSE_ENTER", "EventWindowMouseEnter", uint64(EventWindowMouseEnter)},
	{"SDL_EVENT_WINDOW_MOUSE_LEAVE", "EventWindowMouseLeave", uint64(EventWindowMouseLeave)},
	{"SDL_EVENT_KEY_DOWN", "EventKeyDown", uint64(EventKeyDown)},
	{"SDL_EVENT_KEY_UP", "EventKeyUp", uint64(EventKeyUp)},
	{"SDL_EVENT_TEXT_INPUT", "EventTextInput", uint64(EventTextInput)},
	{"SDL_EVENT_KEYMAP_CHANGED", "EventKeymapChanged", uint64(EventKeymapChanged)},
	{"SDL_EVENT_MOUSE_MOTION", "EventMouseMotion", uint64(EventMouseMotion)},
	{"SDL_EVENT_MOUSE_BUTTON_DOWN", "EventMouseButtonDown", uint64(EventMouseButtonDown)},
	{"SDL_EVENT_MOUSE_BUTTON_UP", "EventMouseButtonUp", uint64(EventMouseButtonUp)},
	{"SDL_EVENT_MOUSE_WHEEL", "EventMouseWheel", uint64(EventMouseWheel)},
	{"SDL_SCANCODE_A", "ScancodeA", uint64(ScancodeA)},
	{"SDL_SCANCODE_B", "ScancodeB", uint64(ScancodeB)},
	{"SDL_SCANCODE_C", "ScancodeC", uint64(ScancodeC)},
	{"SDL_SCANCODE_D", "ScancodeD", uint64(ScancodeD)},
	{"SDL_SCANCODE_E", "ScancodeE", uint64(ScancodeE)},
	{"SDL_SCANCODE_F", "ScancodeF", uint64(ScancodeF)},
	{"SDL_SCANCODE_G", "ScancodeG", uint64(ScancodeG)},
	{"SDL_SCANCODE_H", "ScancodeH", uint64(ScancodeH)},
	{"SDL_SCANCODE_I", "ScancodeI", uint64(ScancodeI)},
	{"SDL_SCANCODE_J", "ScancodeJ", uint64(ScancodeJ)},
	{"SDL_SCANCODE_K", "ScancodeK", uint64(ScancodeK)},
	{"SDL_SCANCODE_L", "ScancodeL", uint64(ScancodeL)},
	{"SDL_SCANCODE_M", "ScancodeM", uint64(ScancodeM)},
	{"SDL_SCANCODE_N", "ScancodeN", uint64(ScancodeN)},
	{"SDL_SCANCODE_O", "ScancodeO", uint64(ScancodeO)},
	{"SDL_SCANCODE_P", "ScancodeP", uint64(ScancodeP)},
	{"SDL_SCANCODE_Q", "ScancodeQ", uint64(ScancodeQ)},
	{"SDL_SCANCODE_R", "ScancodeR", uint64(ScancodeR)},
	{"SDL_SCANCODE_S", "ScancodeS", uint64(ScancodeS)},
	{"SDL_SCANCODE_T", "ScancodeT", uint64(ScancodeT)},
	{"SDL_SCANCODE_U", "ScancodeU", uint64(ScancodeU)},
	{"SDL_SCANCODE_V", "ScancodeV", uint64(ScancodeV)},
	{"SDL_SCANCODE_W", "ScancodeW", uint64(ScancodeW)},
	{"SDL_SCANCODE_X", "ScancodeX", uint64(ScancodeX)},
	{"SDL_SCANCODE_Y", "ScancodeY", uint64(ScancodeY)},
	{"SDL_SCANCODE_Z", "ScancodeZ", uint64(ScancodeZ)},
	{"SDL_SCANCODE_1", "Scancode1", uint64(Scancode1)},
	{"SDL_SCANCODE_2", "Scancode2", uint64(Scancode2)},
	{"SDL_SCANCODE_3", "Scancode3", uint64(Scancode3)},
	{"SDL_SCANCODE_4", "Scancode4", uint64(Scancode4)},
	{"SDL_SCANCODE_5", "Scancode5", uint64(Scancode5)},
	{"SDL_SCANCODE_6", "Scancode6", uint64(Scancode6)},
	{"SDL_SCANCODE_7", "Scancode7", uint64(Scancode7)},
	{"SDL_SCANCODE_8", "Scancode8", uint64(Scancode8)},
	{"SDL_SCANCODE_9", "Scancode9", uint64(Scancode9)},
	{"SDL_SCANCODE_0", "Scancode0", uint64(Scancode0)},
	{"SDL_SCANCODE_RETURN", "ScancodeReturn", uint64(ScancodeReturn)},
	{"SDL_SCANCODE_ESCAPE", "ScancodeEscape", uint64(ScancodeEscape)},
	{"SDL_SCANCODE_BACKSPACE", "ScancodeBackspace", uint64(ScancodeBackspace)},
	{"SDL_SCANCODE_TAB", "ScancodeTab", uint64(ScancodeTab)},
	{"SDL_SCANCODE_SPACE", "ScancodeSpace", uint64(ScancodeSpace)},
	{"SDL_SCANCODE_MINUS", "ScancodeMinus", uint64(ScancodeMinus)},
	{"SDL_SCANCODE_EQUALS", "ScancodeEquals", uint64(ScancodeEquals)},
	{"SDL_SCANCODE_LEFTBRACKET", "ScancodeLeftBracket", uint64(ScancodeLeftBracket)},
	{"SDL_SCANCODE_RIGHTBRACKET", "ScancodeRightBracket", uint64(ScancodeRightBracket)},
	{"SDL_SCANCODE_BACKSLASH", "ScancodeBackslash", uint64(ScancodeBackslash)},
	{"SDL_SCANCODE_NONUSHASH", "ScancodeNonUSHash", uint64(ScancodeNonUSHash)},
	{"SDL_SCANCODE_SEMICOLON", "ScancodeSemicolon", uint64(ScancodeSemicolon)},
	{"SDL_SCANCODE_APOSTROPHE", "ScancodeApostrophe", uint64(ScancodeApostrophe)},
	{"SDL_SCANCODE_GRAVE", "ScancodeGrave", uint64(ScancodeGrave)},
	{"SDL_SCANCODE_COMMA", "ScancodeComma", uint64(ScancodeComma)},
	{"SDL_SCANCODE_PERIOD", "ScancodePeriod", uint64(ScancodePeriod)},
	{"SDL_SCANCODE_SLASH", "ScancodeSlash", uint64(ScancodeSlash)},
	{"SDL_SCANCODE_CAPSLOCK", "ScancodeCapsLock", uint64(ScancodeCapsLock)},
	{"SDL_SCANCODE_F1", "ScancodeF1", uint64(ScancodeF1)},
	{"SDL_SCANCODE_F2", "ScancodeF2", uint64(ScancodeF2)},
	{"SDL_SCANCODE_F3", "ScancodeF3", uint64(ScancodeF3)},
	{"SDL_SCANCODE_F4", "ScancodeF4", uint64(ScancodeF4)},
	{"SDL_SCANCODE_F5", "ScancodeF5", uint64(ScancodeF5)},
	{"SDL_SCANCODE_F6", "ScancodeF6", uint64(ScancodeF6)},
	{"SDL_SCANCODE_F7", "ScancodeF7", uint64(ScancodeF7)},
	{"SDL_SCANCODE_F8", "ScancodeF8", uint64(ScancodeF8)},
	{"SDL_SCANCODE_F9", "ScancodeF9", uint64(ScancodeF9)},
	{"SDL_SCANCODE_F10", "ScancodeF10", uint64(ScancodeF10)},
	{"SDL_SCANCODE_F11", "ScancodeF11", uint64(ScancodeF11)},
	{"SDL_SCANCODE_F12", "ScancodeF12", uint64(ScancodeF12)},
	{"SDL_SCANCODE_PRINTSCREEN", "ScancodePrintScreen", uint64(ScancodePrintScreen)},
	{"SDL_SCANCODE_SCROLLLOCK", "ScancodeScrollLock", uint64(ScancodeScrollLock)},
	{"SDL_SCANCODE_PAUSE", "ScancodePause", uint64(ScancodePause)},
	{"SDL_SCANCODE_INSERT", "ScancodeInsert", uint64(ScancodeInsert)},
	{"SDL_SCANCODE_HOME", "ScancodeHome", uint64(ScancodeHome)},
	{"SDL_SCANCODE_PAGEUP", "ScancodePageUp", uint64(ScancodePageUp)},
	{"SDL_SCANCODE_DELETE", "ScancodeDelete", uint64(ScancodeDelete)},
	{"SDL_SCANCODE_END", "ScancodeEnd", uint64(ScancodeEnd)},
	{"SDL_SCANCODE_PAGEDOWN", "ScancodePageDown", uint64(ScancodePageDown)},
	{"SDL_SCANCODE_RIGHT", "ScancodeRight", uint64(ScancodeRight)},
	{"SDL_SCANCODE_LEFT", "ScancodeLeft", uint64(ScancodeLeft)},
	{"SDL_SCANCODE_DOWN", "ScancodeDown", uint64(ScancodeDown)},
	{"SDL_SCANCODE_UP", "ScancodeUp", uint64(ScancodeUp)},
	{"SDL_SCANCODE_NUMLOCKCLEAR", "ScancodeNumLockClear", uint64(ScancodeNumLockClear)},
	{"SDL_SCANCODE_KP_DIVIDE", "ScancodeKPDivide", uint64(ScancodeKPDivide)},
	{"SDL_SCANCODE_KP_MULTIPLY", "ScancodeKPMultiply", uint64(ScancodeKPMultiply)},
	{"SDL_SCANCODE_KP_MINUS", "ScancodeKPMinus", uint64(ScancodeKPMinus)},
	{"SDL_SCANCODE_KP_PLUS", "ScancodeKPPlus", uint64(ScancodeKPPlus)},
	{"SDL_SCANCODE_KP_ENTER", "ScancodeKPEnter", uint64(ScancodeKPEnter)},
	{"SDL_SCANCODE_KP_1", "ScancodeKP1", uint64(ScancodeKP1)},
	{"SDL_SCANCODE_KP_2", "ScancodeKP2", uint64(ScancodeKP2)},
	{"SDL_SCANCODE_KP_3", "ScancodeKP3", uint64(ScancodeKP3)},
	{"SDL_SCANCODE_KP_4", "ScancodeKP4", uint64(ScancodeKP4)},
	{"SDL_SCANCODE_KP_5", "ScancodeKP5", uint64(ScancodeKP5)},
	{"SDL_SCANCODE_KP_6", "ScancodeKP6", uint64(ScancodeKP6)},
	{"SDL_SCANCODE_KP_7", "ScancodeKP7", uint64(ScancodeKP7)},
	{"SDL_SCANCODE_KP_8", "ScancodeKP8", uint64(ScancodeKP8)},
	{"SDL_SCANCODE_KP_9", "ScancodeKP9", uint64(ScancodeKP9)},
	{"SDL_SCANCODE_KP_0", "ScancodeKP0", uint64(ScancodeKP0)},
	{"SDL_SCANCODE_KP_PERIOD", "ScancodeKPPeriod", uint64(ScancodeKPPeriod)},
	{"SDL_SCANCODE_NONUSBACKSLASH", "ScancodeNonUSBackslash", uint64(ScancodeNonUSBackslash)},
	{"SDL_SCANCODE_APPLICATION", "ScancodeApplication", uint64(ScancodeApplication)},
	{"SDL_SCANCODE_KP_EQUALS", "ScancodeKPEquals", uint64(ScancodeKPEquals)},
	{"SDL_SCANCODE_F13", "ScancodeF13", uint64(ScancodeF13)},
	{"SDL_SCANCODE_F14", "ScancodeF14", uint64(ScancodeF14)},
	{"SDL_SCANCODE_F15", "ScancodeF15", uint64(ScancodeF15)},
	{"SDL_SCANCODE_F16", "ScancodeF16", uint64(ScancodeF16)},
	{"SDL_SCANCODE_F17", "ScancodeF17", uint64(ScancodeF17)},
	{"SDL_SCANCODE_F18", "ScancodeF18", uint64(ScancodeF18)},
	{"SDL_SCANCODE_F19", "ScancodeF19", uint64(ScancodeF19)},
	{"SDL_SCANCODE_F20", "ScancodeF20", uint64(ScancodeF20)},
	{"SDL_SCANCODE_F21", "ScancodeF21", uint64(ScancodeF21)},
	{"SDL_SCANCODE_F22", "ScancodeF22", uint64(ScancodeF22)},
	{"SDL_SCANCODE_F23", "ScancodeF23", uint64(ScancodeF23)},
	{"SDL_SCANCODE_F24", "ScancodeF24", uint64(ScancodeF24)},
	{"SDL_SCANCODE_INTERNATIONAL3", "ScancodeInternational3", uint64(ScancodeInternational3)},
	{"SDL_SCANCODE_LCTRL", "ScancodeLCtrl", uint64(ScancodeLCtrl)},
	{"SDL_SCANCODE_LSHIFT", "ScancodeLShift", uint64(ScancodeLShift)},
	{"SDL_SCANCODE_LALT", "ScancodeLAlt", uint64(ScancodeLAlt)},
	{"SDL_SCANCODE_LGUI", "ScancodeLGUI", uint64(ScancodeLGUI)},
	{"SDL_SCANCODE_RCTRL", "ScancodeRCtrl", uint64(ScancodeRCtrl)},
	{"SDL_SCANCODE_RSHIFT", "ScancodeRShift", uint64(ScancodeRShift)},
	{"SDL_SCANCODE_RALT", "ScancodeRAlt", uint64(ScancodeRAlt)},
	{"SDL_SCANCODE_RGUI", "ScancodeRGUI", uint64(ScancodeRGUI)},
	{"SDL_SCANCODE_AC_BACK", "ScancodeACBack", uint64(ScancodeACBack)},
	{"SDL_SCANCODE_COUNT", "ScancodeCount", uint64(ScancodeCount)},
	{"SDLK_SCANCODE_MASK", "KeycodeScancodeMask", uint64(KeycodeScancodeMask)},
	{"SDL_KMOD_NONE", "KmodNone", uint64(KmodNone)},
	{"SDL_KMOD_SHIFT", "KmodShift", uint64(KmodShift)},
	{"SDL_KMOD_CTRL", "KmodCtrl", uint64(KmodCtrl)},
	{"SDL_KMOD_ALT", "KmodAlt", uint64(KmodAlt)},
	{"SDL_KMOD_GUI", "KmodGUI", uint64(KmodGUI)},
	{"SDL_KMOD_NUM", "KmodNum", uint64(KmodNum)},
	{"SDL_KMOD_CAPS", "KmodCaps", uint64(KmodCaps)},
	{"SDL_TOUCH_MOUSEID", "TouchMouseID", uint64(TouchMouseID)},
	{"SDL_PEN_MOUSEID", "PenMouseID", uint64(PenMouseID)},
	{"SDL_BUTTON_LEFT", "ButtonLeft", ButtonLeft},
	{"SDL_BUTTON_MIDDLE", "ButtonMiddle", ButtonMiddle},
	{"SDL_BUTTON_RIGHT", "ButtonRight", ButtonRight},
	{"SDL_BUTTON_X1", "ButtonX1", ButtonX1},
	{"SDL_BUTTON_X2", "ButtonX2", ButtonX2},
	{"SDL_SYSTEM_CURSOR_TEXT", "SystemCursorText", uint64(SystemCursorText)},
	{"SDL_SYSTEM_CURSOR_WAIT", "SystemCursorWait", uint64(SystemCursorWait)},
	{"SDL_SYSTEM_CURSOR_CROSSHAIR", "SystemCursorCrosshair", uint64(SystemCursorCrosshair)},
	{"SDL_SYSTEM_CURSOR_NWSE_RESIZE", "SystemCursorNWSEResize", uint64(SystemCursorNWSEResize)},
	{"SDL_SYSTEM_CURSOR_NESW_RESIZE", "SystemCursorNESWResize", uint64(SystemCursorNESWResize)},
	{"SDL_SYSTEM_CURSOR_EW_RESIZE", "SystemCursorEWResize", uint64(SystemCursorEWResize)},
	{"SDL_SYSTEM_CURSOR_NS_RESIZE", "SystemCursorNSResize", uint64(SystemCursorNSResize)},
	{"SDL_SYSTEM_CURSOR_MOVE", "SystemCursorMove", uint64(SystemCursorMove)},
	{"SDL_SYSTEM_CURSOR_NOT_ALLOWED", "SystemCursorNotAllowed", uint64(SystemCursorNotAllowed)},
	{"SDL_SYSTEM_CURSOR_POINTER", "SystemCursorPointer", uint64(SystemCursorPointer)},
	{"SDL_HINT_OVERRIDE", "HintOverride", uint64(HintOverride)},
	{"SDL_VERSION", "Version", Version},
}

// stringConstant is a property name or a hint the binding declares, its C
// name, its Go name and its value.
type stringConstant struct {
	cName, goName, value string
}

var stringConstants = []stringConstant{
	{"SDL_PROP_WINDOW_WIN32_INSTANCE_POINTER", "PropWindowWin32InstancePointer", PropWindowWin32InstancePointer},
	{"SDL_PROP_WINDOW_WIN32_HWND_POINTER", "PropWindowWin32HWNDPointer", PropWindowWin32HWNDPointer},
	{"SDL_PROP_WINDOW_X11_DISPLAY_POINTER", "PropWindowX11DisplayPointer", PropWindowX11DisplayPointer},
	{"SDL_PROP_WINDOW_X11_WINDOW_NUMBER", "PropWindowX11WindowNumber", PropWindowX11WindowNumber},
	{"SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER", "PropWindowWaylandDisplayPointer", PropWindowWaylandDisplayPointer},
	{"SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER", "PropWindowWaylandSurfacePointer", PropWindowWaylandSurfacePointer},
	{"SDL_HINT_NO_SIGNAL_HANDLERS", "HintNoSignalHandlers", HintNoSignalHandlers},
	{"SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE", "HintQuitOnLastWindowClose", HintQuitOnLastWindowClose},
	{"SDL_HINT_VIDEO_DRIVER", "HintVideoDriver", HintVideoDriver},
}

// table is testdata/headers.txt, read.
type table struct {
	// sizes and aligns are each struct's, and offsets each member's, by
	// "struct.member".
	sizes, aligns, offsets map[string]uint64
	constants              map[string]uint64
}

func readTable(t *testing.T) table {
	t.Helper()
	source, err := os.ReadFile(tablePath)
	if err != nil {
		t.Fatal(err)
	}
	tb := table{sizes: map[string]uint64{}, aligns: map[string]uint64{}, offsets: map[string]uint64{}, constants: map[string]uint64{}}
	for line := range strings.Lines(string(source)) {
		fields := strings.Fields(line)
		if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
			continue
		}
		number := func(i int) uint64 {
			n, err := strconv.ParseUint(fields[i], 10, 64)
			if err != nil {
				t.Fatalf("%s: %q: %v", tablePath, line, err)
			}
			return n
		}
		switch {
		case fields[0] == "struct" && len(fields) == 4:
			tb.sizes[fields[1]], tb.aligns[fields[1]] = number(2), number(3)
		case fields[0] == "member" && len(fields) == 4:
			tb.offsets[fields[1]+"."+fields[2]] = number(3)
		case fields[0] == "const" && len(fields) == 3:
			tb.constants[fields[1]] = number(2)
		default:
			t.Fatalf("%s: the line %q is none the table holds", tablePath, line)
		}
	}
	return tb
}

// goFields answers the fields of a struct but its blank ones.
func goFields(typ reflect.Type) []reflect.StructField {
	var fields []reflect.StructField
	for field := range typ.Fields() {
		if field.Name != "_" {
			fields = append(fields, field)
		}
	}
	return fields
}

func TestStructLayoutsMatchTheHeaders(t *testing.T) {
	tb := readTable(t)
	for _, s := range layouts {
		size, found := tb.sizes[s.cName]
		if !found {
			t.Errorf("%s: the table holds no such struct", s.cName)
			continue
		}
		if uint64(s.goType.Size()) != size || uint64(s.goType.Align()) != tb.aligns[s.cName] {
			t.Errorf("%s: %s is %d bytes aligned to %d, the C struct %d aligned to %d", s.cName, s.goType, s.goType.Size(), s.goType.Align(), size, tb.aligns[s.cName])
		}
		fields := goFields(s.goType)
		if len(fields) != len(s.members) {
			t.Errorf("%s: %s has %d fields for %d C members", s.cName, s.goType, len(fields), len(s.members))
			continue
		}
		for i, field := range fields {
			key := s.cName + "." + s.members[i]
			offset, found := tb.offsets[key]
			switch {
			case !found:
				t.Errorf("%s: the table holds no such member", key)
			case uint64(field.Offset) != offset:
				t.Errorf("%s: %s.%s is at %d, the C member at %d", key, s.goType, field.Name, field.Offset, offset)
			}
		}
	}
}

func TestConstantsMatchTheHeaders(t *testing.T) {
	tb := readTable(t)
	for _, c := range constants {
		value, found := tb.constants[c.cName]
		switch {
		case !found:
			t.Errorf("%s: the table holds no such constant", c.cName)
		case c.value != value:
			t.Errorf("%s: the binding's is %#x, the header's %#x", c.cName, c.value, value)
		}
	}
}

// stringDefine matches a header's definition of a string constant.
var stringDefine = regexp.MustCompile(`(?m)^#define\s+(SDL_\w+)\s+"([^"]*)"`)

func TestStringConstantsMatchTheHeaders(t *testing.T) {
	defined := map[string]string{}
	for _, name := range includes {
		contents, err := os.ReadFile(filepath.Join("headers", "SDL3", name))
		if err != nil {
			t.Fatal(err)
		}
		for _, match := range stringDefine.FindAllStringSubmatch(string(contents), -1) {
			defined[match[1]] = match[2]
		}
	}
	for _, c := range stringConstants {
		value, found := defined[c.cName]
		switch {
		case !found:
			t.Errorf("%s: the headers define no such string", c.cName)
		case c.value != value:
			t.Errorf("%s: the binding's is %q, the header's %q", c.cName, c.value, value)
		}
	}
}

// TestEveryConstantAndStructIsCompared checks that every constant and struct
// sdl.go declares is in constants, stringConstants or layouts.
func TestEveryConstantAndStructIsCompared(t *testing.T) {
	compared := map[string]bool{}
	for _, c := range constants {
		compared[c.goName] = true
	}
	for _, c := range stringConstants {
		compared[c.goName] = true
	}
	for _, s := range layouts {
		compared[s.goType.Name()] = true
	}
	parsed, err := parser.ParseFile(token.NewFileSet(), "sdl.go", nil, 0)
	if err != nil {
		t.Fatal(err)
	}
	for _, declaration := range parsed.Decls {
		general, isGeneral := declaration.(*ast.GenDecl)
		if !isGeneral {
			continue
		}
		for _, spec := range general.Specs {
			switch spec := spec.(type) {
			case *ast.ValueSpec:
				for _, name := range spec.Names {
					if general.Tok == token.CONST && !compared[name.Name] {
						t.Errorf("sdl.go: the constant %s is compared with no header", name.Name)
					}
				}
			case *ast.TypeSpec:
				if _, isStruct := spec.Type.(*ast.StructType); isStruct && !compared[spec.Name.Name] {
					t.Errorf("sdl.go: the struct %s is compared with no header", spec.Name.Name)
				}
			}
		}
	}
}

// targets are the targets the binding builds for, as clang names them.
var targets = []string{
	"x86_64-pc-windows-msvc", "aarch64-pc-windows-msvc",
	"x86_64-unknown-linux-gnu", "aarch64-unknown-linux-gnu",
	"x86_64-apple-macos11", "arm64-apple-macos11",
}

// stubs stand in for the system headers SDL's headers include beyond the
// ones every clang has of its own, each empty or defining what SDL reads of
// it from clang's predefined macros, so the headers compile for every target
// with clang alone, alike on any host: endian.h gives Linux its byte order,
// AvailabilityMacros.h macOS its deployment target and TargetConditionals.h
// says macOS, not iOS. winapifamily.h is left out, which SDL takes for
// desktop Windows.
var stubs = map[string]string{
	"string.h":   "#include <stddef.h>\n",
	"wchar.h":    "#include <stddef.h>\n",
	"inttypes.h": "#include <stdint.h>\n",
	"malloc.h":   "",
	"process.h":  "",
	"endian.h": "#define __LITTLE_ENDIAN __ORDER_LITTLE_ENDIAN__\n" +
		"#define __BIG_ENDIAN __ORDER_BIG_ENDIAN__\n" +
		"#define __BYTE_ORDER __BYTE_ORDER__\n",
	"AvailabilityMacros.h": "#define MAC_OS_X_VERSION_MIN_REQUIRED __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__\n",
	"TargetConditionals.h": "#define TARGET_OS_MAC 1\n#define TARGET_OS_OSX 1\n#define TARGET_OS_IPHONE 0\n",
}

// TestTheTableIsWhatTheHeadersCompileTo checks, through static assertions
// clang compiles freestanding, from stubs and none of the host's system
// headers, that every target the binding builds for lays the headers out as
// the table says, and that the table holds what the binding declares and
// nothing else. With -update it first rewrites the table from a program
// compiled and run on this machine, which needs a C library beside clang. It
// skips where there is no clang.
func TestTheTableIsWhatTheHeadersCompileTo(t *testing.T) {
	clang, err := exec.LookPath("clang")
	if err != nil {
		t.Skip("no clang to compile the headers with")
	}
	headers, err := filepath.Abs("headers")
	if err != nil {
		t.Fatal(err)
	}
	directory := t.TempDir()
	if *update {
		writeTable(t, clang, headers, directory)
	}
	committed, err := os.ReadFile(tablePath)
	if err != nil {
		t.Fatal(err)
	}
	if want := tableKeys(); !slices.Equal(tableLines(committed), want) {
		t.Errorf("%s does not name what the binding declares, %d lines: run go test -run TestTheTableIsWhatTheHeadersCompileTo -update", tablePath, len(want))
	}
	stubDirectory := filepath.Join(directory, "stubs")
	if err := os.Mkdir(stubDirectory, 0o755); err != nil {
		t.Fatal(err)
	}
	for name, contents := range stubs {
		if err := os.WriteFile(filepath.Join(stubDirectory, name), []byte(contents), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	assertions := filepath.Join(directory, "assertions.c")
	if err := os.WriteFile(assertions, assertionProgram(t, committed), 0o644); err != nil {
		t.Fatal(err)
	}
	for _, target := range targets {
		// -nostdlibinc keeps out the host's system headers, an SDK or a C
		// library, leaving clang's own; SDL_DISABLE_ANALYZE_MACROS keeps out
		// the annotations of MSVC's sal.h.
		command := exec.Command(clang, "-std=c11", "-target", target, "-ffreestanding", "-nostdlibinc", "-fsyntax-only", "-DSDL_DISABLE_ANALYZE_MACROS", "-I", stubDirectory, "-I", headers, assertions)
		if output, err := command.CombinedOutput(); err != nil {
			t.Errorf("%s lays the headers out otherwise than %s says: %v\n%s", target, tablePath, err, output)
		}
	}
}

// writeTable compiles and runs tableProgram on this machine, in directory,
// and writes what it prints to the table.
func writeTable(t *testing.T, clang, headers, directory string) {
	t.Helper()
	program := filepath.Join(directory, "table.c")
	if err := os.WriteFile(program, tableProgram(), 0o644); err != nil {
		t.Fatal(err)
	}
	executable := filepath.Join(directory, "table")
	if runtime.GOOS == "windows" {
		executable += ".exe"
	}
	if output, err := exec.Command(clang, "-std=c11", "-I", headers, "-o", executable, program).CombinedOutput(); err != nil {
		t.Fatalf("clang: %v\n%s", err, output)
	}
	computed, err := exec.Command(executable).Output()
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(tablePath, append([]byte(tableHeader), computed...), 0o644); err != nil {
		t.Fatal(err)
	}
}

// tableKeys answers what each line of the table names, in the order
// tableProgram prints them: "struct name", "member struct name" and "const
// name".
func tableKeys() []string {
	var keys []string
	for _, s := range layouts {
		keys = append(keys, "struct "+s.cName)
		for _, m := range s.members {
			keys = append(keys, "member "+s.cName+" "+m)
		}
	}
	for _, c := range constants {
		keys = append(keys, "const "+c.cName)
	}
	return keys
}

// tableLines answers what each line of table names, as tableKeys does.
func tableLines(table []byte) []string {
	var keys []string
	for line := range strings.Lines(string(table)) {
		fields := strings.Fields(line)
		if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
			continue
		}
		if fields[0] == "member" {
			keys = append(keys, strings.Join(fields[:3], " "))
		} else {
			keys = append(keys, strings.Join(fields[:2], " "))
		}
	}
	return keys
}

// tableHeader opens testdata/headers.txt.
const tableHeader = `# What headers/SDL3 compiles to, for every struct and integer constant the
# binding mirrors: "struct name size alignment", "member struct name offset"
# and "const name value". Every target the binding builds for compiles them
# alike. Written by
# go test -run TestTheTableIsWhatTheHeadersCompileTo -update, with clang.
`

// includeLines answers the C lines including the headers.
func includeLines() string {
	var w strings.Builder
	for _, name := range includes {
		fmt.Fprintf(&w, "#include \"SDL3/%s\"\n", name)
	}
	return w.String()
}

// tableProgram is a C program that prints the table.
func tableProgram() []byte {
	var w bytes.Buffer
	w.WriteString("#include <stdio.h>\n#include <stddef.h>\n" + includeLines() + "\nint main(void) {\n")
	for _, s := range layouts {
		fmt.Fprintf(&w, "\tprintf(\"struct %s %%zu %%zu\\n\", sizeof(%s), _Alignof(%s));\n", s.cName, s.cName, s.cName)
		for _, m := range s.members {
			fmt.Fprintf(&w, "\tprintf(\"member %s %s %%zu\\n\", offsetof(%s, %s));\n", s.cName, m, s.cName, m)
		}
	}
	for _, c := range constants {
		fmt.Fprintf(&w, "\tprintf(\"const %s %%llu\\n\", (unsigned long long)(%s));\n", c.cName, c.cName)
	}
	w.WriteString("\treturn 0;\n}\n")
	return w.Bytes()
}

// assertionProgram is a C file that compiles only for a target that lays the
// headers out as table says.
func assertionProgram(t *testing.T, table []byte) []byte {
	t.Helper()
	var w bytes.Buffer
	w.WriteString("#include <stddef.h>\n" + includeLines() + "\n")
	lines := bufio.NewScanner(bytes.NewReader(table))
	for lines.Scan() {
		fields := strings.Fields(lines.Text())
		if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
			continue
		}
		switch fields[0] {
		case "struct":
			fmt.Fprintf(&w, "_Static_assert(sizeof(%s) == %s && _Alignof(%s) == %s, \"%s\");\n", fields[1], fields[2], fields[1], fields[3], fields[1])
		case "member":
			fmt.Fprintf(&w, "_Static_assert(offsetof(%s, %s) == %s, \"%s.%s\");\n", fields[1], fields[2], fields[3], fields[1], fields[2])
		case "const":
			fmt.Fprintf(&w, "_Static_assert((unsigned long long)(%s) == %sULL, \"%s\");\n", fields[1], fields[2], fields[1])
		default:
			t.Fatalf("the table's line %q is none it holds", lines.Text())
		}
	}
	return w.Bytes()
}
