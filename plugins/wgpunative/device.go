//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"
	"sync"
	"sync/atomic"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/kernel/container"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// The tickets of cog that build the methods of gfx's backend this plugin does
// not build yet, which unbuilt names.
const (
	resourcesTicket = 1245
	pipelinesTicket = 1246
	encodersTicket  = 1247
)

// device is wgpu-native's device and queue as gfx's backend device. A method
// not built yet answers an error naming the ticket that builds it, and does
// nothing where it answers no error.
type device struct {
	handle wgpu.Device
	queue  wgpu.Queue
	// plugin holds the windows' surfaces the device configures, acquires and
	// presents, under its mutex.
	plugin *Plugin
	// adapter is the adapter the device was requested from, whose surface
	// capabilities it answers.
	adapter wgpu.Adapter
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
	// textures holds each of the device's textures at its gfx index, a
	// framebuffer's surface texture among them from its acquire to its
	// present.
	textures container.ObjectTable[atomic.Uintptr]
	// textureViews holds each of the device's texture views at its gfx index,
	// a framebuffer's among them from its acquire to its present.
	textureViews container.ObjectTable[atomic.Uintptr]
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
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	return nil
}

// TimestampPeriod answers the nanoseconds a timestamp query's tick lasts.
func (d *device) TimestampPeriod() float32 {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	return d.caller.QueueGetTimestampPeriod(d.queue)
}

// Release drops each framebuffer the device acquired and did not present,
// and leaves each surface it configured unconfigured, for gfx to configure
// again on the next device. It then releases the queue and the device, which
// wgpu-native keeps until the work submitted finishes, and forgets the
// device's callbacks. The device is not used again.
func (d *device) Release() {
	d.releaseSurfaces()
	d.mutex.Lock()
	defer d.mutex.Unlock()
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

// unbuilt answers the error of a backend method not built yet, naming the
// ticket of cog that builds it.
func unbuilt(method string, ticket int) error {
	return fmt.Errorf("wgpunative: %s is not built yet: cog#%d builds it", method, ticket)
}

func (*device) CreateBuffer(gfx.Buffer, gfx.BufferDescriptor) error {
	return unbuilt("CreateBuffer", resourcesTicket)
}
func (*device) ReleaseBuffer(gfx.Buffer) {}
func (*device) CreateTexture(gfx.Texture, gfx.TextureDescriptor) error {
	return unbuilt("CreateTexture", resourcesTicket)
}
func (*device) ReleaseTexture(gfx.Texture) {}
func (*device) CreateTextureView(gfx.TextureView, gfx.Texture, gfx.TextureViewDescriptor) error {
	return unbuilt("CreateTextureView", resourcesTicket)
}
func (*device) ReleaseTextureView(gfx.TextureView) {}
func (*device) CreateSampler(gfx.Sampler, gfx.SamplerDescriptor) error {
	return unbuilt("CreateSampler", resourcesTicket)
}
func (*device) ReleaseSampler(gfx.Sampler) {}
func (*device) CreateQuerySet(gfx.QuerySet, gfx.QuerySetDescriptor) error {
	return unbuilt("CreateQuerySet", resourcesTicket)
}
func (*device) ReleaseQuerySet(gfx.QuerySet) {}
func (*device) WriteBuffer(gfx.Buffer, uint64, []byte) error {
	return unbuilt("WriteBuffer", resourcesTicket)
}
func (*device) WriteTexture(gfx.ImageCopyTexture, []byte, gfx.ImageDataLayout, gfx.Extent3D) error {
	return unbuilt("WriteTexture", resourcesTicket)
}
func (*device) MapBuffer(gfx.Buffer, gfx.MapMode, uint64, uint64) error {
	return unbuilt("MapBuffer", resourcesTicket)
}
func (*device) MapStatus(gfx.Buffer) (bool, error) {
	return false, unbuilt("MapStatus", resourcesTicket)
}
func (*device) MappedRange(gfx.Buffer, uint64, uint64) ([]byte, error) {
	return nil, unbuilt("MappedRange", resourcesTicket)
}
func (*device) UnmapBuffer(gfx.Buffer) error { return unbuilt("UnmapBuffer", resourcesTicket) }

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
