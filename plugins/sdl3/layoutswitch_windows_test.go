//go:build amd64 || arm64

package sdl3_test

import (
	"slices"
	"syscall"
	"unsafe"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/sdl3"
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

// The layouts switchLayout switched from and to, and whether it loaded
// German's, which switching back unloads.
var (
	layoutBefore, germanLoaded uintptr
	germanLoadedHere           bool
)

// errNoGermanLayout is what switchLayout answers where Windows has no German
// layout.
var errNoGermanLayout = platformtest.Unsupported("Windows has no German layout to switch to")

// switchLayout switches the main thread's layout, which SDL reads, to
// German, loading it unless the system had it loaded, or back to the layout
// before, unloading German's where it loaded it, and sends window's native
// window WM_INPUTLANGCHANGE, as Windows does at the user's switch. A thread
// switches its own layout on Windows, the process's alone.
func switchLayout(p *sdl3.Plugin, window platform.Window, german bool) error {
	native := sdl3.NativeWindow(p, window)
	if !german {
		activateKeyboardLayout.Call(layoutBefore, 0)
		sendMessageW.Call(native, wmInputLangChange, 0, layoutBefore)
		if germanLoadedHere {
			unloadKeyboardLayout.Call(germanLoaded)
		}
		return nil
	}
	layoutBefore, _, _ = getKeyboardLayout.Call(0)
	loaded := keyboardLayouts()
	name, _ := syscall.UTF16PtrFromString(germanLayout)
	germanLoaded, _, _ = loadKeyboardLayoutW.Call(uintptr(unsafe.Pointer(name)), klfNoTellShell)
	if germanLoaded == 0 {
		return errNoGermanLayout
	}
	germanLoadedHere = !slices.Contains(loaded, germanLoaded)
	activateKeyboardLayout.Call(germanLoaded, 0)
	sendMessageW.Call(native, wmInputLangChange, 0, germanLoaded)
	return nil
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
