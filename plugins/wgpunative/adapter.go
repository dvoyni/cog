//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"
	"reflect"
	"strings"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// adapter is wgpu-native's adapter as gfx's, its information, features and
// limits read once, when it was found.
type adapter struct {
	plugin   *Plugin
	handle   wgpu.Adapter
	info     gfx.AdapterInfo
	features gfx.FeatureFlags
	limits   gfx.Limits
}

// newAdapter answers handle as gfx's adapter, reading its information,
// features and limits through p's caller, under p's mutex.
func newAdapter(p *Plugin, handle wgpu.Adapter) *adapter {
	c := &p.caller
	c.Reset()
	a := &adapter{plugin: p, handle: handle}
	info := wgpu.New[wgpu.AdapterInfo](c)
	if c.AdapterGetInfo(handle, info) == wgpu.StatusSuccess {
		a.info = adapterInfo(info)
		c.AdapterInfoFreeMembers(*info)
	}
	supported := wgpu.New[wgpu.SupportedFeatures](c)
	c.AdapterGetFeatures(handle, supported)
	a.features = featureFlags(wgpu.View[wgpu.FeatureName](supported.Features, supported.FeatureCount))
	c.SupportedFeaturesFreeMembers(*supported)
	limits := wgpu.New[wgpu.Limits](c)
	if c.AdapterGetLimits(handle, limits) == wgpu.StatusSuccess {
		a.limits = gfxLimits(limits)
	}
	return a
}

// Info answers the adapter's information. wgpu-native gives no vendor's
// name, so Vendor is empty; its driver's name is Driver. Metal answers no
// VendorID nor DeviceID, both zero.
func (a *adapter) Info() gfx.AdapterInfo { return a.info }

// Features answers the adapter's features that gfx names.
func (a *adapter) Features() gfx.FeatureFlags { return a.features }

// Limits answers the adapter's limits. wgpu-native neither reports nor
// enforces MaxBindGroupsPlusVertexBuffers, which it answers zero.
func (a *adapter) Limits() gfx.Limits { return a.limits }

// RequestDevice requests wgpu-native's device with descriptor's features and
// limits, and answers it. The limits gfx's Limits lacks are left at
// wgpu-native's base for the adapter. A feature or limit the adapter lacks
// answers an error naming it, and so does wgpu-native refusing the device.
// The device's lost and uncaptured-error callbacks are always set: wgpu-native
// panics on an uncaptured error with none.
func (a *adapter) RequestDevice(descriptor gfx.DeviceDescriptor) (gfx.BackendDevice, error) {
	if missing := descriptor.RequiredFeatures &^ a.features; missing != 0 {
		return nil, fmt.Errorf("wgpunative: the adapter lacks the features %#x", uint64(missing))
	}
	if err := checkLimits(descriptor.RequiredLimits, a.limits); err != nil {
		return nil, err
	}
	p := a.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	c := &p.caller
	c.Reset()
	created := &device{plugin: p, adapter: a.handle, logger: p.logger}
	created.key = devices.add(created)
	features := nativeFeatures(descriptor.RequiredFeatures)
	required := wgpu.Slice[wgpu.FeatureName](c, len(features))
	copy(required, features)
	limits := wgpu.New[wgpu.Limits](c)
	*limits = nativeLimits(descriptor.RequiredLimits)
	native := wgpu.New[wgpu.DeviceDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.RequiredFeatureCount = uintptr(len(required))
	if len(required) > 0 {
		native.RequiredFeatures = &required[0]
	}
	native.RequiredLimits = limits
	native.DeviceLostCallbackInfo = wgpu.DeviceLostCallbackInfo{Mode: wgpu.CallbackModeAllowSpontaneous, Callback: callbacks().deviceLost, Userdata1: created.key}
	native.UncapturedErrorCallbackInfo = wgpu.UncapturedErrorCallbackInfo{Callback: callbacks().uncapturedError, Userdata1: created.key}
	answer := &request{}
	requestKey := requests.add(answer)
	defer requests.remove(requestKey)
	c.AdapterRequestDevice(a.handle, native, wgpu.RequestDeviceCallbackInfo{Mode: wgpu.CallbackModeAllowSpontaneous, Callback: callbacks().requestDevice, Userdata1: requestKey})
	switch {
	case !answer.called:
		devices.remove(created.key)
		return nil, fmt.Errorf("wgpunative: wgpu-native answered nothing to the device's request")
	case wgpu.RequestDeviceStatus(answer.status) != wgpu.RequestDeviceStatusSuccess:
		devices.remove(created.key)
		return nil, fmt.Errorf("wgpunative: requesting the device: %s", answer.message)
	}
	created.handle = wgpu.Device(answer.handle)
	created.queue = c.DeviceGetQueue(created.handle)
	return created, nil
}

// Release releases wgpu-native's adapter, whose devices are released first.
func (a *adapter) Release() {
	p := a.plugin
	p.mutex.Lock()
	defer p.mutex.Unlock()
	p.caller.AdapterRelease(a.handle)
}

// adapterInfo answers wgpu-native's adapter information as gfx's.
// wgpu-native fills vendor with the driver's name and description with the
// driver's information, and gives no vendor's name. The plugin's tests
// replace it to stand for a machine whose only adapter is a CPU one.
var adapterInfo = func(info *wgpu.AdapterInfo) gfx.AdapterInfo {
	return gfx.AdapterInfo{
		Name:       info.Device.String(),
		VendorID:   info.VendorID,
		DeviceID:   info.DeviceID,
		DeviceType: deviceTypes[info.AdapterType],
		Driver:     info.Vendor.String(),
		DriverInfo: info.Description.String(),
		Backend:    backends[info.BackendType],
	}
}

// deviceTypes are gfx's device types by wgpu-native's adapter types; an
// unknown one is gfx.DeviceTypeOther.
var deviceTypes = map[wgpu.AdapterType]gfx.DeviceType{
	wgpu.AdapterTypeDiscreteGPU:   gfx.DeviceTypeDiscreteGPU,
	wgpu.AdapterTypeIntegratedGPU: gfx.DeviceTypeIntegratedGPU,
	wgpu.AdapterTypeCPU:           gfx.DeviceTypeCPU,
}

// backends are gfx's backends by wgpu-native's backend types; one gfx does
// not name is gfx.BackendEmpty.
var backends = map[wgpu.BackendType]gfx.Backend{
	wgpu.BackendTypeVulkan:   gfx.BackendVulkan,
	wgpu.BackendTypeMetal:    gfx.BackendMetal,
	wgpu.BackendTypeD3D12:    gfx.BackendDX12,
	wgpu.BackendTypeOpenGL:   gfx.BackendGL,
	wgpu.BackendTypeOpenGLES: gfx.BackendGL,
	wgpu.BackendTypeWebGPU:   gfx.BackendBrowserWebGPU,
}

// featureNames are the features wgpu-native names for each of gfx's:
// webgpu.h's, and wgpu.h's native features for 64-bit floats, 64-bit vertex
// attributes and subgroups. gfx.FeatureFlagMultiDrawIndirect is none of
// them: wgpu offers multi-draw on every adapter, with no feature to request.
var featureNames = []struct {
	flag gfx.FeatureFlags
	name wgpu.FeatureName
}{
	{gfx.FeatureFlagDepthClipControl, wgpu.FeatureNameDepthClipControl},
	{gfx.FeatureFlagDepth32FloatStencil8, wgpu.FeatureNameDepth32FloatStencil8},
	{gfx.FeatureFlagTextureCompressionBC, wgpu.FeatureNameTextureCompressionBC},
	{gfx.FeatureFlagTextureCompressionETC2, wgpu.FeatureNameTextureCompressionETC2},
	{gfx.FeatureFlagTextureCompressionASTC, wgpu.FeatureNameTextureCompressionASTC},
	{gfx.FeatureFlagIndirectFirstInstance, wgpu.FeatureNameIndirectFirstInstance},
	{gfx.FeatureFlagShaderF16, wgpu.FeatureNameShaderF16},
	{gfx.FeatureFlagRG11B10UfloatRenderable, wgpu.FeatureNameRG11B10UfloatRenderable},
	{gfx.FeatureFlagBGRA8UnormStorage, wgpu.FeatureNameBGRA8UnormStorage},
	{gfx.FeatureFlagFloat32Filterable, wgpu.FeatureNameFloat32Filterable},
	{gfx.FeatureFlagTimestampQuery, wgpu.FeatureNameTimestampQuery},
	{gfx.FeatureFlagShaderFloat64, wgpu.NativeFeatureShaderF64},
	{gfx.FeatureFlagVertexAttribute64bit, wgpu.NativeFeatureVertexAttribute64bit},
	{gfx.FeatureFlagSubgroupOperations, wgpu.NativeFeatureSubgroup},
	{gfx.FeatureFlagSubgroupBarrier, wgpu.NativeFeatureSubgroupBarrier},
}

// featureFlags answers the flags of gfx's features among names, with
// gfx.FeatureFlagMultiDrawIndirect, which every adapter offers.
func featureFlags(names []wgpu.FeatureName) gfx.FeatureFlags {
	flags := gfx.FeatureFlagMultiDrawIndirect
	for _, name := range names {
		for _, feature := range featureNames {
			if feature.name == name {
				flags |= feature.flag
			}
		}
	}
	return flags
}

// nativeFeatures answers the names wgpu-native is asked for flags with.
func nativeFeatures(flags gfx.FeatureFlags) []wgpu.FeatureName {
	var names []wgpu.FeatureName
	for _, feature := range featureNames {
		if flags&feature.flag != 0 {
			names = append(names, feature.name)
		}
	}
	return names
}

// gfxLimits answers wgpu-native's limits as gfx's, each field of gfx.Limits
// read from wgpu.Limits' field of the same name.
func gfxLimits(native *wgpu.Limits) gfx.Limits {
	var limits gfx.Limits
	to, from := reflect.ValueOf(&limits).Elem(), reflect.ValueOf(native).Elem()
	for index := range to.NumField() {
		to.Field(index).SetUint(from.FieldByName(to.Type().Field(index).Name).Uint())
	}
	return limits
}

// nativeLimits answers gfx's limits as wgpu-native's, each field of
// wgpu.Limits that gfx.Limits has read from it, and the rest undefined,
// which wgpu-native takes as its base for the adapter.
func nativeLimits(limits gfx.Limits) wgpu.Limits {
	var native wgpu.Limits
	to, from := reflect.ValueOf(&native).Elem(), reflect.ValueOf(limits)
	for index := range to.NumField() {
		field := to.Type().Field(index)
		if field.Type.Kind() != reflect.Uint32 && field.Type.Kind() != reflect.Uint64 {
			continue
		}
		switch value := from.FieldByName(field.Name); {
		case value.IsValid():
			to.Field(index).SetUint(value.Uint())
		case field.Type.Kind() == reflect.Uint32:
			to.Field(index).SetUint(uint64(wgpu.LimitU32Undefined))
		default:
			to.Field(index).SetUint(wgpu.LimitU64Undefined)
		}
	}
	return native
}

// checkLimits answers an error naming the first of required's limits beyond
// supported's: a maximum above it, or an alignment below it.
// MaxBindGroupsPlusVertexBuffers, which wgpu-native neither reports nor
// enforces, is not checked.
func checkLimits(required, supported gfx.Limits) error {
	asked, offered := reflect.ValueOf(required), reflect.ValueOf(supported)
	for index := range asked.NumField() {
		name := asked.Type().Field(index).Name
		if name == "MaxBindGroupsPlusVertexBuffers" {
			continue
		}
		value, limit := asked.Field(index).Uint(), offered.Field(index).Uint()
		if alignment := strings.HasPrefix(name, "Min"); alignment && value < limit || !alignment && value > limit {
			return fmt.Errorf("wgpunative: the required %s %d is beyond the adapter's %d", name, value, limit)
		}
	}
	return nil
}
