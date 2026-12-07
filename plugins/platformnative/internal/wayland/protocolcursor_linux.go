//go:build amd64 || arm64

package wayland

import (
	"math"
	"unsafe"
)

// What the package's users read of the cursor's protocols, cursor-shape-v1,
// pointer-constraints-unstable-v1, relative-pointer-unstable-v1 and
// pointer-warp-v1, and the requests the package sends of them and of the
// core's wl_pointer and wl_surface for a cursor, as the protocols' XML
// numbers them.
const (
	pointerSetCursor = 0
	surfaceDamage    = 2

	cursorShapeManagerDestroy    = 0
	cursorShapeManagerGetPointer = 1
	cursorShapeDeviceDestroy     = 0
	cursorShapeDeviceSetShape    = 1

	pointerConstraintsDestroy          = 0
	pointerConstraintsLockPointer      = 1
	pointerConstraintsConfinePointer   = 2
	lockedPointerDestroy               = 0
	lockedPointerSetCursorPositionHint = 1
	confinedPointerDestroy             = 0
	// The events of zwp_locked_pointer_v1 and zwp_confined_pointer_v1,
	// which number them alike: locked or confined as the constraint takes
	// effect, and unlocked or unconfined as it leaves it.
	ConstraintActivated   = 0
	ConstraintDeactivated = 1
	// The lifetimes of a constraint: one-shot, lifted for good once it
	// leaves effect, and persistent, which takes effect again whenever the
	// compositor lets it.
	constraintOneShot    = 1
	constraintPersistent = 2

	relativePointerManagerDestroy = 0
	relativePointerManagerGet     = 1
	relativePointerDestroy        = 0
	// RelativePointerMotion is zwp_relative_pointer_v1's event, the mouse's
	// motion, its unaccelerated deltas its last two arguments.
	RelativePointerMotion = 0

	pointerWarpDestroy     = 0
	pointerWarpWarpPointer = 1
)

// The shapes of cursor-shape-v1's wp_cursor_shape_device_v1 platform's
// cursor shapes are, as its XML numbers them.
const (
	CursorShapeDefault            = 1
	CursorShapePointer            = 4
	CursorShapeWait               = 6
	CursorShapeCrosshair          = 8
	CursorShapeText               = 9
	CursorShapeMove               = 13
	CursorShapeNotAllowed         = 15
	CursorShapeEastWest           = 26
	CursorShapeNorthSouth         = 27
	CursorShapeNortheastSouthwest = 28
	CursorShapeNorthwestSoutheast = 29
)

// The cursor-shape-v1, pointer-constraints-unstable-v1,
// relative-pointer-unstable-v1 and pointer-warp-v1 interfaces, built in Go
// at version 1 as xdg-shell's are: their events carry no object.
var (
	CursorShapeManagerInterface     = Interface(uintptr(unsafe.Pointer(&cursorProtocols.shapeManager)))
	CursorShapeDeviceInterface      = Interface(uintptr(unsafe.Pointer(&cursorProtocols.shapeDevice)))
	PointerConstraintsInterface     = Interface(uintptr(unsafe.Pointer(&cursorProtocols.constraints)))
	LockedPointerInterface          = Interface(uintptr(unsafe.Pointer(&cursorProtocols.locked)))
	ConfinedPointerInterface        = Interface(uintptr(unsafe.Pointer(&cursorProtocols.confined)))
	RelativePointerManagerInterface = Interface(uintptr(unsafe.Pointer(&cursorProtocols.relativeManager)))
	RelativePointerInterface        = Interface(uintptr(unsafe.Pointer(&cursorProtocols.relative)))
	PointerWarpInterface            = Interface(uintptr(unsafe.Pointer(&cursorProtocols.warp)))
)

// cursorProtocols holds the tables of the protocols the cursor is shown,
// held and moved through, as xdgShell holds xdg-shell's.
var cursorProtocols struct {
	shapeManagerRequests    [3]message
	shapeDeviceRequests     [2]message
	constraintsRequests     [3]message
	lockedRequests          [3]message
	lockedEvents            [2]message
	confinedRequests        [2]message
	confinedEvents          [2]message
	relativeManagerRequests [2]message
	relativeRequests        [1]message
	relativeEvents          [1]message
	warpRequests            [2]message

	shapeManager, shapeDevice, constraints, locked, confined, relativeManager, relative, warp interfaceTable
}

// init fills the tables in place.
func init() {
	p := &cursorProtocols
	p.shapeManagerRequests = [3]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("get_pointer\x00", "no\x00"),
		makeMessage("get_tablet_tool_v2\x00", "no\x00"),
	}
	p.shapeDeviceRequests = [2]message{makeMessage("destroy\x00", "\x00"), makeMessage("set_shape\x00", "uu\x00")}
	p.constraintsRequests = [3]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("lock_pointer\x00", "noo?ou\x00"),
		makeMessage("confine_pointer\x00", "noo?ou\x00"),
	}
	p.lockedRequests = [3]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("set_cursor_position_hint\x00", "ff\x00"),
		makeMessage("set_region\x00", "?o\x00"),
	}
	p.lockedEvents = [2]message{makeMessage("locked\x00", "\x00"), makeMessage("unlocked\x00", "\x00")}
	p.confinedRequests = [2]message{makeMessage("destroy\x00", "\x00"), makeMessage("set_region\x00", "?o\x00")}
	p.confinedEvents = [2]message{makeMessage("confined\x00", "\x00"), makeMessage("unconfined\x00", "\x00")}
	p.relativeManagerRequests = [2]message{makeMessage("destroy\x00", "\x00"), makeMessage("get_relative_pointer\x00", "no\x00")}
	p.relativeRequests = [1]message{makeMessage("destroy\x00", "\x00")}
	p.relativeEvents = [1]message{makeMessage("relative_motion\x00", "uuffff\x00")}
	p.warpRequests = [2]message{makeMessage("destroy\x00", "\x00"), makeMessage("warp_pointer\x00", "ooffu\x00")}
	p.shapeManager = makeInterfaceTable("wp_cursor_shape_manager_v1\x00", 1, p.shapeManagerRequests[:], nil)
	p.shapeDevice = makeInterfaceTable("wp_cursor_shape_device_v1\x00", 1, p.shapeDeviceRequests[:], nil)
	p.constraints = makeInterfaceTable("zwp_pointer_constraints_v1\x00", 1, p.constraintsRequests[:], nil)
	p.locked = makeInterfaceTable("zwp_locked_pointer_v1\x00", 1, p.lockedRequests[:], p.lockedEvents[:])
	p.confined = makeInterfaceTable("zwp_confined_pointer_v1\x00", 1, p.confinedRequests[:], p.confinedEvents[:])
	p.relativeManager = makeInterfaceTable("zwp_relative_pointer_manager_v1\x00", 1, p.relativeManagerRequests[:], nil)
	p.relative = makeInterfaceTable("zwp_relative_pointer_v1\x00", 1, p.relativeRequests[:], p.relativeEvents[:])
	p.warp = makeInterfaceTable("wp_pointer_warp_v1\x00", 1, p.warpRequests[:], nil)
}

// SetCursor shows surface as the cursor while the pointer is over the
// client's surface it entered with serial, its hotspot at hotspotX and
// hotspotY in surface coordinates, or no cursor where surface is 0.
func SetCursor(pointer Proxy, serial uint32, surface Proxy, hotspotX, hotspotY int32) {
	requestArguments[0] = uint64(serial)
	requestArguments[1] = uint64(surface)
	requestArguments[2] = uint64(uint32(hotspotX))
	requestArguments[3] = uint64(uint32(hotspotY))
	marshal(pointer, pointerSetCursor, 0, 0)
}

// AttachBuffer attaches buffer to surface from its next commit, at its
// origin.
func AttachBuffer(surface, buffer Proxy) {
	requestArguments[0] = uint64(buffer)
	requestArguments[1] = 0
	requestArguments[2] = 0
	marshal(surface, surfaceAttach, 0, 0)
}

// Damage marks surface's top-left width by height, in surface coordinates,
// as changed from its next commit.
func Damage(surface Proxy, width, height int32) {
	requestArguments[0] = 0
	requestArguments[1] = 0
	requestArguments[2] = uint64(uint32(width))
	requestArguments[3] = uint64(uint32(height))
	marshal(surface, surfaceDamage, 0, 0)
}

// GetCursorShapeDevice asks manager for the wp_cursor_shape_device_v1 of
// pointer, which sets its cursor by shape, and answers it.
func GetCursorShapeDevice(manager, pointer Proxy) Proxy {
	requestArguments[0] = 0
	requestArguments[1] = uint64(pointer)
	return marshal(manager, cursorShapeManagerGetPointer, CursorShapeDeviceInterface, Version(manager))
}

// SetCursorShape shows the cursor of shape, one of the CursorShape
// constants, while the pointer of device is over the client's surface it
// entered with serial.
func SetCursorShape(device Proxy, serial, shape uint32) {
	requestArguments[0] = uint64(serial)
	requestArguments[1] = uint64(shape)
	marshal(device, cursorShapeDeviceSetShape, 0, 0)
}

// DestroyCursorShapeDevice destroys device, before its pointer.
func DestroyCursorShapeDevice(device Proxy) { destroy(device, cursorShapeDeviceDestroy) }

// DestroyCursorShapeManager destroys manager.
func DestroyCursorShapeManager(manager Proxy) { destroy(manager, cursorShapeManagerDestroy) }

// LockPointer asks constraints to lock pointer in place over surface,
// anywhere on it, once and for good where oneShot is true, and otherwise
// whenever the compositor lets it, and answers the zwp_locked_pointer_v1,
// which tells as the lock takes and leaves effect. A surface takes one
// constraint of a pointer at a time.
func LockPointer(constraints, surface, pointer Proxy, oneShot bool) Proxy {
	return constrainPointer(constraints, pointerConstraintsLockPointer, LockedPointerInterface, surface, pointer, oneShot)
}

// ConfinePointer asks constraints to confine pointer to surface, whenever
// the compositor lets it, and answers the zwp_confined_pointer_v1, which
// tells as the confinement takes and leaves effect.
func ConfinePointer(constraints, surface, pointer Proxy) Proxy {
	return constrainPointer(constraints, pointerConstraintsConfinePointer, ConfinedPointerInterface, surface, pointer, false)
}

// SetCursorPositionHint tells the compositor where over lock's surface the
// cursor is, in surface coordinates, from the surface's next commit, which
// it may warp the pointer to as the lock leaves effect.
func SetCursorPositionHint(lock Proxy, x, y float32) {
	requestArguments[0] = makeFixed(x)
	requestArguments[1] = makeFixed(y)
	marshal(lock, lockedPointerSetCursorPositionHint, 0, 0)
}

// DestroyLockedPointer destroys lock, which lifts it.
func DestroyLockedPointer(lock Proxy) { destroy(lock, lockedPointerDestroy) }

// DestroyConfinedPointer destroys confinement, which lifts it.
func DestroyConfinedPointer(confinement Proxy) { destroy(confinement, confinedPointerDestroy) }

// DestroyPointerConstraints destroys constraints.
func DestroyPointerConstraints(constraints Proxy) { destroy(constraints, pointerConstraintsDestroy) }

// GetRelativePointer asks manager for the zwp_relative_pointer_v1 of
// pointer, which tells the mouse's motion, and answers it.
func GetRelativePointer(manager, pointer Proxy) Proxy {
	requestArguments[0] = 0
	requestArguments[1] = uint64(pointer)
	return marshal(manager, relativePointerManagerGet, RelativePointerInterface, Version(manager))
}

// DestroyRelativePointer destroys relative, before its pointer.
func DestroyRelativePointer(relative Proxy) { destroy(relative, relativePointerDestroy) }

// DestroyRelativePointerManager destroys manager.
func DestroyRelativePointerManager(manager Proxy) {
	destroy(manager, relativePointerManagerDestroy)
}

// WarpPointer asks warp to move pointer to x and y over surface, in surface
// coordinates, which the compositor does while the pointer is over the
// surface it entered with serial.
func WarpPointer(warp, surface, pointer Proxy, x, y float32, serial uint32) {
	requestArguments[0] = uint64(surface)
	requestArguments[1] = uint64(pointer)
	requestArguments[2] = makeFixed(x)
	requestArguments[3] = makeFixed(y)
	requestArguments[4] = uint64(serial)
	marshal(warp, pointerWarpWarpPointer, 0, 0)
}

// DestroyPointerWarp destroys warp.
func DestroyPointerWarp(warp Proxy) { destroy(warp, pointerWarpDestroy) }

// constrainPointer sends constraints' request opcode, lock_pointer or
// confine_pointer, of pointer over all of surface, and answers the
// constraint of iface it makes.
func constrainPointer(constraints Proxy, opcode uint32, iface Interface, surface, pointer Proxy, oneShot bool) Proxy {
	lifetime := uint64(constraintPersistent)
	if oneShot {
		lifetime = constraintOneShot
	}
	requestArguments[0] = 0
	requestArguments[1] = uint64(surface)
	requestArguments[2] = uint64(pointer)
	requestArguments[3] = 0
	requestArguments[4] = lifetime
	return marshal(constraints, opcode, iface, Version(constraints))
}

// makeFixed answers v as a wl_fixed_t argument, of 8 fractional bits.
func makeFixed(v float32) uint64 { return uint64(uint32(int32(math.Round(float64(v) * 256)))) }
