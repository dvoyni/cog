//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"cmp"
	"errors"
	"fmt"
	"slices"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// defaultFrameLatency is the frame latency a zero Config.FrameLatency
// configures, wgpu's default.
const defaultFrameLatency = 2

// surface is one window's wgpu-native surface, the device it is configured
// for, and the framebuffer it acquired and has not presented. The plugin's
// mutex guards it.
type surface struct {
	handle wgpu.Surface
	// configured is the device the surface is configured for, nil while it
	// is unconfigured.
	configured *device
	// frame is the framebuffer acquired and not yet presented, its device nil
	// while there is none.
	frame framebuffer
}

// framebuffer is where a surface's texture acquired for a frame, and the view
// of it the frame draws into, are stored from the acquire to the present:
// device's tables of textures and views, at the indexes of gfx's texture and
// view.
type framebuffer struct {
	device                  *device
	textureIndex, viewIndex uint32
}

// dropFramebuffer releases the framebuffer s acquired, through its device's
// caller under its mutex, emptying the device's slots, after its present or
// in its place: wgpu-native discards a surface texture released unpresented.
// A surface with none is left alone.
func (s *surface) dropFramebuffer() {
	frame := s.frame
	if frame.device == nil {
		return
	}
	s.frame = framebuffer{}
	d := frame.device
	d.mutex.Lock()
	defer d.mutex.Unlock()
	releaseAt(&d.textureViews, frame.viewIndex, d.caller.TextureViewRelease)
	releaseAt(&d.textures, frame.textureIndex, d.caller.TextureRelease)
}

// capabilities answers what s can be configured with on adapter, through c,
// and the texture usages it offers; nothing when wgpu-native answers an
// error. gfx numbers formats, present modes and alpha modes as webgpu.h does.
func (s *surface) capabilities(c *wgpu.Caller, adapter wgpu.Adapter) (gfx.SurfaceCapabilities, wgpu.TextureUsage) {
	c.Reset()
	native := wgpu.New[wgpu.SurfaceCapabilities](c)
	if c.SurfaceGetCapabilities(s.handle, adapter, native) != wgpu.StatusSuccess {
		return gfx.SurfaceCapabilities{}, 0
	}
	defer c.SurfaceCapabilitiesFreeMembers(*native)
	return gfx.SurfaceCapabilities{
		Formats:      converted[gfx.TextureFormat](wgpu.View[wgpu.TextureFormat](native.Formats, native.FormatCount)),
		PresentModes: converted[gfx.PresentMode](wgpu.View[wgpu.PresentMode](native.PresentModes, native.PresentModeCount)),
		AlphaModes:   converted[gfx.CompositeAlphaMode](wgpu.View[wgpu.CompositeAlphaMode](native.AlphaModes, native.AlphaModeCount)),
	}, native.Usages
}

// converted answers values as gfx's type of the same numbering.
func converted[To, From ~uint32](values []From) []To {
	answered := make([]To, len(values))
	for index, value := range values {
		answered[index] = To(value)
	}
	return answered
}

// surfaceSource answers, in c's block, the source chained to a surface's
// descriptor for native's window system: an HWND on Windows, an Xlib window
// on X11, a wl_surface on Wayland, a CAMetalLayer on macOS, and an
// ANativeWindow on Android. Any other
// system, or a handle naming no window, answers an error.
func surfaceSource(c *wgpu.Caller, native platform.NativeHandle) (*wgpu.ChainedStruct, error) {
	if native.Window == 0 {
		return nil, errors.New("its native handle names no window")
	}
	switch native.System {
	case platform.WindowSystemWindows:
		source := wgpu.New[wgpu.SurfaceSourceWindowsHWND](c)
		source.Chain.SType = wgpu.STypeSurfaceSourceWindowsHWND
		source.Hinstance = native.Display
		source.Hwnd = native.Window
		return &source.Chain, nil
	case platform.WindowSystemX11:
		source := wgpu.New[wgpu.SurfaceSourceXlibWindow](c)
		source.Chain.SType = wgpu.STypeSurfaceSourceXlibWindow
		source.Display = native.Display
		source.Window = uint64(native.Window)
		return &source.Chain, nil
	case platform.WindowSystemWayland:
		source := wgpu.New[wgpu.SurfaceSourceWaylandSurface](c)
		source.Chain.SType = wgpu.STypeSurfaceSourceWaylandSurface
		source.Display = native.Display
		source.Surface = native.Window
		return &source.Chain, nil
	case platform.WindowSystemMacOS:
		source := wgpu.New[wgpu.SurfaceSourceMetalLayer](c)
		source.Chain.SType = wgpu.STypeSurfaceSourceMetalLayer
		source.Layer = native.Window
		return &source.Chain, nil
	case platform.WindowSystemAndroid:
		source := wgpu.New[wgpu.SurfaceSourceAndroidNativeWindow](c)
		source.Chain.SType = wgpu.STypeSurfaceSourceAndroidNativeWindow
		source.Window = native.Window
		return &source.Chain, nil
	}
	return nil, fmt.Errorf("window system %d has no surface source", native.System)
}

// SurfaceCapabilities answers what window's surface can be configured with
// on the device's adapter; nothing for a window without a surface, or when
// wgpu-native answers an error.
func (d *device) SurfaceCapabilities(window platform.Window) gfx.SurfaceCapabilities {
	p := d.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	configured, found := p.surfaces[window]
	if !found {
		return gfx.SurfaceCapabilities{}
	}
	capabilities, _ := configured.capabilities(&p.caller, d.adapter)
	return capabilities
}

// ConfigureSurface configures window's surface for the device with
// configuration, opaque where the surface offers it, its frames used as
// render attachments and, where the surface offers it, as copy sources, for
// gfx's capture, with Config.FrameLatency chained. A window without a
// surface answers an error, and so does a device lost before or during the
// configure, gfx.ErrDeviceLost.
func (d *device) ConfigureSurface(window platform.Window, configuration gfx.SurfaceConfiguration) error {
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	p := d.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	configured, found := p.surfaces[window]
	if !found {
		return fmt.Errorf("wgpunative: configuring %v, which has no surface", window)
	}
	c := &p.caller
	capabilities, usages := configured.capabilities(c, d.adapter)
	c.Reset()
	extras := wgpu.New[wgpu.SurfaceConfigurationExtras](c)
	extras.Chain.SType = wgpu.STypeSurfaceConfigurationExtras
	extras.DesiredMaximumFrameLatency = cmp.Or(p.config.FrameLatency, defaultFrameLatency)
	native := wgpu.New[wgpu.SurfaceConfiguration](c)
	native.NextInChain = &extras.Chain
	native.Device = d.handle
	native.Format = wgpu.TextureFormat(configuration.Format)
	native.Usage = wgpu.TextureUsageRenderAttachment | usages&wgpu.TextureUsageCopySrc
	native.Width = configuration.Width
	native.Height = configuration.Height
	native.PresentMode = wgpu.PresentMode(configuration.PresentMode)
	if slices.Contains(capabilities.AlphaModes, gfx.CompositeAlphaModeOpaque) {
		native.AlphaMode = wgpu.CompositeAlphaModeOpaque
	}
	c.SurfaceConfigure(configured.handle, native)
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	configured.configured = d
	return nil
}

// AcquireFramebuffer acquires window's next surface texture and, when status
// is Acquired or Suboptimal, stores it at texture's index and a view of it at
// view's, until the present. wgpu-native's statuses map to gfx's of the same
// names, Occluded, which macOS answers while the window is wholly covered,
// to AcquireStatusTimeout, with nothing logged. A window without a surface
// answers an error, and so does wgpu-native's Error status, and a device lost
// before or during the acquire, gfx.ErrDeviceLost. Its frames are copy
// sources where the surface offers it, as ConfigureSurface configures them,
// captured or not.
func (d *device) AcquireFramebuffer(window platform.Window, texture gfx.Texture, view gfx.TextureView, _ bool) (gfx.AcquireStatus, error) {
	if d.lost.Load() {
		return 0, gfx.ErrDeviceLost
	}
	p := d.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	acquired, found := p.surfaces[window]
	if !found {
		return 0, fmt.Errorf("wgpunative: acquiring the framebuffer of %v, which has no surface", window)
	}
	c := &p.caller
	c.Reset()
	answered := wgpu.New[wgpu.SurfaceTexture](c)
	c.SurfaceGetCurrentTexture(acquired.handle, answered)
	status, err := acquireStatus(answered.Status)
	if d.lost.Load() {
		err = gfx.ErrDeviceLost
	}
	if err != nil || status != gfx.AcquireStatusAcquired && status != gfx.AcquireStatusSuboptimal {
		if answered.Texture != 0 {
			c.TextureRelease(answered.Texture)
		}
		return status, err
	}
	frameView := c.TextureCreateView(answered.Texture, nil)
	acquired.frame = framebuffer{device: d, textureIndex: texture.Index(), viewIndex: view.Index()}
	d.mutex.Lock()
	*d.textures.Grow(texture.Index()) = answered.Texture
	*d.textureViews.Grow(view.Index()) = frameView
	d.mutex.Unlock()
	return status, nil
}

// acquireStatus answers wgpu-native's acquire status as gfx's: Occluded is
// AcquireStatusTimeout, and Error, or a status wgpu-native does not name, an
// error.
func acquireStatus(status wgpu.SurfaceGetCurrentTextureStatus) (gfx.AcquireStatus, error) {
	switch status {
	case wgpu.SurfaceGetCurrentTextureStatusSuccessOptimal:
		return gfx.AcquireStatusAcquired, nil
	case wgpu.SurfaceGetCurrentTextureStatusSuccessSuboptimal:
		return gfx.AcquireStatusSuboptimal, nil
	case wgpu.SurfaceGetCurrentTextureStatusOutdated:
		return gfx.AcquireStatusOutdated, nil
	case wgpu.SurfaceGetCurrentTextureStatusLost:
		return gfx.AcquireStatusLost, nil
	case wgpu.SurfaceGetCurrentTextureStatusTimeout, wgpu.SurfaceGetCurrentTextureStatusOccluded:
		return gfx.AcquireStatusTimeout, nil
	case wgpu.SurfaceGetCurrentTextureStatusError:
		return 0, errors.New("wgpunative: wgpu-native answered the acquire with its Error status")
	}
	return 0, fmt.Errorf("wgpunative: wgpu-native answered the acquire with the unknown status %#x", uint32(status))
}

// Present presents window's framebuffer, then releases it and empties its
// slots, whatever wgpu-native answers. An outdated or lost surface is
// presented as wgpu-native drops it, and the next acquire reports it. A
// window with no framebuffer acquired answers an error, and so does
// wgpu-native refusing the present, gfx.ErrDeviceLost for a device lost.
func (d *device) Present(window platform.Window) (gfx.PresentStatus, error) {
	p := d.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	presented, found := p.surfaces[window]
	if !found || presented.frame.device != d {
		return 0, fmt.Errorf("wgpunative: presenting %v, whose framebuffer was not acquired", window)
	}
	status := p.caller.SurfacePresent(presented.handle)
	presented.dropFramebuffer()
	switch {
	case status == wgpu.StatusSuccess:
		return gfx.PresentStatusPresented, nil
	case d.lost.Load():
		return 0, gfx.ErrDeviceLost
	}
	return 0, fmt.Errorf("wgpunative: wgpu-native refused the present of %v", window)
}

// DiscardFramebuffer releases window's framebuffer acquired for d, unpresented,
// and empties its slots: wgpu-native discards a surface texture released
// unpresented, so the next acquire takes a new one. A window with none is left
// alone.
func (d *device) DiscardFramebuffer(window platform.Window) {
	p := d.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	if discarded, found := p.surfaces[window]; found && discarded.frame.device == d {
		discarded.dropFramebuffer()
	}
}

// releaseSurfaces drops the framebuffer each surface acquired for d and did
// not present, and leaves each surface configured for d unconfigured, for
// d's release.
func (d *device) releaseSurfaces() {
	p := d.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	for _, released := range p.surfaces {
		if released.frame.device == d {
			released.dropFramebuffer()
		}
		if released.configured == d {
			p.caller.SurfaceUnconfigure(released.handle)
			released.configured = nil
		}
	}
}
