//go:build amd64 || arm64

package win32

import (
	"syscall"
	"unicode/utf16"
	"unsafe"

	"golang.org/x/sys/windows"
)

// The messages of the keyboard and its layout, and the system command of a
// window's menu taken from the keyboard, as Win32 gives them.
const (
	// MessageKeyDown is WM_KEYDOWN, sent as a key goes down or repeats, its
	// wParam the key's virtual key and its lParam its scancode and flags.
	MessageKeyDown = 0x0100
	// MessageKeyUp is WM_KEYUP, sent as a key goes up.
	MessageKeyUp = 0x0101
	// MessageSystemKeyDown is WM_SYSKEYDOWN, MessageKeyDown of F10, of Alt
	// and of a key while Alt is held.
	MessageSystemKeyDown = 0x0104
	// MessageSystemKeyUp is WM_SYSKEYUP, MessageKeyUp of the keys
	// MessageSystemKeyDown is sent for.
	MessageSystemKeyUp = 0x0105
	// MessageInputLanguageChange is WM_INPUTLANGCHANGE, sent to the window
	// with the focus as its thread's keyboard layout changes.
	MessageInputLanguageChange = 0x0051
	// SystemCommandKeyMenu is SC_KEYMENU, the command
	// DefaultWindowProcedure makes of Alt or F10 released alone and of Alt
	// with a key, which opens the window's menu and waits for the keyboard.
	SystemCommandKeyMenu = 0xF100
)

// The virtual keys the package and its callers read, as Win32 gives them:
// Shift, Control and Alt either side, and each side's, the Windows keys,
// Caps Lock, Num Lock, Pause and Space, and VK_PROCESSKEY, the wParam of a
// key going down that the input method takes.
const (
	VirtualKeyShift        = 0x10
	VirtualKeyControl      = 0x11
	VirtualKeyAlt          = 0x12
	VirtualKeyPause        = 0x13
	VirtualKeyCapsLock     = 0x14
	VirtualKeyLeftWindows  = 0x5B
	VirtualKeyRightWindows = 0x5C
	VirtualKeyNumLock      = 0x90
	VirtualKeyLeftShift    = 0xA0
	VirtualKeyRightShift   = 0xA1
	VirtualKeyLeftControl  = 0xA2
	VirtualKeyRightControl = 0xA3
	VirtualKeyLeftAlt      = 0xA4
	VirtualKeyRightAlt     = 0xA5
	VirtualKeyProcessKey   = 0xE5
	virtualKeySpace        = 0x20
)

// MapVirtualKeyExW's translations, from a scancode to a virtual key telling
// left and right apart and back, ToUnicodeEx's flag leaving the keyboard's
// state as it is, which Windows 10 1607 has, and LoadKeyboardLayoutW's flag
// keeping the layout loaded from the shell, as Win32 gives them.
const (
	scancodeToVirtualKey = 3
	virtualKeyToScancode = 4
	keepKeyboardState    = 4
	noTellShell          = 0x80
)

var (
	activateKeyboardLayout = newProcedure(user32, "ActivateKeyboardLayout")
	getKeyboardLayout      = newProcedure(user32, "GetKeyboardLayout")
	getKeyboardLayoutList  = newProcedure(user32, "GetKeyboardLayoutList")
	getKeyboardState       = newProcedure(user32, "GetKeyboardState")
	getKeyState            = newProcedure(user32, "GetKeyState")
	loadKeyboardLayout     = newProcedure(user32, "LoadKeyboardLayoutW")
	mapVirtualKey          = newProcedure(user32, "MapVirtualKeyExW")
	sendMessage            = newProcedure(user32, "SendMessageW")
	setKeyboardState       = newProcedure(user32, "SetKeyboardState")
	toUnicode              = newProcedure(user32, "ToUnicodeEx")
	unloadKeyboardLayout   = newProcedure(user32, "UnloadKeyboardLayout")
)

// KeyboardState is the state of every virtual key, as GetKeyboardState
// writes it, indexed by the virtual key.
type KeyboardState [256]byte

// Down answers whether key is down in s.
func (s *KeyboardState) Down(key int) bool { return s[key]&0x80 != 0 }

// Toggled answers whether key, a lock key, is on in s.
func (s *KeyboardState) Toggled(key int) bool { return s[key]&1 != 0 }

// SetDown sets key down in s.
func (s *KeyboardState) SetDown(key int) { s[key] |= 0x80 }

// SetToggled turns key, a lock key, on in s.
func (s *KeyboardState) SetToggled(key int) { s[key] |= 1 }

// The keyboard's state Windows writes and the one it reads, the state of no
// key down that labels are read in, and the characters a label is written
// into, kept here since Windows reaches them through pointers.
var (
	keyboardRead    KeyboardState
	keyboardWritten KeyboardState
	noKeyDown       KeyboardState
	labelCharacters [8]uint16
)

// ReadKeyboard answers the calling thread's keyboard state as of the message
// it is handling, which the package keeps and the next call overwrites.
func ReadKeyboard() *KeyboardState {
	_, _, _ = syscall.SyscallN(getKeyboardState.address, uintptr(unsafe.Pointer(&keyboardRead)))
	return &keyboardRead
}

// SetKeyboard sets the calling thread's keyboard state to state, which
// ReadKeyboard and IsKeyDown answer until the thread takes a key from its
// queue.
func SetKeyboard(state *KeyboardState) {
	keyboardWritten = *state
	_, _, _ = syscall.SyscallN(setKeyboardState.address, uintptr(unsafe.Pointer(&keyboardWritten)))
}

// IsKeyDown answers whether key is down in the calling thread's keyboard
// state as of the message it handled last.
func IsKeyDown(key int) bool {
	state, _, _ := syscall.SyscallN(getKeyState.address, uintptr(key))
	return state&0x8000 != 0
}

// Layout is a keyboard layout's handle, its HKL.
type Layout uintptr

// KeyboardLayout answers the calling thread's keyboard layout.
func KeyboardLayout() Layout {
	layout, _, _ := syscall.SyscallN(getKeyboardLayout.address, 0)
	return Layout(layout)
}

// VirtualKey answers the virtual key of scancode in layout, left and right
// told apart, an extended key's scancode prefixed 0xE0, or 0 for none.
func VirtualKey(scancode uint32, layout Layout) uint32 {
	key, _, _ := syscall.SyscallN(mapVirtualKey.address, uintptr(scancode), scancodeToVirtualKey, uintptr(layout))
	return uint32(key)
}

// Scancode answers the scancode of key, a virtual key, in layout, an
// extended key's prefixed 0xE0 or 0xE1, or 0 for none.
func Scancode(key uint32, layout Layout) uint32 {
	scancode, _, _ := syscall.SyscallN(mapVirtualKey.address, uintptr(key), virtualKeyToScancode, uintptr(layout))
	return uint32(scancode)
}

// Label answers the character layout types for scancode, an extended key's
// prefixed 0xE0, with no other key down, and a dead key's own, leaving the
// keyboard's state and any dead key typed as they are, or 0 for none.
func Label(scancode uint32, layout Layout) rune {
	key := VirtualKey(scancode, layout)
	if key == 0 {
		return 0
	}
	count, _, _ := syscall.SyscallN(toUnicode.address, uintptr(key), uintptr(scancode&0xFF), uintptr(unsafe.Pointer(&noKeyDown)),
		uintptr(unsafe.Pointer(&labelCharacters[0])), uintptr(len(labelCharacters)), keepKeyboardState, uintptr(layout))
	if int32(count) == 0 {
		return 0
	}
	if first := rune(labelCharacters[0]); utf16.IsSurrogate(first) {
		return utf16.DecodeRune(first, rune(labelCharacters[1]))
	}
	return rune(labelCharacters[0])
}

// ResetDeadKey drops a dead key typed in the calling thread's layout that
// awaits the character it changes, as SDL drops it, typing Space into
// ToUnicodeEx's state until a character comes, at most 5 times; with none
// typed, the first Space types its character and changes nothing.
func ResetDeadKey() {
	layout := KeyboardLayout()
	scancode := Scancode(virtualKeySpace, layout)
	if scancode == 0 {
		return
	}
	keyboard := ReadKeyboard()
	for range 5 {
		count, _, _ := syscall.SyscallN(toUnicode.address, virtualKeySpace, uintptr(scancode), uintptr(unsafe.Pointer(keyboard)),
			uintptr(unsafe.Pointer(&labelCharacters[0])), uintptr(len(labelCharacters)), 0, uintptr(layout))
		if int32(count) > 0 {
			return
		}
	}
}

// SendMessage calls window's procedure with message, wParam and lParam at
// once, from window's own thread, and answers what it answers.
func SendMessage(window Window, message uint32, wParam, lParam uintptr) uintptr {
	answer, _, _ := syscall.SyscallN(sendMessage.address, uintptr(window), uintptr(message), wParam, lParam)
	return answer
}

// LoadKeyboardLayout loads the keyboard layout called name, as "00000407"
// for German, without telling the shell, and answers it, or why Windows has
// none such.
func LoadKeyboardLayout(name string) (Layout, error) {
	utf16Name, err := windows.UTF16PtrFromString(name)
	if err != nil {
		return 0, err
	}
	layout, _, err := syscall.SyscallN(loadKeyboardLayout.address, uintptr(unsafe.Pointer(utf16Name)), noTellShell)
	if layout == 0 {
		return 0, err
	}
	return Layout(layout), nil
}

// ActivateKeyboardLayout makes layout the calling thread's, and answers why
// Windows could not.
func ActivateKeyboardLayout(layout Layout) error {
	if previous, _, err := syscall.SyscallN(activateKeyboardLayout.address, uintptr(layout), 0); previous == 0 {
		return err
	}
	return nil
}

// UnloadKeyboardLayout unloads layout, which LoadKeyboardLayout loaded.
func UnloadKeyboardLayout(layout Layout) {
	_, _, _ = syscall.SyscallN(unloadKeyboardLayout.address, uintptr(layout))
}

// KeyboardLayouts answers the keyboard layouts the system has loaded.
func KeyboardLayouts() []Layout {
	count, _, _ := syscall.SyscallN(getKeyboardLayoutList.address, 0, 0)
	if count == 0 {
		return nil
	}
	layouts := make([]Layout, count)
	count, _, _ = syscall.SyscallN(getKeyboardLayoutList.address, count, uintptr(unsafe.Pointer(&layouts[0])))
	return layouts[:count]
}
