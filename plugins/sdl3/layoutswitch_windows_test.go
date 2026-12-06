//go:build amd64 || arm64

package sdl3_test

import (
	"slices"
	"syscall"
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// The calls of user32.dll that switch this thread's layout and tell a window
// of it.
var (
	user32                 = syscall.NewLazyDLL("user32.dll")
	loadKeyboardLayoutW    = user32.NewProc("LoadKeyboardLayoutW")
	activateKeyboardLayout = user32.NewProc("ActivateKeyboardLayout")
	getKeyboardLayout      = user32.NewProc("GetKeyboardLayout")
	getKeyboardLayoutList  = user32.NewProc("GetKeyboardLayoutList")
	unloadKeyboardLayout   = user32.NewProc("UnloadKeyboardLayout")
	sendMessageW           = user32.NewProc("SendMessageW")
)

const (
	// wmInputLangChange is WM_INPUTLANGCHANGE, which Windows sends a window
	// as its thread's layout changes.
	wmInputLangChange = 0x0051
	// klfNoTellShell is KLF_NOTELLSHELL: the shell is not told of a layout
	// loaded.
	klfNoTellShell = 0x80
	// germanLayout is the name of German's layout, as Windows knows it.
	germanLayout = "00000407"
)

// onASwitchableLayout answers true: a thread switches its own layout on
// Windows, the process's alone.
func onASwitchableLayout(*testing.T) bool { return true }

// switchToGermanLayout switches the main thread's layout, which SDL reads, to
// German, loading it unless the system had it loaded, and sends the window
// native names WM_INPUTLANGCHANGE, as Windows does at the user's switch. It
// answers the function that switches back, unloading the layout it loaded.
// It skips the test where Windows has no German layout.
func switchToGermanLayout(t *testing.T, native platform.NativeHandle) func() {
	t.Helper()
	var original, german uintptr
	var loadedHere bool
	platformtest.RunOnMainThread(func() {
		original, _, _ = getKeyboardLayout.Call(0)
		loaded := keyboardLayouts()
		name, _ := syscall.UTF16PtrFromString(germanLayout)
		german, _, _ = loadKeyboardLayoutW.Call(uintptr(unsafe.Pointer(name)), klfNoTellShell)
		if german == 0 {
			return
		}
		loadedHere = !slices.Contains(loaded, german)
		activateKeyboardLayout.Call(german, 0)
		sendMessageW.Call(native.Window, wmInputLangChange, 0, german)
	})
	if german == 0 {
		t.Skip("Windows has no German layout to switch to")
	}
	return func() {
		platformtest.RunOnMainThread(func() {
			activateKeyboardLayout.Call(original, 0)
			sendMessageW.Call(native.Window, wmInputLangChange, 0, original)
			if loadedHere {
				unloadKeyboardLayout.Call(german)
			}
		})
	}
}

// keyboardLayouts answers the layouts the system has loaded.
func keyboardLayouts() []uintptr {
	count, _, _ := getKeyboardLayoutList.Call(0, 0)
	if count == 0 {
		return nil
	}
	layouts := make([]uintptr, count)
	count, _, _ = getKeyboardLayoutList.Call(count, uintptr(unsafe.Pointer(&layouts[0])))
	return layouts[:count]
}
