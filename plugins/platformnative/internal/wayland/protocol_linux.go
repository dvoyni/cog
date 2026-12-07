//go:build amd64 || arm64

package wayland

import "unsafe"

// Interface is the address of a wl_interface, libwayland's description of a
// protocol interface: one of libwayland's exported core tables, or one of
// the package's own built in Go.
type Interface uintptr

// Version answers the highest version the interface's table describes.
func (i Interface) Version() uint32 { return uint32(i.readTable().version) }

// Event answers the address of the wl_message describing the interface's
// event opcode, which the dispatcher is told with each event.
func (i Interface) Event(opcode uint32) uintptr {
	return i.readTable().events + uintptr(opcode)*unsafe.Sizeof(message{})
}

// readTable answers the wl_interface i is the address of.
func (i Interface) readTable() *interfaceTable { return castPointer[interfaceTable](uintptr(i)) }

// message is C's struct wl_message: a request's or an event's name and
// signature, null-terminated C strings, and the interface of each of its
// object arguments.
type message struct {
	name, signature, types uintptr
}

// makeMessage answers the wl_message named name with signature, both Go
// string literals ending in their own null, and no object argument's
// interface named.
func makeMessage(name, signature string) message {
	return message{name: takeAddress(name), signature: takeAddress(signature), types: uintptr(unsafe.Pointer(&noTypes))}
}

// interfaceTable is C's struct wl_interface.
type interfaceTable struct {
	name        uintptr
	version     int32
	methodCount int32
	methods     uintptr
	eventCount  int32
	_           int32
	events      uintptr
}

// makeInterfaceTable answers the wl_interface named name, a Go string
// literal ending in its own null, at version, over requests and events,
// which stay where they are as long as libwayland may read them.
func makeInterfaceTable(name string, version int32, requests, events []message) interfaceTable {
	return interfaceTable{
		name:        takeAddress(name),
		version:     version,
		methodCount: int32(len(requests)),
		methods:     uintptr(unsafe.Pointer(unsafe.SliceData(requests))),
		eventCount:  int32(len(events)),
		events:      uintptr(unsafe.Pointer(unsafe.SliceData(events))),
	}
}

// The values of the enums the package's users read from events, as the
// protocols' XML gives them.
const (
	// SeatCapabilityPointer and SeatCapabilityKeyboard are wl_seat.capability's
	// bits of a pointer and a keyboard.
	SeatCapabilityPointer  = 1
	SeatCapabilityKeyboard = 2
	// KeymapFormatXKBV1 is wl_keyboard.keymap_format's libxkbcommon text
	// keymap, the one format besides none.
	KeymapFormatXKBV1 = 1
	// The states of wl_keyboard.key_state: a key going up, going down, and,
	// from wl_keyboard's version 10, repeating, as the compositor counts its
	// repeats itself.
	KeyReleased = 0
	KeyPressed  = 1
	KeyRepeated = 2
	// The states of wl_pointer.button_state.
	ButtonReleased = 0
	ButtonPressed  = 1
	// The axes of wl_pointer.axis: the wheel turning toward the user, the
	// content scrolling down, and to the right.
	AxisVerticalScroll   = 0
	AxisHorizontalScroll = 1
)

// The opcodes of the requests and events the package and its users use, as
// the protocols' XML numbers them.
const (
	displayGetRegistry = 1

	registryBind = 0
	// RegistryGlobal is wl_registry's event announcing a global.
	RegistryGlobal = 0

	seatGetPointer  = 0
	seatGetKeyboard = 1
	seatRelease     = 3
	// SeatCapabilities is wl_seat's event telling the devices it has.
	SeatCapabilities = 0

	pointerRelease = 1
	// The events of wl_pointer: frame and those after it from its version
	// 5, axis_value120 from 8 and axis_relative_direction from 9.
	PointerEnter                 = 0
	PointerLeave                 = 1
	PointerMotion                = 2
	PointerButton                = 3
	PointerAxis                  = 4
	PointerFrame                 = 5
	PointerAxisSource            = 6
	PointerAxisStop              = 7
	PointerAxisDiscrete          = 8
	PointerAxisValue120          = 9
	PointerAxisRelativeDirection = 10

	keyboardRelease = 0
	// The events of wl_keyboard.
	KeyboardKeymap     = 0
	KeyboardEnter      = 1
	KeyboardLeave      = 2
	KeyboardKey        = 3
	KeyboardModifiers  = 4
	KeyboardRepeatInfo = 5

	compositorCreateSurface = 0

	surfaceDestroy = 0
	surfaceAttach  = 1
	surfaceCommit  = 6

	wmBaseDestroy       = 0
	wmBaseGetXDGSurface = 2
	wmBasePong          = 3
	// WMBasePing is xdg_wm_base's event.
	WMBasePing = 0

	xdgSurfaceDestroy      = 0
	xdgSurfaceGetToplevel  = 1
	xdgSurfaceAckConfigure = 4
	// XDGSurfaceConfigure is xdg_surface's event.
	XDGSurfaceConfigure = 0

	toplevelDestroy         = 0
	toplevelSetTitle        = 2
	toplevelSetAppID        = 3
	toplevelSetFullscreen   = 11
	toplevelUnsetFullscreen = 12
	// ToplevelConfigure and ToplevelClose are xdg_toplevel's events.
	ToplevelConfigure = 0
	ToplevelClose     = 1

	activationDestroy            = 0
	activationGetActivationToken = 1
	activationActivate           = 2

	activationTokenCommit  = 3
	activationTokenDestroy = 4
	// ActivationTokenDone is xdg_activation_token_v1's event.
	ActivationTokenDone = 0
)

// The xdg-shell interfaces, which libwayland does not carry, built in Go at
// version 6: every request and event up to it, signatures carrying the
// version each came in, and no object argument's interface named, since
// libwayland checks those only on events, and xdg-shell's events up to 6
// carry no object.
var (
	WMBaseInterface     = Interface(uintptr(unsafe.Pointer(&xdgShell.wmBase)))
	XDGSurfaceInterface = Interface(uintptr(unsafe.Pointer(&xdgShell.surface)))
	ToplevelInterface   = Interface(uintptr(unsafe.Pointer(&xdgShell.toplevel)))
)

// The xdg-activation-v1 interfaces, built in Go at version 1 as xdg-shell's
// are.
var (
	ActivationInterface      = Interface(uintptr(unsafe.Pointer(&xdgActivation.activation)))
	ActivationTokenInterface = Interface(uintptr(unsafe.Pointer(&xdgActivation.token)))
)

// noTypes is the types array of every message of the package's own tables.
var noTypes [8]uintptr

// xdgShell holds xdg-shell's tables, package variables libwayland keeps the
// addresses of, which init fills.
var xdgShell struct {
	wmBaseRequests            [4]message
	wmBaseEvents              [1]message
	surfaceRequests           [5]message
	surfaceEvents             [1]message
	toplevelRequests          [14]message
	toplevelEvents            [4]message
	wmBase, surface, toplevel interfaceTable
}

// xdgActivation holds xdg-activation-v1's tables, as xdgShell holds
// xdg-shell's.
var xdgActivation struct {
	activationRequests [3]message
	tokenRequests      [5]message
	tokenEvents        [1]message
	activation, token  interfaceTable
}

// init fills xdg-activation-v1's tables in place.
func init() {
	xdgActivation.activationRequests = [3]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("get_activation_token\x00", "n\x00"),
		makeMessage("activate\x00", "so\x00"),
	}
	xdgActivation.tokenRequests = [5]message{
		makeMessage("set_serial\x00", "uo\x00"),
		makeMessage("set_app_id\x00", "s\x00"),
		makeMessage("set_surface\x00", "o\x00"),
		makeMessage("commit\x00", "\x00"),
		makeMessage("destroy\x00", "\x00"),
	}
	xdgActivation.tokenEvents = [1]message{makeMessage("done\x00", "s\x00")}
	xdgActivation.activation = makeInterfaceTable("xdg_activation_v1\x00", 1, xdgActivation.activationRequests[:], nil)
	xdgActivation.token = makeInterfaceTable("xdg_activation_token_v1\x00", 1, xdgActivation.tokenRequests[:], xdgActivation.tokenEvents[:])
}

// init fills xdg-shell's tables in place.
func init() {
	xdgShell.wmBaseRequests = [4]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("create_positioner\x00", "n\x00"),
		makeMessage("get_xdg_surface\x00", "no\x00"),
		makeMessage("pong\x00", "u\x00"),
	}
	xdgShell.wmBaseEvents = [1]message{makeMessage("ping\x00", "u\x00")}
	xdgShell.surfaceRequests = [5]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("get_toplevel\x00", "n\x00"),
		makeMessage("get_popup\x00", "n?oo\x00"),
		makeMessage("set_window_geometry\x00", "iiii\x00"),
		makeMessage("ack_configure\x00", "u\x00"),
	}
	xdgShell.surfaceEvents = [1]message{makeMessage("configure\x00", "u\x00")}
	xdgShell.toplevelRequests = [14]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("set_parent\x00", "?o\x00"),
		makeMessage("set_title\x00", "s\x00"),
		makeMessage("set_app_id\x00", "s\x00"),
		makeMessage("show_window_menu\x00", "ouii\x00"),
		makeMessage("move\x00", "ou\x00"),
		makeMessage("resize\x00", "ouu\x00"),
		makeMessage("set_max_size\x00", "ii\x00"),
		makeMessage("set_min_size\x00", "ii\x00"),
		makeMessage("set_maximized\x00", "\x00"),
		makeMessage("unset_maximized\x00", "\x00"),
		makeMessage("set_fullscreen\x00", "?o\x00"),
		makeMessage("unset_fullscreen\x00", "\x00"),
		makeMessage("set_minimized\x00", "\x00"),
	}
	xdgShell.toplevelEvents = [4]message{
		makeMessage("configure\x00", "iia\x00"),
		makeMessage("close\x00", "\x00"),
		makeMessage("configure_bounds\x00", "4ii\x00"),
		makeMessage("wm_capabilities\x00", "5a\x00"),
	}
	xdgShell.wmBase = makeInterfaceTable("xdg_wm_base\x00", 6, xdgShell.wmBaseRequests[:], xdgShell.wmBaseEvents[:])
	xdgShell.surface = makeInterfaceTable("xdg_surface\x00", 6, xdgShell.surfaceRequests[:], xdgShell.surfaceEvents[:])
	xdgShell.toplevel = makeInterfaceTable("xdg_toplevel\x00", 6, xdgShell.toplevelRequests[:], xdgShell.toplevelEvents[:])
}

// takeAddress answers the address of s, a Go string literal ending in its
// own null, which the binary keeps in its read-only data for the program's
// life.
func takeAddress(s string) uintptr { return uintptr(unsafe.Pointer(unsafe.StringData(s))) }
