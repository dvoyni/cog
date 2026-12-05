//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"sync"
	"testing"
)

// received is what a callback received, written by the test's callbacks, which
// run on the calling goroutine before the call that caused them returns, or
// inside the next submit or poll.
type received struct {
	calls                int
	status               uint32
	adapter              Adapter
	device               Device
	message              string
	userdata1, userdata2 uintptr
}

// testCallbacks are the C functions of the tests' callbacks, made once for
// the test binary, since a process can make few, and what each received.
var testCallbacks = sync.OnceValue(func() *callbacks {
	cb := &callbacks{}
	cb.requestAdapter = NewRequestAdapterCallback(func(status RequestAdapterStatus, adapter Adapter, message StringView, userdata1, userdata2 uintptr) {
		cb.adapter = received{cb.adapter.calls + 1, uint32(status), adapter, 0, message.String(), userdata1, userdata2}
	})
	cb.requestDevice = NewRequestDeviceCallback(func(status RequestDeviceStatus, device Device, message StringView, userdata1, userdata2 uintptr) {
		cb.device = received{cb.device.calls + 1, uint32(status), 0, device, message.String(), userdata1, userdata2}
	})
	cb.uncapturedError = NewUncapturedErrorCallback(func(device *Device, typ ErrorType, message StringView, userdata1, userdata2 uintptr) {
		cb.err = received{cb.err.calls + 1, uint32(typ), 0, *device, message.String(), userdata1, userdata2}
	})
	cb.deviceLost = NewDeviceLostCallback(func(device *Device, reason DeviceLostReason, message StringView, userdata1, userdata2 uintptr) {
		cb.lost = received{cb.lost.calls + 1, uint32(reason), 0, 0, message.String(), userdata1, userdata2}
	})
	cb.workDone = NewQueueWorkDoneCallback(func(status QueueWorkDoneStatus, message StringView, userdata1, userdata2 uintptr) {
		cb.done = received{cb.done.calls + 1, uint32(status), 0, 0, message.String(), userdata1, userdata2}
	})
	return cb
})

type callbacks struct {
	requestAdapter, requestDevice, uncapturedError, deviceLost, workDone uintptr
	adapter, device, err, lost, done                                     received
}

// TestCallsPassStructsByValueAndCallbacksReceiveTheirArguments drives the
// binding through wgpu-native on this machine's adapter: the 40-byte callback
// infos and the 96-byte AdapterInfo passed by value, a WGPUStringView passed
// by value, nested descriptors and strings in the block, every kind of
// callback argument, and a float answered through purego.RegisterFunc. It
// skips where there is no adapter.
func TestCallsPassStructsByValueAndCallbacksReceiveTheirArguments(t *testing.T) {
	mustLoad(t)
	cb := testCallbacks()
	c := &Caller{}
	defer c.Free()

	instance := c.CreateInstance(nil)
	if instance == 0 {
		t.Fatal("CreateInstance answered no instance")
	}
	defer c.InstanceRelease(instance)
	options := New[RequestAdapterOptions](c)
	options.FeatureLevel = FeatureLevelCore
	c.InstanceRequestAdapter(instance, options, RequestAdapterCallbackInfo{Mode: CallbackModeAllowSpontaneous, Callback: cb.requestAdapter, Userdata1: 0x1234, Userdata2: 0x5678})
	if cb.adapter.calls != 1 || cb.adapter.userdata1 != 0x1234 || cb.adapter.userdata2 != 0x5678 {
		t.Fatalf("the adapter's callback received %+v, want one call with the userdata 0x1234 and 0x5678", cb.adapter)
	}
	if RequestAdapterStatus(cb.adapter.status) != RequestAdapterStatusSuccess {
		t.Skipf("no adapter: status %d, %q", cb.adapter.status, cb.adapter.message)
	}
	adapter := cb.adapter.adapter
	defer c.AdapterRelease(adapter)

	info := New[AdapterInfo](c)
	if status := c.AdapterGetInfo(adapter, info); status != StatusSuccess {
		t.Fatalf("AdapterGetInfo answered %d", status)
	}
	if info.BackendType == BackendTypeUndefined || info.Device.String() == "" {
		t.Errorf("AdapterGetInfo filled backend %d and device %q, want both", info.BackendType, info.Device.String())
	}
	c.AdapterInfoFreeMembers(*info)

	c.Reset()
	descriptor := New[DeviceDescriptor](c)
	descriptor.Label = c.String("binding test")
	descriptor.DeviceLostCallbackInfo = DeviceLostCallbackInfo{Mode: CallbackModeAllowSpontaneous, Callback: cb.deviceLost}
	descriptor.UncapturedErrorCallbackInfo = UncapturedErrorCallbackInfo{Callback: cb.uncapturedError, Userdata1: 0x77, Userdata2: 0x88}
	c.AdapterRequestDevice(adapter, descriptor, RequestDeviceCallbackInfo{Mode: CallbackModeAllowSpontaneous, Callback: cb.requestDevice, Userdata1: 0x9a})
	if cb.device.calls != 1 || RequestDeviceStatus(cb.device.status) != RequestDeviceStatusSuccess || cb.device.userdata1 != 0x9a {
		t.Fatalf("the device's callback received %+v, want one success with the userdata 0x9a", cb.device)
	}
	device := cb.device.device
	defer c.DeviceRelease(device)
	queue := c.DeviceGetQueue(device)
	defer c.QueueRelease(queue)

	c.Reset()
	invalid := New[BufferDescriptor](c)
	invalid.Label = c.String("mapped storage")
	invalid.Usage = BufferUsageMapRead | BufferUsageStorage
	invalid.Size = 256
	c.BufferRelease(c.DeviceCreateBuffer(device, invalid))
	if cb.err.calls != 1 || ErrorType(cb.err.status) != ErrorTypeValidation || cb.err.device != device || cb.err.message == "" || cb.err.userdata1 != 0x77 || cb.err.userdata2 != 0x88 {
		t.Errorf("the uncaptured error's callback received %+v, want one validation error on the device with its message and the userdata 0x77 and 0x88", cb.err)
	}

	encoder := c.DeviceCreateCommandEncoder(device, nil)
	c.CommandEncoderInsertDebugMarker(encoder, c.String("marker"))
	commands := Slice[CommandBuffer](c, 1)
	commands[0] = c.CommandEncoderFinish(encoder, nil)
	c.CommandEncoderRelease(encoder)
	index := c.QueueSubmitForIndex(queue, commands)
	c.CommandBufferRelease(commands[0])
	if index != 1 {
		t.Errorf("the device's first submit answered the index %d, want 1", index)
	}
	c.QueueOnSubmittedWorkDone(queue, QueueWorkDoneCallbackInfo{Mode: CallbackModeAllowSpontaneous, Callback: cb.workDone, Userdata1: uintptr(index)})
	c.DevicePoll(device, true, nil)
	if cb.done.calls != 1 || QueueWorkDoneStatus(cb.done.status) != QueueWorkDoneStatusSuccess || cb.done.userdata1 != uintptr(index) {
		t.Errorf("the work-done callback received %+v, want one success with the index as its userdata", cb.done)
	}
	if cb.err.calls != 1 {
		t.Errorf("the uncaptured error's callback was called %d times, want 1: %q", cb.err.calls, cb.err.message)
	}

	if period := c.QueueGetTimestampPeriod(queue); period <= 0 {
		t.Errorf("QueueGetTimestampPeriod answered %v, want a positive period", period)
	}
	if allocations := testing.AllocsPerRun(100, func() { c.DevicePoll(device, false, nil) }); allocations != 0 {
		t.Errorf("DevicePoll allocated %v times a call, want none", allocations)
	}
	if cb.lost.calls != 0 {
		t.Errorf("the device-lost callback was called: %+v", cb.lost)
	}
}
