//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"
	"sync/atomic"
	"unsafe"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// buffer is wgpu-native's buffer at a gfx index, and its latest map, under
// the device's mutex. wgpu-native's GetMapState aborts, so the plugin keeps
// the map's state itself.
type buffer struct {
	handle wgpu.Buffer
	// mapping is the map begun last, until UnmapBuffer; nil when there is
	// none.
	mapping *bufferMap
}

// bufferMap is a map begun on a buffer, and how it ended once its callback
// ran.
type bufferMap struct {
	// key is the map's in maps while it is pending.
	key uintptr
	// status is zero while the map is pending, and then the status its
	// callback answered, stored after message, the callback's message.
	status  atomic.Uint32
	message string
}

// resolve records that the map ended with status and message.
func (m *bufferMap) resolve(status wgpu.MapAsyncStatus, message string) {
	m.message = message
	m.status.Store(uint32(status))
}

// CreateBuffer creates wgpu-native's buffer and stores it at buffer's index.
// A buffer mapped at its creation without MapWrite is mapped through a
// staging copy, so the bytes written into it land at the submit after its
// unmap, as a write does.
func (d *device) CreateBuffer(created gfx.Buffer, descriptor gfx.BufferDescriptor) error {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	c := &d.caller
	c.Reset()
	native := wgpu.New[wgpu.BufferDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.Usage = wgpu.BufferUsage(descriptor.Usage)
	native.Size = descriptor.Size
	if descriptor.MappedAtCreation {
		native.MappedAtCreation = 1
	}
	*d.buffers.Grow(created.Index()) = buffer{handle: c.DeviceCreateBuffer(d.handle, native)}
	return d.lossError()
}

// ReleaseBuffer releases the buffer stored at buffer's index, forgetting its
// pending map; wgpu-native keeps it until the submits using it finish.
func (d *device) ReleaseBuffer(released gfx.Buffer) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if slot := d.buffers.At(released.Index()); slot != nil {
		d.releaseBuffer(slot)
	}
}

// releaseBuffer releases the buffer in slot, if there is one, forgetting
// its pending map, and empties the slot, under the device's mutex.
func (d *device) releaseBuffer(slot *buffer) {
	if slot.handle == 0 {
		return
	}
	if slot.mapping != nil {
		maps.remove(slot.mapping.key)
	}
	d.caller.BufferRelease(slot.handle)
	*slot = buffer{}
}

// WriteBuffer writes data into the buffer stored at written's index at
// offset through wgpu-native's queue, which lands it before the next
// submit's commands. data is copied into the device's Caller's block first,
// which grows to hold the largest writes and keeps what it grew to.
func (d *device) WriteBuffer(written gfx.Buffer, offset uint64, data []byte) error {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	slot, err := d.storedBuffer(written)
	if err != nil {
		return err
	}
	c := &d.caller
	c.Reset()
	c.QueueWriteBuffer(d.queue, slot.handle, offset, c.Bytes(data), uintptr(len(data)))
	return d.lossError()
}

// MapBuffer begins wgpu-native's map of the buffer stored at mapped's index,
// whose callback runs inside a later poll or submit, or inside this call when
// wgpu-native refuses the map, and keeps it for MapStatus. The size is always
// passed, since wgpu-native v29.0.1.1's whole-map size is broken. A mode of
// neither reading nor writing answers an error: wgpu-native aborts on one.
func (d *device) MapBuffer(mapped gfx.Buffer, mode gfx.MapMode, offset, size uint64) error {
	if mode != gfx.MapModeRead && mode != gfx.MapModeWrite {
		return fmt.Errorf("wgpunative: mapping %v for %#x, neither reading nor writing", mapped, mode)
	}
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	slot, err := d.storedBuffer(mapped)
	if err != nil {
		return err
	}
	slot.mapping = &bufferMap{}
	slot.mapping.key = maps.add(slot.mapping)
	d.caller.Reset()
	d.caller.BufferMapAsync(slot.handle, wgpu.MapMode(mode), uintptr(offset), uintptr(size), wgpu.BufferMapCallbackInfo{
		Mode: wgpu.CallbackModeAllowSpontaneous, Callback: callbacks().bufferMap, Userdata1: slot.mapping.key,
	})
	return d.lossError()
}

// MapStatus answers how the latest map of the buffer stored at mapped's
// index stands, as its callback recorded: not ready while pending, ready
// once mapped, or the error wgpu-native failed it with.
func (d *device) MapStatus(mapped gfx.Buffer) (bool, error) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return false, gfx.ErrDeviceLost
	}
	slot, err := d.storedBuffer(mapped)
	if err != nil {
		return false, err
	}
	switch m := slot.mapping; {
	case m == nil:
		return false, fmt.Errorf("wgpunative: %v has no map begun", mapped)
	case m.status.Load() == 0:
		return false, nil
	case m.status.Load() != uint32(wgpu.MapAsyncStatusSuccess):
		return false, fmt.Errorf("wgpunative: mapping %v: %s", mapped, m.message)
	}
	return true, nil
}

// MappedRange answers wgpu-native's bytes of the range of the buffer stored
// at mapped's index, valid until its unmap. wgpu-native answers no bytes for
// a range it refuses, which answers an error: a buffer not mapped, a range
// outside its map, an offset not a multiple of 8 or a size not a multiple of
// 4. A size of wgpu-native's whole-map size answers an error before the
// call, since wgpu-native would take it for the rest of the map, longer than
// the bytes answered.
func (d *device) MappedRange(mapped gfx.Buffer, offset, size uint64) ([]byte, error) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return nil, gfx.ErrDeviceLost
	}
	slot, err := d.storedBuffer(mapped)
	if err != nil {
		return nil, err
	}
	if uintptr(size) == wgpu.WholeMapSize {
		return nil, fmt.Errorf("wgpunative: the range of %d bytes at %d of %v is wgpu-native's whole-map size", size, offset, mapped)
	}
	data := d.caller.BufferGetMappedRange(slot.handle, uintptr(offset), uintptr(size))
	if data == nil {
		return nil, fmt.Errorf("wgpunative: wgpu-native refused the range of %d bytes at %d of %v: the buffer is not mapped, the range is outside its map, or its offset is no multiple of 8 or its size of 4", size, offset, mapped)
	}
	return unsafe.Slice((*byte)(data), size), nil
}

// UnmapBuffer ends wgpu-native's map of the buffer stored at mapped's index,
// a pending one aborted, and forgets it.
func (d *device) UnmapBuffer(mapped gfx.Buffer) error {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	slot, err := d.storedBuffer(mapped)
	if err != nil {
		return err
	}
	if slot.mapping != nil {
		maps.remove(slot.mapping.key)
		slot.mapping = nil
	}
	d.caller.BufferUnmap(slot.handle)
	return d.lossError()
}

// storedBuffer answers the slot of the buffer stored at handle's index, or an
// error when it holds none, under the device's mutex.
func (d *device) storedBuffer(handle gfx.Buffer) (*buffer, error) {
	if slot := d.buffers.At(handle.Index()); slot != nil && slot.handle != 0 {
		return slot, nil
	}
	return nil, fmt.Errorf("wgpunative: %v holds no buffer", handle)
}
