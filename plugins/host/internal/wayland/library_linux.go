//go:build amd64 || arm64

package wayland

import (
	"fmt"

	"github.com/ebitengine/purego"
)

// libraryName is the system's libwayland-client, opened by its soname, since
// its wl_display* is the one Mesa's Vulkan driver talks through.
const libraryName = "libwayland-client.so.0"

// The functions of libwayland-client the package calls, resolved by Load.
var (
	displayConnect                        uintptr
	displayDisconnect                     uintptr
	displayGetFd                          uintptr
	displayFlush                          uintptr
	displayDispatchPending                uintptr
	displayPrepareRead                    uintptr
	displayReadEvents                     uintptr
	displayCancelRead                     uintptr
	displayRoundtrip                      uintptr
	displayGetError                       uintptr
	proxyMarshalArrayConstructorVersioned uintptr
	proxyAddDispatcher                    uintptr
	proxyDestroy                          uintptr
	proxyGetVersion                       uintptr
)

// The core interfaces, libwayland's own exported tables, resolved by Load.
var (
	RegistryInterface   Interface
	CompositorInterface Interface
	SurfaceInterface    Interface
	SeatInterface       Interface
	PointerInterface    Interface
	KeyboardInterface   Interface
	OutputInterface     Interface
	ShmInterface        Interface
	ShmPoolInterface    Interface
	BufferInterface     Interface
)

// loaded is whether Load succeeded, and loadErr what it answered otherwise:
// the library is opened once per process.
var (
	loaded  bool
	loadErr error
)

// Load opens libwayland-client.so.0 and resolves the functions and core
// interfaces the package uses, and makes the dispatcher, once per process:
// it answers what it answered the first time, an error naming what is
// missing where the library or one of its symbols is.
func Load() error {
	if loaded || loadErr != nil {
		return loadErr
	}
	loadErr = load()
	loaded = loadErr == nil
	return loadErr
}

// load is Load's first run.
func load() error {
	library, err := purego.Dlopen(libraryName, purego.RTLD_NOW|purego.RTLD_GLOBAL)
	if err != nil {
		return fmt.Errorf("wayland: loading %s: %w", libraryName, err)
	}
	for _, symbol := range []struct {
		name    string
		address *uintptr
	}{
		{"wl_display_connect", &displayConnect},
		{"wl_display_disconnect", &displayDisconnect},
		{"wl_display_get_fd", &displayGetFd},
		{"wl_display_flush", &displayFlush},
		{"wl_display_dispatch_pending", &displayDispatchPending},
		{"wl_display_prepare_read", &displayPrepareRead},
		{"wl_display_read_events", &displayReadEvents},
		{"wl_display_cancel_read", &displayCancelRead},
		{"wl_display_roundtrip", &displayRoundtrip},
		{"wl_display_get_error", &displayGetError},
		{"wl_proxy_marshal_array_constructor_versioned", &proxyMarshalArrayConstructorVersioned},
		{"wl_proxy_add_dispatcher", &proxyAddDispatcher},
		{"wl_proxy_destroy", &proxyDestroy},
		{"wl_proxy_get_version", &proxyGetVersion},
		{"wl_registry_interface", (*uintptr)(&RegistryInterface)},
		{"wl_compositor_interface", (*uintptr)(&CompositorInterface)},
		{"wl_surface_interface", (*uintptr)(&SurfaceInterface)},
		{"wl_seat_interface", (*uintptr)(&SeatInterface)},
		{"wl_pointer_interface", (*uintptr)(&PointerInterface)},
		{"wl_keyboard_interface", (*uintptr)(&KeyboardInterface)},
		{"wl_output_interface", (*uintptr)(&OutputInterface)},
		{"wl_shm_interface", (*uintptr)(&ShmInterface)},
		{"wl_shm_pool_interface", (*uintptr)(&ShmPoolInterface)},
		{"wl_buffer_interface", (*uintptr)(&BufferInterface)},
	} {
		address, err := purego.Dlsym(library, symbol.name)
		if err != nil {
			return fmt.Errorf("wayland: %s has no %s: %w", libraryName, symbol.name, err)
		}
		*symbol.address = address
	}
	dispatcher = purego.NewCallback(Dispatch)
	return nil
}
