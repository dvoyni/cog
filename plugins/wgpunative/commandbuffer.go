//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// commandBuffer is a finished wgpu-native command buffer of device, as gfx's,
// which Submit releases once submitted, or left out.
type commandBuffer struct {
	device *device
	handle wgpu.CommandBuffer
	// used is every buffer its commands use.
	used usedBuffers
	// invalid is set when wgpu-native reported an error finishing it: a
	// submit of it aborts.
	invalid bool
}

// Release releases a command buffer that will not be submitted.
func (b commandBuffer) Release() {
	b.device.mutex.Lock()
	defer b.device.mutex.Unlock()
	b.device.caller.CommandBufferRelease(b.handle)
}

// usedBuffer is a buffer a command uses: its handle, and wgpu-native's buffer
// stored at its index when the command was recorded.
type usedBuffer struct {
	handle gfx.Buffer
	native wgpu.Buffer
}

// usedBuffers are the buffers an encoder's commands use: those they name, and
// those of the bind groups they set.
type usedBuffers struct {
	buffers []usedBuffer
	groups  []usedGroup
}

// usedGroup is a bind group a command sets, and the buffers it binds.
type usedGroup struct {
	handle  gfx.BindGroup
	buffers []usedBuffer
}

// add adds used, unless the buffer added last is it.
func (u *usedBuffers) add(used usedBuffer) {
	if n := len(u.buffers); n == 0 || u.buffers[n-1] != used {
		u.buffers = append(u.buffers, used)
	}
}

// addGroup adds the buffers group binds, unless it binds none or is the
// group added last.
func (u *usedBuffers) addGroup(group gfx.BindGroup, buffers []usedBuffer) {
	if n := len(u.groups); len(buffers) > 0 && (n == 0 || u.groups[n-1].handle != group) {
		u.groups = append(u.groups, usedGroup{handle: group, buffers: buffers})
	}
}

// mapped answers a buffer used that is mapped, or its map pending, on
// device, under its mutex, and whether there is one: a submit of commands
// using it aborts. A buffer released since, its index holding another, is
// not.
func (u *usedBuffers) mapped(d *device) (gfx.Buffer, bool) {
	held := func(used usedBuffer) bool {
		slot := d.buffers.At(used.handle.Index())
		return slot != nil && slot.handle == used.native && slot.mapping.held()
	}
	for _, used := range u.buffers {
		if held(used) {
			return used.handle, true
		}
	}
	for _, group := range u.groups {
		for _, used := range group.buffers {
			if held(used) {
				return used.handle, true
			}
		}
	}
	return gfx.Buffer{}, false
}
