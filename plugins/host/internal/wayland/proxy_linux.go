//go:build amd64 || arm64

package wayland

import (
	"unsafe"

	"github.com/ebitengine/purego"
)

// Proxy is a wl_proxy*: an object of the protocol on the client's side. The
// zero Proxy is none.
type Proxy uintptr

// maxCallArguments is the most arguments a function of libwayland's the
// package calls takes.
const maxCallArguments = 5

// callArguments is the argument slice every call passes purego.SyscallN,
// reused, so that a call allocates none. Every argument is an integer or a
// pointer, which SyscallN passes alike on every target the package builds
// for.
var callArguments [maxCallArguments]uintptr

// requestArguments is the wl_argument array every request passes, reused: a
// union of 8 bytes per argument, an int32 or uint32 in its low half, as many
// as the most a request the package sends takes, lock_pointer's and
// warp_pointer's 5.
var requestArguments [5]uint64

// requestArgumentsAddress is requestArguments' address, which nothing moves.
var requestArgumentsAddress = uintptr(unsafe.Pointer(&requestArguments))

// textBuffer holds the C string a request passes, copied in and
// null-terminated: libwayland copies a string into its own buffer as it
// marshals it, so each request takes it from its start again.
var textBuffer []byte

// Version answers the version proxy was made at.
func Version(proxy Proxy) uint32 {
	callArguments[0] = uintptr(proxy)
	return uint32(call(proxyGetVersion, 1))
}

// Destroy destroys proxy on the client's side alone, as an object with no
// destructor request is destroyed: wl_registry and wl_compositor.
func Destroy(proxy Proxy) {
	callArguments[0] = uintptr(proxy)
	call(proxyDestroy, 1)
}

// Listen has the dispatcher buffer proxy's events, each with tag, which the
// owner tells its objects apart by. tag is never dereferenced, and is not 0.
func Listen(proxy Proxy, tag uintptr) {
	callArguments[0] = uintptr(proxy)
	callArguments[1] = dispatcher
	callArguments[2] = tag
	callArguments[3] = 0
	call(proxyAddDispatcher, 4)
}

// Bind binds the global registry announced as name to a new object of iface
// at version, and answers it.
func Bind(registry Proxy, name uint32, iface Interface, version uint32) Proxy {
	requestArguments[0] = uint64(name)
	requestArguments[1] = uint64(iface.readTable().name)
	requestArguments[2] = uint64(version)
	requestArguments[3] = 0
	return marshal(registry, registryBind, iface, version)
}

// GetPointer asks seat for its wl_pointer, at seat's version, and answers
// it.
func GetPointer(seat Proxy) Proxy {
	version := Version(seat)
	requestArguments[0] = 0
	return marshal(seat, seatGetPointer, PointerInterface, version)
}

// ReleasePointer destroys pointer, through its release request from its
// version 3, which has one.
func ReleasePointer(pointer Proxy) {
	if Version(pointer) >= 3 {
		destroy(pointer, pointerRelease)
		return
	}
	Destroy(pointer)
}

// GetKeyboard asks seat for its wl_keyboard, at seat's version, and answers
// it.
func GetKeyboard(seat Proxy) Proxy {
	version := Version(seat)
	requestArguments[0] = 0
	return marshal(seat, seatGetKeyboard, KeyboardInterface, version)
}

// ReleaseKeyboard destroys keyboard, through its release request from its
// version 3, which has one.
func ReleaseKeyboard(keyboard Proxy) {
	if Version(keyboard) >= 3 {
		destroy(keyboard, keyboardRelease)
		return
	}
	Destroy(keyboard)
}

// ReleaseSeat destroys seat, through its release request from its version
// 5, which has one, once its devices were released.
func ReleaseSeat(seat Proxy) {
	if Version(seat) >= 5 {
		destroy(seat, seatRelease)
		return
	}
	Destroy(seat)
}

// CreateSurface asks compositor for a new wl_surface, and answers it.
func CreateSurface(compositor Proxy) Proxy {
	version := Version(compositor)
	requestArguments[0] = 0
	return marshal(compositor, compositorCreateSurface, SurfaceInterface, version)
}

// DetachBuffer attaches no buffer to surface, which its next commit unmaps.
func DetachBuffer(surface Proxy) {
	requestArguments[0] = 0
	requestArguments[1] = 0
	requestArguments[2] = 0
	marshal(surface, surfaceAttach, 0, 0)
}

// Commit commits surface's pending state.
func Commit(surface Proxy) { marshal(surface, surfaceCommit, 0, 0) }

// DestroySurface destroys surface.
func DestroySurface(surface Proxy) { destroy(surface, surfaceDestroy) }

// GetXDGSurface asks wmBase for the xdg_surface of surface, and answers it.
func GetXDGSurface(wmBase, surface Proxy) Proxy {
	version := Version(wmBase)
	requestArguments[0] = 0
	requestArguments[1] = uint64(surface)
	return marshal(wmBase, wmBaseGetXDGSurface, XDGSurfaceInterface, version)
}

// Pong answers wmBase's ping of serial.
func Pong(wmBase Proxy, serial uint32) {
	requestArguments[0] = uint64(serial)
	marshal(wmBase, wmBasePong, 0, 0)
}

// DestroyWMBase destroys wmBase.
func DestroyWMBase(wmBase Proxy) { destroy(wmBase, wmBaseDestroy) }

// GetToplevel gives xdgSurface's surface the toplevel role, and answers its
// xdg_toplevel.
func GetToplevel(xdgSurface Proxy) Proxy {
	version := Version(xdgSurface)
	requestArguments[0] = 0
	return marshal(xdgSurface, xdgSurfaceGetToplevel, ToplevelInterface, version)
}

// AckConfigure acknowledges xdgSurface's configure of serial.
func AckConfigure(xdgSurface Proxy, serial uint32) {
	requestArguments[0] = uint64(serial)
	marshal(xdgSurface, xdgSurfaceAckConfigure, 0, 0)
}

// DestroyXDGSurface destroys xdgSurface, whose role was destroyed before.
func DestroyXDGSurface(xdgSurface Proxy) { destroy(xdgSurface, xdgSurfaceDestroy) }

// SetTitle sets toplevel's title.
func SetTitle(toplevel Proxy, title string) {
	requestArguments[0] = uint64(copyText(title))
	marshal(toplevel, toplevelSetTitle, 0, 0)
}

// SetAppID sets toplevel's app ID, which names the application the
// compositor groups it with.
func SetAppID(toplevel Proxy, appID string) {
	requestArguments[0] = uint64(copyText(appID))
	marshal(toplevel, toplevelSetAppID, 0, 0)
}

// SetFullscreen asks for toplevel fullscreen, on the output the compositor
// picks.
func SetFullscreen(toplevel Proxy) {
	requestArguments[0] = 0
	marshal(toplevel, toplevelSetFullscreen, 0, 0)
}

// UnsetFullscreen asks for toplevel out of fullscreen.
func UnsetFullscreen(toplevel Proxy) { marshal(toplevel, toplevelUnsetFullscreen, 0, 0) }

// DestroyToplevel destroys toplevel.
func DestroyToplevel(toplevel Proxy) { destroy(toplevel, toplevelDestroy) }

// GetActivationToken asks activation for a new xdg_activation_token_v1,
// and answers it, to be committed once set.
func GetActivationToken(activation Proxy) Proxy {
	version := Version(activation)
	requestArguments[0] = 0
	return marshal(activation, activationGetActivationToken, ActivationTokenInterface, version)
}

// CommitActivationToken asks the compositor for token's string, which its
// done event carries.
func CommitActivationToken(token Proxy) { marshal(token, activationTokenCommit, 0, 0) }

// DestroyActivationToken destroys token.
func DestroyActivationToken(token Proxy) { destroy(token, activationTokenDestroy) }

// Activate asks activation to activate surface's toplevel with token, a
// token's string as its done event or XDG_ACTIVATION_TOKEN carries it.
func Activate[T string | []byte](activation Proxy, token T, surface Proxy) {
	requestArguments[0] = uint64(copyText(token))
	requestArguments[1] = uint64(surface)
	marshal(activation, activationActivate, 0, 0)
}

// DestroyActivation destroys activation.
func DestroyActivation(activation Proxy) { destroy(activation, activationDestroy) }

// call calls fn with the first n of callArguments, and answers what it
// returns in its first integer register.
func call(fn uintptr, n int) uintptr {
	r, _, _ := purego.SyscallN(fn, callArguments[:n]...)
	return r
}

// marshal sends proxy's request opcode with requestArguments, making the
// object of iface at version it creates, unless iface is 0, and answers it.
func marshal(proxy Proxy, opcode uint32, iface Interface, version uint32) Proxy {
	callArguments[0] = uintptr(proxy)
	callArguments[1] = uintptr(opcode)
	callArguments[2] = requestArgumentsAddress
	callArguments[3] = uintptr(iface)
	callArguments[4] = uintptr(version)
	return Proxy(call(proxyMarshalArrayConstructorVersioned, 5))
}

// destroy sends proxy's destructor, the request opcode with no argument,
// and destroys it.
func destroy(proxy Proxy, opcode uint32) {
	marshal(proxy, opcode, 0, 0)
	Destroy(proxy)
}

// copyText answers the address of a null-terminated copy of s in
// textBuffer.
func copyText[T string | []byte](s T) uintptr {
	if len(s)+1 > len(textBuffer) {
		textBuffer = make([]byte, max(256, 2*len(textBuffer), len(s)+1))
	}
	copy(textBuffer, s)
	textBuffer[len(s)] = 0
	return uintptr(unsafe.Pointer(&textBuffer[0]))
}
