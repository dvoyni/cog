//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"errors"
	"fmt"
	"io/fs"

	"github.com/dvoyni/cog/libs/wgsl/preprocessor"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// ErrNoAdapter is wrapped by the adapter's request when wgpu-native finds no
// adapter on the backend asked for: no hardware adapter with
// Config.HardwareAdapterOnly set, a CPU one such as lavapipe counting as
// none, or neither a hardware nor a software one, as on Metal, which has no
// software adapter, when gfx forces the fallback.
var ErrNoAdapter = errors.New("wgpunative: no adapter")

// instance is the plugin's gfx.BackendSocket, over wgpu-native's instance.
type instance struct {
	// plugin holds wgpu-native's instance and what its calls share.
	plugin *Plugin
}

// RequestAdapter creates wgpu-native's instance on Config.Backend, the first
// time, and answers its adapter for options: of options' power preference,
// and the software adapter when options force the fallback. Where Backend
// finds no hardware adapter, it asks again for the software adapter, WARP on
// DX12, unless Config.HardwareAdapterOnly is set. An adapter whose type is
// CPU is no hardware adapter: Vulkan answers lavapipe where it is the only
// device, which is taken as the software adapter, or with
// Config.HardwareAdapterOnly set released and answered as none. Finding none
// answers an error wrapping ErrNoAdapter, with wgpu-native's message. A
// later request, a recovery's, asks the same instance again.
func (i instance) RequestAdapter(options gfx.RequestAdapterOptions) (gfx.BackendAdapter, error) {
	p := i.plugin
	backends, backendType, err := nativeBackend(p.config.Backend)
	if err != nil {
		return nil, err
	}
	p.mutex.Lock()
	defer p.mutex.Unlock()
	c := &p.caller
	if p.instance == 0 {
		c.Reset()
		extras := wgpu.New[wgpu.InstanceExtras](c)
		extras.Chain.SType = wgpu.STypeInstanceExtras
		extras.Backends = backends
		extras.Flags = wgpu.InstanceFlagDefault
		descriptor := wgpu.New[wgpu.InstanceDescriptor](c)
		descriptor.NextInChain = &extras.Chain
		if p.instance = c.CreateInstance(descriptor); p.instance == 0 {
			return nil, fmt.Errorf("wgpunative: wgpu-native created no instance on %s", backendTypeName(backendType))
		}
	}
	handle, err := requestAdapter(c, p.instance, options.PowerPreference, backendType, options.ForceFallbackAdapter)
	if errors.Is(err, ErrNoAdapter) && !options.ForceFallbackAdapter && !p.config.HardwareAdapterOnly {
		if handle, err = requestAdapter(c, p.instance, options.PowerPreference, backendType, true); err != nil {
			err = fmt.Errorf("wgpunative: no hardware adapter, nor the software adapter: %w", err)
		}
	}
	if err != nil {
		return nil, err
	}
	found := newAdapter(p, handle)
	if p.config.HardwareAdapterOnly && !options.ForceFallbackAdapter && found.info.DeviceType == gfx.DeviceTypeCPU {
		c.AdapterRelease(handle)
		return nil, fmt.Errorf("%w: no hardware adapter on %s, only the CPU adapter %s", ErrNoAdapter, backendTypeName(backendType), found.info.Name)
	}
	return found, nil
}

// requestAdapter asks wgpu-native's instance for an adapter, the software
// one when fallback is set, and answers it, or an error wrapping
// ErrNoAdapter where there is none. The plugin's tests replace it to stand
// for a machine whose backend finds no hardware adapter.
var requestAdapter = func(c *wgpu.Caller, instance wgpu.Instance, preference gfx.PowerPreference, backendType wgpu.BackendType, fallback bool) (wgpu.Adapter, error) {
	c.Reset()
	options := wgpu.New[wgpu.RequestAdapterOptions](c)
	options.FeatureLevel = wgpu.FeatureLevelCore
	options.PowerPreference = wgpu.PowerPreference(preference)
	options.BackendType = backendType
	if fallback {
		options.ForceFallbackAdapter = 1
	}
	answer := &request{}
	key := requests.add(answer)
	defer requests.remove(key)
	c.InstanceRequestAdapter(instance, options, wgpu.RequestAdapterCallbackInfo{Mode: wgpu.CallbackModeAllowSpontaneous, Callback: callbacks().requestAdapter, Userdata1: key})
	kind := "a hardware adapter"
	if fallback {
		kind = "the software adapter"
	}
	switch {
	case !answer.called:
		return 0, fmt.Errorf("wgpunative: wgpu-native answered nothing to the request for %s", kind)
	case wgpu.RequestAdapterStatus(answer.status) == wgpu.RequestAdapterStatusUnavailable:
		return 0, fmt.Errorf("%w: %s on %s: %s", ErrNoAdapter, kind, backendTypeName(backendType), answer.message)
	case wgpu.RequestAdapterStatus(answer.status) != wgpu.RequestAdapterStatusSuccess:
		return 0, fmt.Errorf("wgpunative: requesting %s: %s", kind, answer.message)
	}
	return wgpu.Adapter(answer.handle), nil
}

// CreateSurface creates window's surface on wgpu-native's instance from
// native, by its window system: an HWND on Windows, an Xlib window on X11, a
// wl_surface on Wayland, and a CAMetalLayer on macOS. Any other system, or
// wgpu-native creating no surface, answers an error.
func (i instance) CreateSurface(window platform.Window, native platform.NativeHandle) error {
	p := i.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	if p.instance == 0 {
		return fmt.Errorf("wgpunative: creating the surface of %v before the instance", window)
	}
	c := &p.caller
	c.Reset()
	source, err := surfaceSource(c, native)
	if err != nil {
		return fmt.Errorf("wgpunative: creating the surface of %v: %w", window, err)
	}
	descriptor := wgpu.New[wgpu.SurfaceDescriptor](c)
	descriptor.NextInChain = source
	handle := c.InstanceCreateSurface(p.instance, descriptor)
	if handle == 0 {
		return fmt.Errorf("wgpunative: wgpu-native created no surface for %v", window)
	}
	p.surfaces[window] = &surface{handle: handle}
	return nil
}

// ReleaseSurface releases window's surface, dropping the framebuffer it
// acquired and did not present, as gfx leaves it for a window closed after
// its acquire; a window without one is left alone.
func (i instance) ReleaseSurface(window platform.Window) {
	p := i.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	released, found := p.surfaces[window]
	if !found {
		return
	}
	delete(p.surfaces, window)
	released.dropFramebuffer()
	p.caller.SurfaceRelease(released.handle)
}

// PreprocessShader answers libs/wgsl/preprocessor's Preprocess of the shader at path in
// files.
func (instance) PreprocessShader(files fs.FS, path string, defines []gfx.ShaderDefine) (string, error) {
	return preprocessor.Preprocess(files, path, defines)
}

// Release releases wgpu-native's instance, from gfx's Destroy, once its
// adapters and devices are released; a later adapter request creates
// another.
func (i instance) Release() {
	p := i.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	if p.instance != 0 {
		p.caller.InstanceRelease(p.instance)
		p.instance = 0
	}
	p.caller.Free()
}

// nativeBackend answers the instance's backends and the adapter request's
// backend type for Config.Backend: Vulkan, Metal or DX12, or, for zero,
// every one of them and no type. Any other backend answers an error.
func nativeBackend(backend gfx.Backend) (wgpu.InstanceBackend, wgpu.BackendType, error) {
	switch backend {
	case gfx.BackendEmpty:
		return wgpu.InstanceBackendVulkan | wgpu.InstanceBackendMetal | wgpu.InstanceBackendDX12, wgpu.BackendTypeUndefined, nil
	case gfx.BackendVulkan:
		return wgpu.InstanceBackendVulkan, wgpu.BackendTypeVulkan, nil
	case gfx.BackendMetal:
		return wgpu.InstanceBackendMetal, wgpu.BackendTypeMetal, nil
	case gfx.BackendDX12:
		return wgpu.InstanceBackendDX12, wgpu.BackendTypeD3D12, nil
	}
	return 0, 0, fmt.Errorf("wgpunative: backend %d is GL, the browser's WebGPU or gfx's software backend, which the plugin never chooses", backend)
}

// backendTypeName names an adapter request's backend type.
func backendTypeName(backendType wgpu.BackendType) string {
	switch backendType {
	case wgpu.BackendTypeVulkan:
		return "Vulkan"
	case wgpu.BackendTypeMetal:
		return "Metal"
	case wgpu.BackendTypeD3D12:
		return "DX12"
	}
	return "wgpu-native's choice of backend"
}
