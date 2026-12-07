//go:build amd64 || arm64

package wayland

import "unsafe"

// What the package's users read of wl_output, wl_surface's scale and
// xdg-output, and the requests the package sends of them, as the protocols'
// XML numbers them.
const (
	// RegistryGlobalRemove is wl_registry's event withdrawing a global.
	RegistryGlobalRemove = 1

	surfaceSetBufferScale = 8
	// The events of wl_surface: its entering and leaving an output, and,
	// from wl_compositor's version 6, the buffer scale the compositor
	// prefers.
	SurfaceEnter                = 0
	SurfaceLeave                = 1
	SurfacePreferredBufferScale = 2

	xdgSurfaceSetWindowGeometry = 3

	outputRelease = 0
	// The events of wl_output a monitor is read from.
	OutputGeometry = 0
	OutputMode     = 1
	OutputDone     = 2
	OutputScale    = 3
	// OutputModeCurrent is wl_output.mode's flag of the mode in use.
	OutputModeCurrent = 1

	viewporterDestroy     = 0
	viewporterGetViewport = 1
	viewportDestroy       = 0
	viewportSetDest       = 2

	fractionalScaleManagerDestroy = 0
	fractionalScaleManagerGet     = 1
	fractionalScaleDestroy        = 0
	// FractionalScalePreferred is wp_fractional_scale_v1's event, the scale
	// the compositor prefers in 120ths.
	FractionalScalePreferred = 0

	xdgOutputManagerDestroy = 0
	xdgOutputManagerGet     = 1
	xdgOutputDestroy        = 0
	// XDGOutputLogicalSize is zxdg_output_v1's event of the output's size in
	// the compositor's logical space.
	XDGOutputLogicalSize = 1
)

// The viewporter, fractional-scale-v1 and xdg-output-unstable-v1
// interfaces, built in Go as xdg-shell's are: viewporter's and
// fractional-scale's at version 1, xdg-output's at 3.
var (
	ViewporterInterface             = Interface(uintptr(unsafe.Pointer(&scaleProtocols.viewporter)))
	ViewportInterface               = Interface(uintptr(unsafe.Pointer(&scaleProtocols.viewport)))
	FractionalScaleManagerInterface = Interface(uintptr(unsafe.Pointer(&scaleProtocols.fractionalManager)))
	FractionalScaleInterface        = Interface(uintptr(unsafe.Pointer(&scaleProtocols.fractional)))
	XDGOutputManagerInterface       = Interface(uintptr(unsafe.Pointer(&scaleProtocols.outputManager)))
	XDGOutputInterface              = Interface(uintptr(unsafe.Pointer(&scaleProtocols.output)))
)

// scaleProtocols holds the tables of the protocols a window's scale and its
// monitor are read through, as xdgShell holds xdg-shell's.
var scaleProtocols struct {
	viewporterRequests        [2]message
	viewportRequests          [3]message
	fractionalManagerRequests [2]message
	fractionalRequests        [1]message
	fractionalEvents          [1]message
	outputManagerRequests     [2]message
	outputRequests            [1]message
	outputEvents              [5]message

	viewporter, viewport, fractionalManager, fractional, outputManager, output interfaceTable
}

// init fills the tables in place.
func init() {
	p := &scaleProtocols
	p.viewporterRequests = [2]message{makeMessage("destroy\x00", "\x00"), makeMessage("get_viewport\x00", "no\x00")}
	p.viewportRequests = [3]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("set_source\x00", "ffff\x00"),
		makeMessage("set_destination\x00", "ii\x00"),
	}
	p.fractionalManagerRequests = [2]message{makeMessage("destroy\x00", "\x00"), makeMessage("get_fractional_scale\x00", "no\x00")}
	p.fractionalRequests = [1]message{makeMessage("destroy\x00", "\x00")}
	p.fractionalEvents = [1]message{makeMessage("preferred_scale\x00", "u\x00")}
	p.outputManagerRequests = [2]message{makeMessage("destroy\x00", "\x00"), makeMessage("get_xdg_output\x00", "no\x00")}
	p.outputRequests = [1]message{makeMessage("destroy\x00", "\x00")}
	p.outputEvents = [5]message{
		makeMessage("logical_position\x00", "ii\x00"),
		makeMessage("logical_size\x00", "ii\x00"),
		makeMessage("done\x00", "\x00"),
		makeMessage("name\x00", "2s\x00"),
		makeMessage("description\x00", "2s\x00"),
	}
	p.viewporter = makeInterfaceTable("wp_viewporter\x00", 1, p.viewporterRequests[:], nil)
	p.viewport = makeInterfaceTable("wp_viewport\x00", 1, p.viewportRequests[:], nil)
	p.fractionalManager = makeInterfaceTable("wp_fractional_scale_manager_v1\x00", 1, p.fractionalManagerRequests[:], nil)
	p.fractional = makeInterfaceTable("wp_fractional_scale_v1\x00", 1, p.fractionalRequests[:], p.fractionalEvents[:])
	p.outputManager = makeInterfaceTable("zxdg_output_manager_v1\x00", 3, p.outputManagerRequests[:], nil)
	p.output = makeInterfaceTable("zxdg_output_v1\x00", 3, p.outputRequests[:], p.outputEvents[:])
}

// SetBufferScale tells the compositor that the buffers attached to surface
// from its next commit are scale times its size, where no viewport scales
// them.
func SetBufferScale(surface Proxy, scale int32) {
	requestArguments[0] = uint64(uint32(scale))
	marshal(surface, surfaceSetBufferScale, 0, 0)
}

// SetWindowGeometry sets the window geometry of xdgSurface's surface, the
// part of it that is the window, as its top-left width by height, from its
// next commit.
func SetWindowGeometry(xdgSurface Proxy, width, height int32) {
	requestArguments[0] = 0
	requestArguments[1] = 0
	requestArguments[2] = uint64(uint32(width))
	requestArguments[3] = uint64(uint32(height))
	marshal(xdgSurface, xdgSurfaceSetWindowGeometry, 0, 0)
}

// ReleaseOutput destroys output, through its release request from its
// version 3, which has one.
func ReleaseOutput(output Proxy) {
	if Version(output) >= 3 {
		destroy(output, outputRelease)
		return
	}
	Destroy(output)
}

// GetViewport asks viewporter for the wp_viewport of surface, and answers
// it.
func GetViewport(viewporter, surface Proxy) Proxy {
	requestArguments[0] = 0
	requestArguments[1] = uint64(surface)
	return marshal(viewporter, viewporterGetViewport, ViewportInterface, Version(viewporter))
}

// SetViewportDestination scales the buffers of viewport's surface to width
// by height in its surface coordinates, from its next commit.
func SetViewportDestination(viewport Proxy, width, height int32) {
	requestArguments[0] = uint64(uint32(width))
	requestArguments[1] = uint64(uint32(height))
	marshal(viewport, viewportSetDest, 0, 0)
}

// DestroyViewport destroys viewport, before its surface.
func DestroyViewport(viewport Proxy) { destroy(viewport, viewportDestroy) }

// DestroyViewporter destroys viewporter.
func DestroyViewporter(viewporter Proxy) { destroy(viewporter, viewporterDestroy) }

// GetFractionalScale asks manager for the wp_fractional_scale_v1 of
// surface, which tells the scale the compositor prefers for it, and
// answers it.
func GetFractionalScale(manager, surface Proxy) Proxy {
	requestArguments[0] = 0
	requestArguments[1] = uint64(surface)
	return marshal(manager, fractionalScaleManagerGet, FractionalScaleInterface, Version(manager))
}

// DestroyFractionalScale destroys fractional, before its surface.
func DestroyFractionalScale(fractional Proxy) { destroy(fractional, fractionalScaleDestroy) }

// DestroyFractionalScaleManager destroys manager.
func DestroyFractionalScaleManager(manager Proxy) {
	destroy(manager, fractionalScaleManagerDestroy)
}

// GetXDGOutput asks manager for the zxdg_output_v1 of output, which tells
// its logical size, and answers it.
func GetXDGOutput(manager, output Proxy) Proxy {
	requestArguments[0] = 0
	requestArguments[1] = uint64(output)
	return marshal(manager, xdgOutputManagerGet, XDGOutputInterface, Version(manager))
}

// DestroyXDGOutput destroys xdgOutput.
func DestroyXDGOutput(xdgOutput Proxy) { destroy(xdgOutput, xdgOutputDestroy) }

// DestroyXDGOutputManager destroys manager.
func DestroyXDGOutputManager(manager Proxy) { destroy(manager, xdgOutputManagerDestroy) }
