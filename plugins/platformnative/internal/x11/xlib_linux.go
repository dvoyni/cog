//go:build amd64 || arm64

package x11

import (
	"errors"
	"fmt"

	"github.com/ebitengine/purego"
)

// xlibName is the system's Xlib, opened by its soname, the one library a
// player needs for X11.
const xlibName = "libX11.so.6"

// xlibDisplay is the Display* XlibDisplay opened, 0 until it has.
var xlibDisplay uintptr

// XlibDisplay answers the process's one Xlib Display*, the display wgpu's
// Xlib surface takes beside a window made over a Conn, opening it the
// first time through purego: libX11.so.6, XInitThreads, since wgpu may
// present from other threads, then XOpenDisplay of DISPLAY. Nothing else
// calls Xlib, so its event queue stays empty. It is kept open until the
// process exits, since a surface uses it until it is destroyed and a kernel
// spawned later opens its windows on the same DISPLAY. It answers why it
// could not open it, trying again at the next call then.
func XlibDisplay() (uintptr, error) {
	if xlibDisplay != 0 {
		return xlibDisplay, nil
	}
	library, err := purego.Dlopen(xlibName, purego.RTLD_NOW|purego.RTLD_GLOBAL)
	if err != nil {
		return 0, fmt.Errorf("x11: loading %s: %w", xlibName, err)
	}
	var initThreads, openDisplay uintptr
	for _, symbol := range []struct {
		name    string
		address *uintptr
	}{
		{"XInitThreads", &initThreads},
		{"XOpenDisplay", &openDisplay},
	} {
		if *symbol.address, err = purego.Dlsym(library, symbol.name); err != nil {
			return 0, fmt.Errorf("x11: %s has no %s: %w", xlibName, symbol.name, err)
		}
	}
	if threaded, _, _ := purego.SyscallN(initThreads); threaded == 0 {
		return 0, errors.New("x11: XInitThreads failed")
	}
	display, _, _ := purego.SyscallN(openDisplay, 0) // DISPLAY
	if display == 0 {
		return 0, errors.New("x11: XOpenDisplay could not open DISPLAY")
	}
	xlibDisplay = display
	return display, nil
}
