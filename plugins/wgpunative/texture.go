//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// CreateTexture creates wgpu-native's texture and stores it at texture's
// index. A zero mip level count, sample count, height or depth is one, as
// WebGPU's defaults are. A texture of no format, or of one gfx does not
// name, answers an error: wgpu-native aborts on one.
func (d *device) CreateTexture(texture gfx.Texture, descriptor gfx.TextureDescriptor) error {
	if !knownFormat(descriptor.Format) {
		return fmt.Errorf("wgpunative: a texture of the format %d, which names none", descriptor.Format)
	}
	for _, format := range descriptor.ViewFormats {
		if !knownFormat(format) {
			return fmt.Errorf("wgpunative: a texture viewed in the format %d, which names none", format)
		}
	}
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	c := &d.caller
	c.Reset()
	viewFormats := wgpu.Slice[wgpu.TextureFormat](c, len(descriptor.ViewFormats))
	for index, format := range descriptor.ViewFormats {
		viewFormats[index] = wgpu.TextureFormat(format)
	}
	native := wgpu.New[wgpu.TextureDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.Usage = wgpu.TextureUsage(descriptor.Usage)
	native.Dimension = wgpu.TextureDimension(descriptor.Dimension)
	native.Size = wgpu.Extent3D{
		Width:              descriptor.Size.Width,
		Height:             max(descriptor.Size.Height, 1),
		DepthOrArrayLayers: max(descriptor.Size.DepthOrArrayLayers, 1),
	}
	native.Format = wgpu.TextureFormat(descriptor.Format)
	native.MipLevelCount = max(descriptor.MipLevelCount, 1)
	native.SampleCount = max(descriptor.SampleCount, 1)
	native.ViewFormatCount = uintptr(len(viewFormats))
	if len(viewFormats) > 0 {
		native.ViewFormats = &viewFormats[0]
	}
	*d.textures.Grow(texture.Index()) = c.DeviceCreateTexture(d.handle, native)
	return d.lossError()
}

// ReleaseTexture releases the texture stored at texture's index; wgpu-native
// keeps it while a view of it or a submit using it lives.
func (d *device) ReleaseTexture(texture gfx.Texture) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	releaseAt(&d.textures, texture.Index(), d.caller.TextureRelease)
}

// CreateTextureView creates wgpu-native's view of the texture stored at
// texture's index, and stores it at view's index. A zero mip level count or
// array layer count is every level or layer from the base one on, and a zero
// format, dimension or aspect the texture's own.
func (d *device) CreateTextureView(view gfx.TextureView, texture gfx.Texture, descriptor gfx.TextureViewDescriptor) error {
	if descriptor.Format != gfx.TextureFormatUndefined && !knownFormat(descriptor.Format) {
		return fmt.Errorf("wgpunative: a texture view of the format %d, which names none", descriptor.Format)
	}
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	viewed, err := stored(&d.textures, texture, "texture")
	if err != nil {
		return err
	}
	c := &d.caller
	c.Reset()
	native := wgpu.New[wgpu.TextureViewDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.Format = wgpu.TextureFormat(descriptor.Format)
	native.Dimension = wgpu.TextureViewDimension(descriptor.Dimension)
	native.BaseMipLevel = descriptor.BaseMipLevel
	native.MipLevelCount = orUndefined(descriptor.MipLevelCount, wgpu.MipLevelCountUndefined)
	native.BaseArrayLayer = descriptor.BaseArrayLayer
	native.ArrayLayerCount = orUndefined(descriptor.ArrayLayerCount, wgpu.ArrayLayerCountUndefined)
	native.Aspect = wgpu.TextureAspect(descriptor.Aspect)
	*d.textureViews.Grow(view.Index()) = c.TextureCreateView(viewed, native)
	return d.lossError()
}

// ReleaseTextureView releases the view stored at view's index; wgpu-native
// keeps it while a bind group or a submit using it lives.
func (d *device) ReleaseTextureView(view gfx.TextureView) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	releaseAt(&d.textureViews, view.Index(), d.caller.TextureViewRelease)
}

// WriteTexture writes data into the texture stored at destination's index
// through wgpu-native's queue, which lands it before the next submit's
// commands, data copied into the device's Caller's block as WriteBuffer
// copies it. A zero bytes per row or rows per image is none given, and an
// aspect naming none answers an error: wgpu-native aborts on one.
func (d *device) WriteTexture(destination gfx.ImageCopyTexture, data []byte, layout gfx.ImageDataLayout, size gfx.Extent3D) error {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	written, err := stored(&d.textures, destination.Texture, "texture")
	if err != nil {
		return err
	}
	c := &d.caller
	c.Reset()
	cv := conversion{}
	native := texelCopyTexture(c, &cv, written, destination)
	if cv.err != nil {
		return cv.err
	}
	nativeLayout := wgpu.New[wgpu.TexelCopyBufferLayout](c)
	*nativeLayout = texelCopyBufferLayout(layout)
	c.QueueWriteTexture(d.queue, native, c.Bytes(data), uintptr(len(data)), nativeLayout, extent(c, size))
	return d.lossError()
}

// texelCopyTexture answers gfx's image copy texture as wgpu-native's, in c's
// block, of the texture stored at its index. An aspect naming none fails cv:
// wgpu-native aborts on one.
func texelCopyTexture(c *wgpu.Caller, cv *conversion, texture wgpu.Texture, copied gfx.ImageCopyTexture) *wgpu.TexelCopyTextureInfo {
	native := wgpu.New[wgpu.TexelCopyTextureInfo](c)
	*native = wgpu.TexelCopyTextureInfo{
		Texture:  texture,
		MipLevel: copied.MipLevel,
		Origin:   wgpu.Origin3D{X: copied.Origin.X, Y: copied.Origin.Y, Z: copied.Origin.Z},
		Aspect:   numbered[wgpu.TextureAspect](cv, copied.Aspect, gfx.TextureAspectDepthOnly, "texture aspect"),
	}
	return native
}

// texelCopyBuffer answers a region of buffer as wgpu-native's, in c's block,
// a zero stride undefined.
func texelCopyBuffer(c *wgpu.Caller, buffer wgpu.Buffer, layout gfx.ImageDataLayout) *wgpu.TexelCopyBufferInfo {
	native := wgpu.New[wgpu.TexelCopyBufferInfo](c)
	*native = wgpu.TexelCopyBufferInfo{Layout: texelCopyBufferLayout(layout), Buffer: buffer}
	return native
}

// extent answers size as wgpu-native's, in c's block.
func extent(c *wgpu.Caller, size gfx.Extent3D) *wgpu.Extent3D {
	native := wgpu.New[wgpu.Extent3D](c)
	*native = wgpu.Extent3D{Width: size.Width, Height: size.Height, DepthOrArrayLayers: size.DepthOrArrayLayers}
	return native
}

// texelCopyBufferLayout answers gfx's image data layout as wgpu-native's, a
// zero stride undefined, since wgpu-native aborts on a zero one.
func texelCopyBufferLayout(layout gfx.ImageDataLayout) wgpu.TexelCopyBufferLayout {
	return wgpu.TexelCopyBufferLayout{
		Offset:       layout.Offset,
		BytesPerRow:  orUndefined(layout.BytesPerRow, wgpu.CopyStrideUndefined),
		RowsPerImage: orUndefined(layout.RowsPerImage, wgpu.CopyStrideUndefined),
	}
}

// orUndefined answers count, or undefined for a zero count.
func orUndefined(count, undefined uint32) uint32 {
	if count == 0 {
		return undefined
	}
	return count
}

// knownFormat answers whether format names one of gfx's texture formats,
// which webgpu.h numbers alike.
func knownFormat(format gfx.TextureFormat) bool {
	return format != gfx.TextureFormatUndefined && format <= gfx.TextureFormatASTC12x12UnormSrgb
}
