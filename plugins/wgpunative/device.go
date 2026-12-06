//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"
	"sync"
	"sync/atomic"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/kernel/container"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// The tickets of cog that build the methods of gfx's backend this plugin does
// not build yet, which unbuilt names.
const (
	surfacesTicket  = 1244
	pipelinesTicket = 1246
	encodersTicket  = 1247
)

// device is wgpu-native's device and queue as gfx's backend device. A method
// not built yet answers an error naming the ticket that builds it, and does
// nothing where it answers no error.
type device struct {
	handle wgpu.Device
	queue  wgpu.Queue
	// key is the device's in devices, which its callbacks' userdata carries.
	key uintptr
	// logger is the kernel's, which the device's uncaptured errors go to.
	logger *kernel.Logger
	// mutex is held by every call the device makes, through caller, since
	// gfx calls the device from any worker, several at once.
	mutex  sync.Mutex
	caller wgpu.Caller
	// submitted is the index of the device's last submit, counted from one,
	// under mutex.
	submitted uint64
	// completed is the largest index a work-done callback has seen finished.
	completed atomic.Uint64
	// lost is latched by the device-lost callback: every later call answering
	// an error answers gfx.ErrDeviceLost.
	lost atomic.Bool
	// errors counts the uncaptured errors wgpu-native has reported, each
	// inside the call that caused it: a create that counts one made an
	// invalid object.
	errors atomic.Uint64
	// buffers, textures, textureViews, samplers and querySets hold
	// wgpu-native's objects at their gfx handles' indexes, zero where none
	// is, under mutex.
	buffers      container.ObjectTable[buffer]
	textures     container.ObjectTable[wgpu.Texture]
	textureViews container.ObjectTable[wgpu.TextureView]
	samplers     container.ObjectTable[wgpu.Sampler]
	querySets    container.ObjectTable[wgpu.QuerySet]
}

// Submit submits buffers through wgpuQueueSubmit, and answers the submit's
// index, counted by the device from one, for Poll to answer once a work-done
// callback has seen it finished. The buffers are the device's no more, and
// are released, submitted or not. A device lost before or during the submit
// answers gfx.ErrDeviceLost, and one lost before submits nothing.
func (d *device) Submit(buffers ...gfx.CommandBuffer) (uint64, error) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	c := &d.caller
	c.Reset()
	handles := wgpu.Slice[wgpu.CommandBuffer](c, len(buffers))
	for index, buffer := range buffers {
		handles[index] = buffer.(commandBuffer).handle
	}
	if !d.lost.Load() {
		c.QueueSubmit(d.queue, handles)
		d.submitted++
		c.QueueOnSubmittedWorkDone(d.queue, wgpu.QueueWorkDoneCallbackInfo{Mode: wgpu.CallbackModeAllowSpontaneous, Callback: callbacks().workDone, Userdata1: d.key, Userdata2: uintptr(d.submitted)})
	}
	for _, handle := range handles {
		c.CommandBufferRelease(handle)
	}
	if d.lost.Load() {
		return 0, gfx.ErrDeviceLost
	}
	return d.submitted, nil
}

// Poll has wgpu-native run the callbacks of the work finished, without
// waiting, and answers the largest submit index seen finished; zero when
// none has.
func (d *device) Poll() uint64 {
	if !d.lost.Load() {
		d.mutex.Lock()
		d.caller.DevicePoll(d.handle, false, nil)
		d.mutex.Unlock()
	}
	return d.completed.Load()
}

// WaitIdle waits for every submit to finish, and runs their callbacks. A
// device lost before or while it waits answers gfx.ErrDeviceLost.
func (d *device) WaitIdle() error {
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	d.mutex.Lock()
	d.caller.DevicePoll(d.handle, true, nil)
	d.mutex.Unlock()
	return d.lossError()
}

// TimestampPeriod answers the nanoseconds a timestamp query's tick lasts.
func (d *device) TimestampPeriod() float32 {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	return d.caller.QueueGetTimestampPeriod(d.queue)
}

// Release releases every object the device still holds, since gfx releases
// none on a lost device, views before their textures, then the queue and the
// device, which wgpu-native keeps until the work submitted finishes, and
// forgets the device's callbacks. The device is not used again.
func (d *device) Release() {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	for slot := range d.buffers.Slots() {
		d.releaseBuffer(slot)
	}
	releaseEvery(&d.textureViews, d.caller.TextureViewRelease)
	releaseEvery(&d.textures, d.caller.TextureRelease)
	releaseEvery(&d.samplers, d.caller.SamplerRelease)
	releaseEvery(&d.querySets, d.caller.QuerySetRelease)
	d.caller.QueueRelease(d.queue)
	d.caller.DeviceRelease(d.handle)
	devices.remove(d.key)
	d.caller.Free()
}

// complete records that the submit at index has finished, and every one
// before it.
func (d *device) complete(index uint64) {
	for {
		completed := d.completed.Load()
		if index <= completed || d.completed.CompareAndSwap(completed, index) {
			return
		}
	}
}

// lossError answers gfx.ErrDeviceLost once the device is lost, and nil
// before.
func (d *device) lossError() error {
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	return nil
}

// stored answers the object stored in objects at handle's index, or an error
// naming the object when it holds none.
func stored[T ~uintptr](objects *container.ObjectTable[T], handle interface{ Index() uint32 }, object string) (T, error) {
	if slot := objects.At(handle.Index()); slot != nil && *slot != 0 {
		return *slot, nil
	}
	return 0, fmt.Errorf("wgpunative: %v holds no %s", handle, object)
}

// releaseAt releases the object stored at index in objects, if one is, and
// empties its slot.
func releaseAt[T ~uintptr](objects *container.ObjectTable[T], index uint32, release func(T)) {
	if slot := objects.At(index); slot != nil {
		releaseSlot(slot, release)
	}
}

// releaseEvery releases every object stored in objects, and empties its
// slot.
func releaseEvery[T ~uintptr](objects *container.ObjectTable[T], release func(T)) {
	for slot := range objects.Slots() {
		releaseSlot(slot, release)
	}
}

// releaseSlot releases the object in slot, if one is, and empties it.
func releaseSlot[T ~uintptr](slot *T, release func(T)) {
	if *slot != 0 {
		release(*slot)
		*slot = 0
	}
}

// unbuilt answers the error of a backend method not built yet, naming the
// ticket of cog that builds it.
func unbuilt(method string, ticket int) error {
	return fmt.Errorf("wgpunative: %s is not built yet: cog#%d builds it", method, ticket)
}

func (*device) CreateShaderModule(gfx.ShaderModule, gfx.ShaderModuleDescriptor) error {
	return unbuilt("CreateShaderModule", pipelinesTicket)
}
func (*device) ReleaseShaderModule(gfx.ShaderModule) {}
func (*device) CreateBindGroupLayout(gfx.BindGroupLayout, gfx.BindGroupLayoutDescriptor) error {
	return unbuilt("CreateBindGroupLayout", pipelinesTicket)
}
func (*device) ReleaseBindGroupLayout(gfx.BindGroupLayout) {}
func (*device) CreateBindGroup(gfx.BindGroup, gfx.BindGroupDescriptor) error {
	return unbuilt("CreateBindGroup", pipelinesTicket)
}
func (*device) ReleaseBindGroup(gfx.BindGroup) {}
func (*device) CreatePipelineLayout(gfx.PipelineLayout, gfx.PipelineLayoutDescriptor) error {
	return unbuilt("CreatePipelineLayout", pipelinesTicket)
}
func (*device) ReleasePipelineLayout(gfx.PipelineLayout) {}
func (*device) ReflectRenderPipelineLayout(gfx.RenderPipelineDescriptor) ([]gfx.BindGroupLayoutDescriptor, error) {
	return nil, unbuilt("ReflectRenderPipelineLayout", pipelinesTicket)
}
func (*device) ReflectComputePipelineLayout(gfx.ComputePipelineDescriptor) ([]gfx.BindGroupLayoutDescriptor, error) {
	return nil, unbuilt("ReflectComputePipelineLayout", pipelinesTicket)
}
func (*device) ReflectVertexInputs(gfx.ShaderModule, string) ([]gfx.VertexInput, error) {
	return nil, unbuilt("ReflectVertexInputs", pipelinesTicket)
}
func (*device) ReflectBindings(gfx.ShaderModule) ([]gfx.ShaderBinding, error) {
	return nil, unbuilt("ReflectBindings", pipelinesTicket)
}
func (*device) ReflectEntryPoints(gfx.ShaderModule) ([]gfx.ShaderEntryPoint, error) {
	return nil, unbuilt("ReflectEntryPoints", pipelinesTicket)
}
func (*device) CreateRenderPipeline(gfx.RenderPipeline, gfx.RenderPipelineDescriptor) error {
	return unbuilt("CreateRenderPipeline", pipelinesTicket)
}
func (*device) ReleaseRenderPipeline(gfx.RenderPipeline) {}
func (*device) CreateComputePipeline(gfx.ComputePipeline, gfx.ComputePipelineDescriptor) error {
	return unbuilt("CreateComputePipeline", pipelinesTicket)
}
func (*device) ReleaseComputePipeline(gfx.ComputePipeline) {}

func (*device) CreateCommandEncoder(gfx.CommandEncoderDescriptor) (gfx.StandaloneCommandEncoder, error) {
	return nil, unbuilt("CreateCommandEncoder", encodersTicket)
}

// SurfaceCapabilities answers none until the surfaces are built.
func (*device) SurfaceCapabilities(platform.Window) gfx.SurfaceCapabilities {
	return gfx.SurfaceCapabilities{}
}
func (*device) ConfigureSurface(platform.Window, gfx.SurfaceConfiguration) error {
	return unbuilt("ConfigureSurface", surfacesTicket)
}
func (*device) AcquireFramebuffer(platform.Window, gfx.Texture, gfx.TextureView, bool) (gfx.AcquireStatus, error) {
	return 0, unbuilt("AcquireFramebuffer", surfacesTicket)
}
func (*device) Present(platform.Window) (gfx.PresentStatus, error) {
	return 0, unbuilt("Present", surfacesTicket)
}
