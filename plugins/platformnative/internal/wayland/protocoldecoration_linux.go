//go:build amd64 || arm64

package wayland

import "unsafe"

// What the package's users read of xdg-decoration, and the requests the
// package sends of it, as the protocol's XML numbers them.
const (
	decorationManagerDestroy               = 0
	decorationManagerGetToplevelDecoration = 1

	toplevelDecorationDestroy = 0
	toplevelDecorationSetMode = 1
	// ToplevelDecorationConfigure is zxdg_toplevel_decoration_v1's event,
	// the mode the compositor decorates the toplevel in from its
	// xdg_surface's configure.
	ToplevelDecorationConfigure = 0

	// The modes of zxdg_toplevel_decoration_v1.mode: the client draws the
	// toplevel's decorations, or the compositor does.
	DecorationModeClientSide = 1
	DecorationModeServerSide = 2
)

// The xdg-decoration-unstable-v1 interfaces, built in Go at version 1 as
// xdg-shell's are.
var (
	DecorationManagerInterface  = Interface(uintptr(unsafe.Pointer(&xdgDecoration.manager)))
	ToplevelDecorationInterface = Interface(uintptr(unsafe.Pointer(&xdgDecoration.toplevel)))
)

// xdgDecoration holds xdg-decoration's tables, as xdgShell holds
// xdg-shell's.
var xdgDecoration struct {
	managerRequests   [2]message
	toplevelRequests  [3]message
	toplevelEvents    [1]message
	manager, toplevel interfaceTable
}

// init fills xdg-decoration's tables in place.
func init() {
	d := &xdgDecoration
	d.managerRequests = [2]message{makeMessage("destroy\x00", "\x00"), makeMessage("get_toplevel_decoration\x00", "no\x00")}
	d.toplevelRequests = [3]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("set_mode\x00", "u\x00"),
		makeMessage("unset_mode\x00", "\x00"),
	}
	d.toplevelEvents = [1]message{makeMessage("configure\x00", "u\x00")}
	d.manager = makeInterfaceTable("zxdg_decoration_manager_v1\x00", 1, d.managerRequests[:], nil)
	d.toplevel = makeInterfaceTable("zxdg_toplevel_decoration_v1\x00", 1, d.toplevelRequests[:], d.toplevelEvents[:])
}

// GetToplevelDecoration asks manager for the zxdg_toplevel_decoration_v1 of
// toplevel, which must have had no buffer committed yet, and answers it.
func GetToplevelDecoration(manager, toplevel Proxy) Proxy {
	requestArguments[0] = 0
	requestArguments[1] = uint64(toplevel)
	return marshal(manager, decorationManagerGetToplevelDecoration, ToplevelDecorationInterface, Version(manager))
}

// SetDecorationMode asks the compositor to decorate decoration's toplevel in
// mode, which its next configure answers with the mode it grants.
func SetDecorationMode(decoration Proxy, mode uint32) {
	requestArguments[0] = uint64(mode)
	marshal(decoration, toplevelDecorationSetMode, 0, 0)
}

// DestroyToplevelDecoration destroys decoration, before its toplevel.
func DestroyToplevelDecoration(decoration Proxy) { destroy(decoration, toplevelDecorationDestroy) }

// DestroyDecorationManager destroys manager.
func DestroyDecorationManager(manager Proxy) { destroy(manager, decorationManagerDestroy) }
