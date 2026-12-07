//go:build amd64 || arm64

package wayland

import (
	"fmt"

	"github.com/ebitengine/purego"
)

// cursorLibraryName is the system's libwayland-cursor, which reads the
// cursor theme's images into wl_shm buffers.
const cursorLibraryName = "libwayland-cursor.so.0"

// The functions of libwayland-cursor the package calls, resolved by
// LoadCursorLibrary.
var (
	cursorThemeLoad      uintptr
	cursorThemeDestroy   uintptr
	cursorThemeGetCursor uintptr
	cursorImageGetBuffer uintptr
)

// cursorLoaded is whether LoadCursorLibrary succeeded, and cursorLoadErr
// what it answered otherwise: the library is opened once per process.
var (
	cursorLoaded  bool
	cursorLoadErr error
)

// CursorTheme is a wl_cursor_theme*: a cursor theme's images at one size,
// in buffers of the wl_shm it was loaded with. The zero CursorTheme is none.
type CursorTheme uintptr

// CursorImage is one image of a theme's cursor: its wl_buffer, which the
// theme owns, its size in pixels, and its hotspot in them.
type CursorImage struct {
	Buffer             Proxy
	Width, Height      int32
	HotspotX, HotspotY int32
}

// cCursor is C's struct wl_cursor.
type cCursor struct {
	imageCount uint32
	images     uintptr
	name       uintptr
}

// cCursorImage is C's struct wl_cursor_image.
type cCursorImage struct {
	width, height, hotspotX, hotspotY, delay uint32
}

// LoadCursorLibrary opens libwayland-cursor.so.0 and resolves the functions
// the package calls of it, once per process, after Load: it answers what it
// answered the first time, an error naming what is missing where the
// library or one of its symbols is.
func LoadCursorLibrary() error {
	if cursorLoaded || cursorLoadErr != nil {
		return cursorLoadErr
	}
	cursorLoadErr = loadCursorLibrary()
	cursorLoaded = cursorLoadErr == nil
	return cursorLoadErr
}

// loadCursorLibrary is LoadCursorLibrary's first run.
func loadCursorLibrary() error {
	library, err := purego.Dlopen(cursorLibraryName, purego.RTLD_NOW|purego.RTLD_LOCAL)
	if err != nil {
		return fmt.Errorf("wayland: loading %s: %w", cursorLibraryName, err)
	}
	for _, symbol := range []struct {
		name    string
		address *uintptr
	}{
		{"wl_cursor_theme_load", &cursorThemeLoad},
		{"wl_cursor_theme_destroy", &cursorThemeDestroy},
		{"wl_cursor_theme_get_cursor", &cursorThemeGetCursor},
		{"wl_cursor_image_get_buffer", &cursorImageGetBuffer},
	} {
		address, err := purego.Dlsym(library, symbol.name)
		if err != nil {
			return fmt.Errorf("wayland: %s has no %s: %w", cursorLibraryName, symbol.name, err)
		}
		*symbol.address = address
	}
	return nil
}

// LoadCursorTheme loads the cursor theme name, or the default one where name
// is "", at size pixels, into buffers of shm, a wl_shm, and answers it, or 0
// where it could not. A theme libwayland-cursor finds no file of is its own
// few built-in cursors. LoadCursorLibrary comes first.
func LoadCursorTheme(name string, size int32, shm Proxy) CursorTheme {
	if !cursorLoaded {
		panic("wayland: LoadCursorTheme called before LoadCursorLibrary succeeded")
	}
	callArguments[0] = 0
	if name != "" {
		callArguments[0] = copyText(name)
	}
	callArguments[1] = uintptr(size)
	callArguments[2] = uintptr(shm)
	return CursorTheme(call(cursorThemeLoad, 3))
}

// Image answers the first image of the theme's cursor name, a cursor's file
// name such as "default" or "left_ptr", and false where the theme has none
// of that name or its buffer could not be made.
func (t CursorTheme) Image(name string) (CursorImage, bool) {
	callArguments[0] = uintptr(t)
	callArguments[1] = copyText(name)
	cursor := call(cursorThemeGetCursor, 2)
	if cursor == 0 || castPointer[cCursor](cursor).imageCount == 0 {
		return CursorImage{}, false
	}
	address := *castPointer[uintptr](castPointer[cCursor](cursor).images)
	image := castPointer[cCursorImage](address)
	callArguments[0] = address
	buffer := Proxy(call(cursorImageGetBuffer, 1))
	return CursorImage{
		Buffer:   buffer,
		Width:    int32(image.width),
		Height:   int32(image.height),
		HotspotX: int32(image.hotspotX),
		HotspotY: int32(image.hotspotY),
	}, buffer != 0
}

// Destroy destroys the theme and its buffers, which no surface shows then.
func (t CursorTheme) Destroy() {
	callArguments[0] = uintptr(t)
	call(cursorThemeDestroy, 1)
}
