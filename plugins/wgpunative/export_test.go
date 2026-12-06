//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"errors"
	"fmt"
	"image"
	"sync"
	"sync/atomic"
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// The gogpu plugin's test shaders reflection_test.go holds, and the layout
// WebGPU's "auto" builds of BindingsWGSL's group 1.
const (
	BindingsWGSL = bindingsWGSL
	PickingWGSL  = pickingWGSL
	SharedWGSL   = sharedWGSL
)

var BindingsLayout = bindingsLayout

// HideHardwareAdapters has every request for a hardware adapter find none
// until t ends, as on a machine with no GPU, and answers how many requests
// for the software adapter have been made since, which still reach
// wgpu-native.
func HideHardwareAdapters(t *testing.T) (fallbackRequests func() int) {
	return countFallbackRequests(t, true)
}

// AnswerCPUAdapters has every adapter wgpu-native answers until t ends read
// as a CPU one, as on a machine whose only Vulkan device is lavapipe, which
// the request for a hardware adapter answers, and answers how many requests
// for the software adapter have been made since.
func AnswerCPUAdapters(t *testing.T) (fallbackRequests func() int) {
	info := adapterInfo
	t.Cleanup(func() { adapterInfo = info })
	adapterInfo = func(native *wgpu.AdapterInfo) gfx.AdapterInfo {
		answered := info(native)
		answered.DeviceType = gfx.DeviceTypeCPU
		return answered
	}
	return countFallbackRequests(t, false)
}

// countFallbackRequests counts the requests for the software adapter until t
// ends, and has every request for a hardware adapter find none if hide is
// set.
func countFallbackRequests(t *testing.T, hide bool) func() int {
	request := requestAdapter
	t.Cleanup(func() { requestAdapter = request })
	var count atomic.Int32
	requestAdapter = func(c *wgpu.Caller, instance wgpu.Instance, preference gfx.PowerPreference, backendType wgpu.BackendType, fallback bool) (wgpu.Adapter, error) {
		if fallback {
			count.Add(1)
		} else if hide {
			return 0, fmt.Errorf("%w: the test hides the hardware adapters", ErrNoAdapter)
		}
		return request(c, instance, preference, backendType, fallback)
	}
	return func() int { return int(count.Load()) }
}

// ReadBackPresents has every framebuffer presented until t ends read back
// first, through a copy into a buffer mapped for reading, and answers a
// function taking the pictures read since its last call, in the order they
// were presented, as straight-alpha pixels. A framebuffer that cannot be
// copied, its surface offering no CopySrc, or failing to read back fails
// the test. It stands in for gfx's capture, which needs the copies of
// cog#1247.
func ReadBackPresents(t *testing.T) (taken func() []*image.NRGBA) {
	present := presentSurface
	t.Cleanup(func() { presentSurface = present })
	var mutex sync.Mutex
	var pictures []*image.NRGBA
	presentSurface = func(c *wgpu.Caller, s *surface) wgpu.Status {
		picture, err := readBack(s.frame)
		if err != nil {
			t.Errorf("reading back a framebuffer presented: %v", err)
		} else {
			mutex.Lock()
			pictures = append(pictures, picture)
			mutex.Unlock()
		}
		return present(c, s)
	}
	return func() []*image.NRGBA {
		mutex.Lock()
		defer mutex.Unlock()
		taken := pictures
		pictures = nil
		return taken
	}
}

// readBackMapped is the callback of readBack's maps, made once, which
// records each map's status in readBackStatus.
var readBackMapped = sync.OnceValue(func() uintptr {
	return wgpu.NewBufferMapCallback(func(status wgpu.MapAsyncStatus, _ wgpu.StringView, _, _ uintptr) {
		readBackStatus.Store(uint32(status))
	})
})

// readBackStatus is the status of readBack's latest map, zero until its
// callback runs.
var readBackStatus atomic.Uint32

// readBack copies frame's texture into a buffer through its device's
// caller, under the device's mutex, submits the copy after every submit
// before it, waits for it, maps the buffer and answers its pixels, BGRA or
// RGBA eight-bit ones as straight-alpha pixels.
func readBack(frame framebuffer) (*image.NRGBA, error) {
	d := frame.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	c := &d.caller
	texture := *d.textures.At(frame.textureIndex)
	width, height := c.TextureGetWidth(texture), c.TextureGetHeight(texture)
	format := c.TextureGetFormat(texture)
	if c.TextureGetUsage(texture)&wgpu.TextureUsageCopySrc == 0 {
		return nil, errors.New("the surface's texture is no copy source")
	}
	if format != wgpu.TextureFormatBGRA8Unorm && format != wgpu.TextureFormatRGBA8Unorm {
		return nil, fmt.Errorf("the surface's texture format %#x is neither BGRA8Unorm nor RGBA8Unorm", uint32(format))
	}
	bytesPerRow := (width*4 + 255) &^ 255
	size := uint64(bytesPerRow) * uint64(height)
	c.Reset()
	descriptor := wgpu.New[wgpu.BufferDescriptor](c)
	descriptor.Usage = wgpu.BufferUsageMapRead | wgpu.BufferUsageCopyDst
	descriptor.Size = size
	buffer := c.DeviceCreateBuffer(d.handle, descriptor)
	defer c.BufferRelease(buffer)
	encoder := c.DeviceCreateCommandEncoder(d.handle, nil)
	c.Reset()
	source := wgpu.New[wgpu.TexelCopyTextureInfo](c)
	source.Texture = texture
	source.Aspect = wgpu.TextureAspectAll
	destination := wgpu.New[wgpu.TexelCopyBufferInfo](c)
	destination.Buffer = buffer
	destination.Layout = wgpu.TexelCopyBufferLayout{BytesPerRow: bytesPerRow, RowsPerImage: height}
	extent := wgpu.New[wgpu.Extent3D](c)
	*extent = wgpu.Extent3D{Width: width, Height: height, DepthOrArrayLayers: 1}
	c.CommandEncoderCopyTextureToBuffer(encoder, source, destination, extent)
	commands := c.CommandEncoderFinish(encoder, nil)
	c.CommandEncoderRelease(encoder)
	c.Reset()
	submitted := wgpu.Slice[wgpu.CommandBuffer](c, 1)
	submitted[0] = commands
	c.QueueSubmit(d.queue, submitted)
	c.CommandBufferRelease(commands)
	readBackStatus.Store(0)
	c.BufferMapAsync(buffer, wgpu.MapModeRead, 0, uintptr(size), wgpu.BufferMapCallbackInfo{Mode: wgpu.CallbackModeAllowSpontaneous, Callback: readBackMapped()})
	c.DevicePoll(d.handle, true, nil)
	if status := wgpu.MapAsyncStatus(readBackStatus.Load()); status != wgpu.MapAsyncStatusSuccess {
		return nil, fmt.Errorf("mapping the copy answered the status %d", status)
	}
	mapped := unsafe.Slice((*byte)(c.BufferGetConstMappedRange(buffer, 0, uintptr(size))), size)
	picture := image.NewNRGBA(image.Rect(0, 0, int(width), int(height)))
	for y := range int(height) {
		row := mapped[y*int(bytesPerRow):]
		for x := range int(width) {
			pixel := picture.Pix[picture.PixOffset(x, y):]
			copy(pixel[:4], row[x*4:x*4+4])
			if format == wgpu.TextureFormatBGRA8Unorm {
				pixel[0], pixel[2] = pixel[2], pixel[0]
			}
		}
	}
	c.BufferUnmap(buffer)
	return picture, nil
}
