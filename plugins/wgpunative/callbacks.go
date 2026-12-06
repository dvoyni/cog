//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"
	"sync"

	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// registry hands out the integer keys a callback's userdata carries, never a
// Go pointer, and answers what each key stands for. Keys count from one, so
// zero is never one.
type registry[T any] struct {
	mutex   sync.RWMutex
	last    uintptr
	entries map[uintptr]T
}

// add keeps entry under a new key, and answers the key.
func (r *registry[T]) add(entry T) uintptr {
	r.mutex.Lock()
	defer r.mutex.Unlock()
	if r.entries == nil {
		r.entries = map[uintptr]T{}
	}
	r.last++
	r.entries[r.last] = entry
	return r.last
}

// get answers the entry kept under key, and whether there is one.
func (r *registry[T]) get(key uintptr) (T, bool) {
	r.mutex.RLock()
	defer r.mutex.RUnlock()
	entry, found := r.entries[key]
	return entry, found
}

// remove forgets key.
func (r *registry[T]) remove(key uintptr) {
	r.mutex.Lock()
	defer r.mutex.Unlock()
	delete(r.entries, key)
}

// request is what an adapter's or a device's request callback answered: its
// status, the adapter or device, and wgpu-native's message, once called.
type request struct {
	called  bool
	status  uint32
	handle  uintptr
	message string
}

// requests holds the requests in flight, by the key their callback's
// userdata carries; devices holds the devices alive, by the key their
// device-lost, uncaptured-error and work-done callbacks carry; maps holds
// the buffer maps pending, by the key their callback carries.
var (
	requests registry[*request]
	devices  registry[*device]
	maps     registry[*bufferMap]
)

// callbackFunctions are the C functions of the plugin's callbacks, one per
// callback type, made once for the process, since a process can make few.
type callbackFunctions struct {
	requestAdapter, requestDevice, deviceLost, uncapturedError, workDone, bufferMap uintptr
}

// callbacks makes the plugin's callbacks the first time it is called, and
// answers them. Each runs on the thread of the call that caused it, before
// that call returns or inside a later submit or poll. The device-lost and
// uncaptured-error callbacks run under wgpu-native's error-sink mutex: they
// latch a loss, or count and log an error, and never call into the device. A
// buffer map's callback records how its map ended, inside the map, an unmap,
// a submit or a poll.
var callbacks = sync.OnceValue(func() callbackFunctions {
	return callbackFunctions{
		requestAdapter: wgpu.NewRequestAdapterCallback(func(status wgpu.RequestAdapterStatus, adapter wgpu.Adapter, message wgpu.StringView, key, _ uintptr) {
			answerRequest(key, uint32(status), uintptr(adapter), message)
		}),
		requestDevice: wgpu.NewRequestDeviceCallback(func(status wgpu.RequestDeviceStatus, device wgpu.Device, message wgpu.StringView, key, _ uintptr) {
			answerRequest(key, uint32(status), uintptr(device), message)
		}),
		deviceLost: wgpu.NewDeviceLostCallback(func(_ *wgpu.Device, _ wgpu.DeviceLostReason, _ wgpu.StringView, key, _ uintptr) {
			if lost, found := devices.get(key); found {
				lost.lost.Store(true)
			}
		}),
		uncapturedError: wgpu.NewUncapturedErrorCallback(func(_ *wgpu.Device, errorType wgpu.ErrorType, message wgpu.StringView, key, _ uintptr) {
			if failed, found := devices.get(key); found {
				failed.errors.Add(1)
				failed.logger.LogErr(fmt.Errorf("wgpunative: %s error: %s", errorTypeName(errorType), message.String()))
			}
		}),
		workDone: wgpu.NewQueueWorkDoneCallback(func(status wgpu.QueueWorkDoneStatus, _ wgpu.StringView, key, index uintptr) {
			if done, found := devices.get(key); found && status == wgpu.QueueWorkDoneStatusSuccess {
				done.complete(uint64(index))
			}
		}),
		bufferMap: wgpu.NewBufferMapCallback(func(status wgpu.MapAsyncStatus, message wgpu.StringView, key, _ uintptr) {
			if resolved, found := maps.get(key); found {
				maps.remove(key)
				resolved.resolve(status, message.String())
			}
		}),
	}
})

// answerRequest records what the request under key was answered.
func answerRequest(key uintptr, status uint32, handle uintptr, message wgpu.StringView) {
	if answered, found := requests.get(key); found {
		*answered = request{called: true, status: status, handle: handle, message: message.String()}
	}
}

// errorTypeName names an uncaptured error's type.
func errorTypeName(errorType wgpu.ErrorType) string {
	switch errorType {
	case wgpu.ErrorTypeValidation:
		return "validation"
	case wgpu.ErrorTypeOutOfMemory:
		return "out-of-memory"
	case wgpu.ErrorTypeInternal:
		return "internal"
	}
	return "unknown"
}
