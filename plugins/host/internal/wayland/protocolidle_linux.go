//go:build amd64 || arm64

package wayland

import "unsafe"

// The requests the package sends of idle-inhibit-unstable-v1, as its XML
// numbers them.
const (
	idleInhibitManagerDestroy         = 0
	idleInhibitManagerCreateInhibitor = 1
	idleInhibitorDestroy              = 0
)

// The idle-inhibit-unstable-v1 interfaces, built in Go at version 1 as
// xdg-shell's are: they have no events.
var (
	IdleInhibitManagerInterface = Interface(uintptr(unsafe.Pointer(&idleInhibit.manager)))
	IdleInhibitorInterface      = Interface(uintptr(unsafe.Pointer(&idleInhibit.inhibitor)))
)

// idleInhibit holds idle-inhibit's tables, as xdgShell holds xdg-shell's.
var idleInhibit struct {
	managerRequests    [2]message
	inhibitorRequests  [1]message
	manager, inhibitor interfaceTable
}

// init fills idle-inhibit's tables in place.
func init() {
	tables := &idleInhibit
	tables.managerRequests = [2]message{makeMessage("destroy\x00", "\x00"), makeMessage("create_inhibitor\x00", "no\x00")}
	tables.inhibitorRequests = [1]message{makeMessage("destroy\x00", "\x00")}
	tables.manager = makeInterfaceTable("zwp_idle_inhibit_manager_v1\x00", 1, tables.managerRequests[:], nil)
	tables.inhibitor = makeInterfaceTable("zwp_idle_inhibitor_v1\x00", 1, tables.inhibitorRequests[:], nil)
}

// CreateIdleInhibitor asks manager to keep the screen from blanking,
// locking or showing its screensaver while surface is visible, and answers
// the zwp_idle_inhibitor_v1, whose destroy lets it idle again.
func CreateIdleInhibitor(manager, surface Proxy) Proxy {
	requestArguments[0] = 0
	requestArguments[1] = uint64(surface)
	return marshal(manager, idleInhibitManagerCreateInhibitor, IdleInhibitorInterface, Version(manager))
}

// DestroyIdleInhibitor destroys inhibitor, before its surface.
func DestroyIdleInhibitor(inhibitor Proxy) { destroy(inhibitor, idleInhibitorDestroy) }

// DestroyIdleInhibitManager destroys manager.
func DestroyIdleInhibitManager(manager Proxy) { destroy(manager, idleInhibitManagerDestroy) }
