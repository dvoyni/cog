//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"
	"strings"

	"github.com/dvoyni/cog/libs/shaderreflection"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// shaderModule is wgpu-native's shader module at a gfx index, and what
// libs/shaderreflection reflected of its WGSL, under the device's mutex.
type shaderModule struct {
	handle     wgpu.ShaderModule
	reflection shaderreflection.Module
}

// CreateShaderModule reflects the module's WGSL through libs/shaderreflection,
// whose naga parses and validates it, and creates wgpu-native's module of it,
// stored at module's index with its reflection. Invalid WGSL answers naga's
// error, naming the problem, and reaches no wgpu-native call. wgpu-native's
// module is labelled with descriptor's label, each colon a semicolon, as
// its own errors name it.
func (d *device) CreateShaderModule(module gfx.ShaderModule, descriptor gfx.ShaderModuleDescriptor) error {
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	reflection, err := shaderreflection.Reflect(descriptor.WGSL)
	if err != nil {
		return fmt.Errorf("wgpunative: the shader module's WGSL: %w", err)
	}
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	c := &d.caller
	c.Reset()
	source := wgpu.New[wgpu.ShaderSourceWGSL](c)
	source.Chain.SType = wgpu.STypeShaderSourceWGSL
	source.Code = c.String(descriptor.WGSL)
	native := wgpu.New[wgpu.ShaderModuleDescriptor](c)
	native.NextInChain = &source.Chain
	// DX12's DXC takes the label as the source's file name, and fails to
	// compile a module whose label holds a colon and no slash, such as
	// render's "render shader 0.1: lit.wgsl", "error reading" it.
	native.Label = c.String(strings.ReplaceAll(descriptor.Label, ":", ";"))
	*d.shaderModules.Grow(module.Index()) = shaderModule{handle: c.DeviceCreateShaderModule(d.handle, native), reflection: reflection}
	return d.lossError()
}

// ReleaseShaderModule releases the module stored at module's index, with its
// reflection; wgpu-native keeps it while a pipeline made of it lives.
func (d *device) ReleaseShaderModule(module gfx.ShaderModule) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if slot := d.shaderModules.At(module.Index()); slot != nil {
		d.releaseShaderModule(slot)
	}
}

// releaseShaderModule releases the module in slot, if there is one, and
// empties the slot, under the device's mutex.
func (d *device) releaseShaderModule(slot *shaderModule) {
	if slot.handle != 0 {
		d.caller.ShaderModuleRelease(slot.handle)
		*slot = shaderModule{}
	}
}

// storedShaderModule answers the slot of the module stored at handle's index,
// or an error when it holds none, under the device's mutex.
func (d *device) storedShaderModule(handle gfx.ShaderModule) (*shaderModule, error) {
	if slot := d.shaderModules.At(handle.Index()); slot != nil && slot.handle != 0 {
		return slot, nil
	}
	return nil, fmt.Errorf("wgpunative: %v holds no shader module", handle)
}

// reflection answers what was reflected of the module stored at module's
// index, or an error when it holds none.
func (d *device) reflection(module gfx.ShaderModule) (shaderreflection.Module, error) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	slot, err := d.storedShaderModule(module)
	if err != nil {
		return shaderreflection.Module{}, err
	}
	return slot.reflection, nil
}

// entryPoint answers the slot of the module stored at module's index, and the
// reflection of its entry point of stage named name, or of its one entry
// point of stage when name is empty, under the device's mutex.
func (d *device) entryPoint(module gfx.ShaderModule, stage gfx.ShaderStageFlags, name string) (*shaderModule, *shaderreflection.EntryPoint, error) {
	slot, err := d.storedShaderModule(module)
	if err != nil {
		return nil, nil, err
	}
	entryPoint, err := slot.reflection.EntryPoint(stage, name)
	return slot, entryPoint, err
}

// reflectedEntryPoint answers the reflection of module's entry point of
// stage named name, or of its one entry point of stage when name is empty.
func (d *device) reflectedEntryPoint(module gfx.ShaderModule, stage gfx.ShaderStageFlags, name string) (*shaderreflection.EntryPoint, error) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	_, entryPoint, err := d.entryPoint(module, stage, name)
	return entryPoint, err
}

// ReflectRenderPipelineLayout answers the layouts WebGPU's "auto" builds of
// the bindings the vertex entry point and the fragment one, when there is a
// fragment module, use, from their modules' reflections.
func (d *device) ReflectRenderPipelineLayout(descriptor gfx.RenderPipelineDescriptor) ([]gfx.BindGroupLayoutDescriptor, error) {
	vertex, err := d.reflectedEntryPoint(descriptor.Vertex.Module, gfx.ShaderStageFlagVertex, descriptor.Vertex.EntryPoint)
	if err != nil {
		return nil, err
	}
	stages := []*shaderreflection.EntryPoint{vertex}
	if descriptor.Fragment.Module != (gfx.ShaderModule{}) {
		fragment, err := d.reflectedEntryPoint(descriptor.Fragment.Module, gfx.ShaderStageFlagFragment, descriptor.Fragment.EntryPoint)
		if err != nil {
			return nil, err
		}
		stages = append(stages, fragment)
	}
	return shaderreflection.GroupLayouts(stages...), nil
}

// ReflectComputePipelineLayout answers the layouts WebGPU's "auto" builds of
// the bindings the compute entry point uses, from its module's reflection.
func (d *device) ReflectComputePipelineLayout(descriptor gfx.ComputePipelineDescriptor) ([]gfx.BindGroupLayoutDescriptor, error) {
	compute, err := d.reflectedEntryPoint(descriptor.Module, gfx.ShaderStageFlagCompute, descriptor.EntryPoint)
	if err != nil {
		return nil, err
	}
	return shaderreflection.GroupLayouts(compute), nil
}

// ReflectVertexInputs answers the inputs module's vertex entry point named
// entryPoint, or its one vertex entry point when entryPoint is empty, reads
// at a location, from its reflection.
func (d *device) ReflectVertexInputs(module gfx.ShaderModule, entryPoint string) ([]gfx.VertexInput, error) {
	vertex, err := d.reflectedEntryPoint(module, gfx.ShaderStageFlagVertex, entryPoint)
	if err != nil {
		return nil, err
	}
	return vertex.VertexInputs, nil
}

// ReflectBindings answers a copy of every binding module's reflection keeps,
// so the caller's changes reach no later answer.
func (d *device) ReflectBindings(module gfx.ShaderModule) ([]gfx.ShaderBinding, error) {
	reflection, err := d.reflection(module)
	if err != nil {
		return nil, err
	}
	return reflection.Bindings(), nil
}

// ReflectEntryPoints answers the name and stage of each entry point module's
// reflection keeps, in the order the module declares them.
func (d *device) ReflectEntryPoints(module gfx.ShaderModule) ([]gfx.ShaderEntryPoint, error) {
	reflection, err := d.reflection(module)
	if err != nil {
		return nil, err
	}
	return reflection.ShaderEntryPoints(), nil
}
