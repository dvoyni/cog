//go:build amd64 || arm64

package wayland

import (
	"errors"
	"fmt"
	"runtime"
	"unsafe"

	"github.com/ebitengine/purego"
	"golang.org/x/sys/unix"
)

// libdecorName is the system's libdecor, opened by its soname: it draws the
// decorations of a toplevel where the compositor draws none, through the
// plugin it loads, GTK's or Cairo's.
const libdecorName = "libdecor-0.so.0"

// The functions of libdecor the package calls, every one of them in
// libdecor 0.1, resolved by LoadLibdecor.
var (
	libdecorNew                         uintptr
	libdecorUnref                       uintptr
	libdecorDispatch                    uintptr
	libdecorDecorate                    uintptr
	libdecorFrameUnref                  uintptr
	libdecorFrameSetTitle               uintptr
	libdecorFrameSetAppID               uintptr
	libdecorFrameSetFullscreen          uintptr
	libdecorFrameUnsetFullscreen        uintptr
	libdecorFrameMap                    uintptr
	libdecorFrameCommit                 uintptr
	libdecorFrameGetContentWidth        uintptr
	libdecorFrameGetContentHeight       uintptr
	libdecorFrameGetXDGSurface          uintptr
	libdecorFrameGetXDGToplevel         uintptr
	libdecorStateNew                    uintptr
	libdecorStateFree                   uintptr
	libdecorConfigurationGetContentSize uintptr
	libdecorConfigurationGetWindowState uintptr
)

// libdecorLoaded is whether LoadLibdecor succeeded, and libdecorLoadErr what
// it answered otherwise: the library is opened once per process.
var (
	libdecorLoaded  bool
	libdecorLoadErr error
)

// libdecorInterface is libdecor's struct libdecor_interface: its error
// callback and ten reserved, and frameInterface its struct
// libdecor_frame_interface: configure, close, commit and dismiss_popup and
// ten reserved. Both are package variables, which libdecor keeps the
// addresses of and Go moves no package variable of.
var (
	libdecorInterface [11]uintptr
	frameInterface    [14]uintptr
)

// LoadLibdecor opens libdecor-0.so.0, after libwayland-client.so.0, and
// resolves the functions the package uses, once per process: it answers
// what it answered the first time, an error naming what is missing where a
// library or one of libdecor 0.1's functions is. libdecor 0.2's are not
// needed.
func LoadLibdecor() error {
	if libdecorLoaded || libdecorLoadErr != nil {
		return libdecorLoadErr
	}
	libdecorLoadErr = loadLibdecor()
	libdecorLoaded = libdecorLoadErr == nil
	return libdecorLoadErr
}

// loadLibdecor is LoadLibdecor's first run.
func loadLibdecor() error {
	if err := Load(); err != nil {
		return err
	}
	library, err := purego.Dlopen(libdecorName, purego.RTLD_NOW|purego.RTLD_GLOBAL)
	if err != nil {
		return fmt.Errorf("wayland: loading %s: %w", libdecorName, err)
	}
	for _, symbol := range []struct {
		name    string
		address *uintptr
	}{
		{"libdecor_new", &libdecorNew},
		{"libdecor_unref", &libdecorUnref},
		{"libdecor_dispatch", &libdecorDispatch},
		{"libdecor_decorate", &libdecorDecorate},
		{"libdecor_frame_unref", &libdecorFrameUnref},
		{"libdecor_frame_set_title", &libdecorFrameSetTitle},
		{"libdecor_frame_set_app_id", &libdecorFrameSetAppID},
		{"libdecor_frame_set_fullscreen", &libdecorFrameSetFullscreen},
		{"libdecor_frame_unset_fullscreen", &libdecorFrameUnsetFullscreen},
		{"libdecor_frame_map", &libdecorFrameMap},
		{"libdecor_frame_commit", &libdecorFrameCommit},
		{"libdecor_frame_get_content_width", &libdecorFrameGetContentWidth},
		{"libdecor_frame_get_content_height", &libdecorFrameGetContentHeight},
		{"libdecor_frame_get_xdg_surface", &libdecorFrameGetXDGSurface},
		{"libdecor_frame_get_xdg_toplevel", &libdecorFrameGetXDGToplevel},
		{"libdecor_state_new", &libdecorStateNew},
		{"libdecor_state_free", &libdecorStateFree},
		{"libdecor_configuration_get_content_size", &libdecorConfigurationGetContentSize},
		{"libdecor_configuration_get_window_state", &libdecorConfigurationGetWindowState},
	} {
		address, err := purego.Dlsym(library, symbol.name)
		if err != nil {
			return fmt.Errorf("wayland: %s has no %s: %w", libdecorName, symbol.name, err)
		}
		*symbol.address = address
	}
	libdecorInterface[0] = purego.NewCallback(handleLibdecorError)
	frameInterface[0] = purego.NewCallback(handleFrameConfigure)
	frameInterface[1] = purego.NewCallback(BufferLibdecorFrameClose)
	frameInterface[2] = purego.NewCallback(handleFrameCommit)
	frameInterface[3] = purego.NewCallback(handleFramePopupDismissal)
	return nil
}

// LibdecorContext is a struct libdecor*: libdecor's context over a
// connection, which decorates its toplevels.
type LibdecorContext uintptr

// errLibdecorNotLoaded is what making a context before LoadLibdecor panics
// with.
var errLibdecorNotLoaded = errors.New("wayland: a libdecor context made before LoadLibdecor succeeded")

// NewLibdecorContext makes libdecor's context over display, after
// LoadLibdecor succeeded, loading the plugin libdecor picks: GTK's, where
// the calling OS thread is the process's main thread, otherwise Cairo's, as
// GTK's plugin refuses any other. It answers 0 where libdecor made none. Its
// globals are bound over the next round trips.
func NewLibdecorContext(display Display) LibdecorContext {
	if !libdecorLoaded {
		panic(errLibdecorNotLoaded)
	}
	callArguments[0] = uintptr(display)
	callArguments[1] = uintptr(unsafe.Pointer(&libdecorInterface))
	return LibdecorContext(call(libdecorNew, 2))
}

// NewLibdecorContextOffMainThread makes libdecor's context over display as
// NewLibdecorContext does, on an OS thread other than the process's main
// one, so that libdecor loads its Cairo plugin, GTK's refusing it. The
// calling thread waits meanwhile.
func NewLibdecorContextOffMainThread(display Display) LibdecorContext {
	made := make(chan LibdecorContext, 1)
	var makeOffMainThread func()
	makeOffMainThread = func() {
		runtime.LockOSThread()
		defer runtime.UnlockOSThread()
		if unix.Gettid() != unix.Getpid() {
			made <- NewLibdecorContext(display)
			return
		}
		// A goroutine started while this one holds the main thread runs on
		// another.
		done := make(chan struct{})
		go func() {
			makeOffMainThread()
			close(done)
		}()
		<-done
	}
	go makeOffMainThread()
	return <-made
}

// Unref destroys the context, whose frames were unreferenced before.
func (c LibdecorContext) Unref() {
	callArguments[0] = uintptr(c)
	call(libdecorUnref, 1)
}

// Dispatch reads and dispatches what the compositor has sent over display,
// the context's connection, without waiting, through libdecor's plugin, as
// Display.Read does, the plugin's own events too. It answers the
// connection's error where it broke, calling libdecor no more then.
//
// Every libdecor plugin's dispatch first dispatches what is queued until the
// connection can be read, which never ends on a broken connection with
// events still queued: libwayland dispatches the compositor's error before
// them and dispatches nothing after it. So Dispatch dispatches what is
// queued itself first, and calls libdecor only where that left the
// connection whole. libdecor counts an error met as it reads among the
// events it dispatched, so the connection's error is read after it,
// whatever it answers.
func (c LibdecorContext) Dispatch(display Display) error {
	callArguments[0] = uintptr(display)
	if int32(call(displayDispatchPending, 1)) < 0 {
		return display.readError()
	}
	callArguments[0] = uintptr(c)
	callArguments[1] = 0
	failed := int32(call(libdecorDispatch, 2)) < 0
	if err := display.readError(); err != nil {
		return err
	}
	if failed {
		return errors.New("wayland: libdecor failed to dispatch")
	}
	return nil
}

// Decorate makes the libdecor frame of surface, a toplevel through
// libdecor, its events buffered as the dispatcher buffers a proxy's, each
// with tag, and answers it, 0 where libdecor made none.
func (c LibdecorContext) Decorate(surface Proxy, tag uintptr) LibdecorFrame {
	callArguments[0] = uintptr(c)
	callArguments[1] = uintptr(surface)
	callArguments[2] = uintptr(unsafe.Pointer(&frameInterface))
	callArguments[3] = tag
	return LibdecorFrame(call(libdecorDecorate, 4))
}

// handleLibdecorError is the error callback libdecor calls where the
// compositor lacks what it needs or a frame was committed in an invalid
// configuration: libdecor then makes no frame, which Decorate answers as 0,
// so it does nothing, and answers 0.
func handleLibdecorError(context, code, message uintptr) uintptr { return 0 }
