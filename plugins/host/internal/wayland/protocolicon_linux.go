//go:build amd64 || arm64

package wayland

import "unsafe"

// The requests the package sends of xdg-toplevel-icon-v1, a toplevel's
// icon, and of the core's wl_shm, wl_shm_pool and wl_buffer, which hold its
// pixels, as the protocols' XML numbers them.
const (
	shmCreatePool       = 0
	shmPoolCreateBuffer = 0
	shmPoolDestroy      = 1
	bufferDestroy       = 0
	// ShmFormatARGB8888 is wl_shm.format's 32-bit ARGB, premultiplied, in a
	// little-endian uint32, which every compositor takes.
	ShmFormatARGB8888 = 0

	toplevelIconManagerDestroy    = 0
	toplevelIconManagerCreateIcon = 1
	toplevelIconManagerSetIcon    = 2
	toplevelIconDestroy           = 0
	toplevelIconAddBuffer         = 2
)

// The xdg-toplevel-icon-v1 interfaces, built in Go at version 1 as
// xdg-shell's are: their events carry no object.
var (
	ToplevelIconManagerInterface = Interface(uintptr(unsafe.Pointer(&toplevelIcon.manager)))
	ToplevelIconInterface        = Interface(uintptr(unsafe.Pointer(&toplevelIcon.icon)))
)

// toplevelIcon holds xdg-toplevel-icon-v1's tables, as xdgShell holds
// xdg-shell's.
var toplevelIcon struct {
	managerRequests [3]message
	managerEvents   [2]message
	iconRequests    [3]message
	manager, icon   interfaceTable
}

// init fills xdg-toplevel-icon-v1's tables in place.
func init() {
	p := &toplevelIcon
	p.managerRequests = [3]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("create_icon\x00", "n\x00"),
		makeMessage("set_icon\x00", "o?o\x00"),
	}
	p.managerEvents = [2]message{makeMessage("icon_size\x00", "i\x00"), makeMessage("done\x00", "\x00")}
	p.iconRequests = [3]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("set_name\x00", "s\x00"),
		makeMessage("add_buffer\x00", "oi\x00"),
	}
	p.manager = makeInterfaceTable("xdg_toplevel_icon_manager_v1\x00", 1, p.managerRequests[:], p.managerEvents[:])
	p.icon = makeInterfaceTable("xdg_toplevel_icon_v1\x00", 1, p.iconRequests[:], nil)
}

// CreateShmPool asks shm, a wl_shm, for a wl_shm_pool of the size bytes of
// the shared memory file fd, which libwayland duplicates as it sends it, and
// answers it.
func CreateShmPool(shm Proxy, fd int, size int32) Proxy {
	requestArguments[0] = 0
	requestArguments[1] = uint64(uint32(fd))
	requestArguments[2] = uint64(uint32(size))
	return marshal(shm, shmCreatePool, ShmPoolInterface, Version(shm))
}

// CreateBuffer asks pool for a wl_buffer of width by height pixels of
// format, one of the ShmFormat constants, offset bytes into the pool and
// stride bytes a row, and answers it.
func CreateBuffer(pool Proxy, offset, width, height, stride int32, format uint32) Proxy {
	requestArguments[0] = 0
	requestArguments[1] = uint64(uint32(offset))
	requestArguments[2] = uint64(uint32(width))
	requestArguments[3] = uint64(uint32(height))
	requestArguments[4] = uint64(uint32(stride))
	requestArguments[5] = uint64(format)
	return marshal(pool, shmPoolCreateBuffer, BufferInterface, Version(pool))
}

// DestroyShmPool destroys pool, whose buffers keep its memory.
func DestroyShmPool(pool Proxy) { destroy(pool, shmPoolDestroy) }

// DestroyBuffer destroys buffer.
func DestroyBuffer(buffer Proxy) { destroy(buffer, bufferDestroy) }

// CreateToplevelIcon asks manager for a new xdg_toplevel_icon_v1, and
// answers it.
func CreateToplevelIcon(manager Proxy) Proxy {
	requestArguments[0] = 0
	return marshal(manager, toplevelIconManagerCreateIcon, ToplevelIconInterface, Version(manager))
}

// AddToplevelIconBuffer adds buffer, a square wl_buffer of wl_shm, to icon
// at scale, before the icon is set on any toplevel. The buffer lives as
// long as the icon does, its pixels unchanged.
func AddToplevelIconBuffer(icon, buffer Proxy, scale int32) {
	requestArguments[0] = uint64(buffer)
	requestArguments[1] = uint64(uint32(scale))
	marshal(icon, toplevelIconAddBuffer, 0, 0)
}

// SetToplevelIcon sets icon on toplevel from its surface's next commit,
// after which the icon takes no buffer more.
func SetToplevelIcon(manager, toplevel, icon Proxy) {
	requestArguments[0] = uint64(toplevel)
	requestArguments[1] = uint64(icon)
	marshal(manager, toplevelIconManagerSetIcon, 0, 0)
}

// DestroyToplevelIcon destroys icon, which the toplevels it was set on
// keep.
func DestroyToplevelIcon(icon Proxy) { destroy(icon, toplevelIconDestroy) }

// DestroyToplevelIconManager destroys manager.
func DestroyToplevelIconManager(manager Proxy) { destroy(manager, toplevelIconManagerDestroy) }
