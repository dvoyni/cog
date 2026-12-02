package render

import (
	"fmt"
	"slices"
	"strings"

	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/render/internal/handle"
)

// Inspection is one frame written down in render's terms: its beat; its
// command lists by order; the textures, buffers and shaders it made and the
// writes into them; the temporaries it took from render's pools and the
// materials it versioned; the pipelines and bind groups it made; its
// reports; and its pass timings, when they were on. Frame.ReadInspection
// answers the one Frame.RequestInspection asked for, and
// render/rendertest's reader one for each frame gfx's recording adapter
// recorded, which gfx's recording cannot show all of: the reader leaves the
// temporaries, the versioned materials, each draw's Material and the pass
// timings empty, and its harness fills the beat and the reports from what
// it saw of the frame's beat. String writes it as text, for an agent to
// read.
type Inspection struct {
	Beat         metronome.Beat
	CommandLists []InspectedCommandList
	// MadeAssets are the textures, buffers and shaders whose gfx objects
	// the frame made, loaded, made from a slice or, for a texture, taken
	// from the pool when it had none free, in the order made.
	MadeAssets []InspectedAsset
	// Writes are the writes into the frame's textures and buffers that land
	// before its command lists: Inventory's, a made asset's first contents,
	// and a load's body, in the order written.
	Writes []InspectedWrite
	// TemporaryTextures, TemporaryBuffers and TemporaryMeshes are what the
	// frame's lists took from render's pools, each list's in the order
	// taken.
	TemporaryTextures []Texture
	TemporaryBuffers  []BufferRange
	TemporaryMeshes   []Mesh
	// VersionedMaterials are the materials a change after a draw versioned
	// in the frame, in the order versioned.
	VersionedMaterials []Material
	// MadePipelines and MadeBindGroups are the pipelines and bind groups
	// the frame made, in the order made: a first draw's or dispatch's.
	MadePipelines  []InspectedPipeline
	MadeBindGroups []InspectedBindGroup
	// Reports are the reports render logged while the frame recorded, in
	// the order logged.
	Reports []Report
	// PassTimings are the timings of the frame's passes and compute passes,
	// as Frame.ReadPassTimings answers them, when the frame was timed.
	PassTimings []PassTiming
}

// String writes the inspection as text, for an agent to read: the frame's
// beat, its tick and the tick it interpolates; each command list, by
// order, with its passes, compute passes, copies, buffer clears and
// readbacks in the order recorded, each pass with its targets and its
// draws, each draw under the pass parameters and the material it drew
// with, written again only where they change, a material with its render
// state and its parameters, and each compute pass with its dispatches; the
// assets made, a loaded one by its path, the writes, the temporaries taken
// and the materials versioned; the pipelines and bind groups made; the
// reports; and the pass timings, when the frame was timed. Equal lines in
// a row, such as a run of equal draws, are written once and counted. A
// handle is written by its kind, slot and generation, such as "texture
// 3.1", a uniform block's bytes in hex, four to a word, and a render
// state's and a sampler's fields only where they are not their defaults.
func (i Inspection) String() string {
	var text inspectionText
	text.writeLine("frame %d, interpolated tick %d", i.Beat.Tick, i.Beat.InterpolatedTick)
	for index := range i.CommandLists {
		text.beginSection()
		i.CommandLists[index].write(&text, index+1)
	}
	text.beginSection()
	for _, asset := range i.MadeAssets {
		text.writeLine("  made %s", asset.describe())
	}
	for _, write := range i.Writes {
		text.writeLine("  wrote %s", write.describe())
	}
	for _, texture := range i.TemporaryTextures {
		text.writeLine("  took temporary %s", handle.Describe(texture))
	}
	for _, buffer := range i.TemporaryBuffers {
		text.writeLine("  took temporary %s", buffer.describe())
	}
	for _, mesh := range i.TemporaryMeshes {
		text.writeLine("  took temporary %s", handle.Describe(mesh))
	}
	for _, material := range i.VersionedMaterials {
		text.writeLine("  versioned %s", handle.Describe(material))
	}
	text.beginSection()
	for _, pipeline := range i.MadePipelines {
		text.writeLine("  made pipeline of %s", pipeline.describe())
	}
	for _, bindGroup := range i.MadeBindGroups {
		text.writeLine("  made bind group of %s", describeEnum(bindGroupKindNames, bindGroup.Kind))
	}
	text.beginSection()
	for _, report := range i.Reports {
		text.writeLine("  ! %s", report.Error())
	}
	if len(i.PassTimings) > 0 {
		text.beginSection()
		text.writeLine("  pass timings")
	}
	for _, timing := range i.PassTimings {
		text.writeLine("    %s", timing.describe())
	}
	return text.finish()
}

// InspectedCommandList is one command list of an inspected frame: its
// label; and its passes, its compute passes, its copies and buffer clears
// and its readbacks, each in the order recorded, its Position saying where
// it stands among all four.
type InspectedCommandList struct {
	Label         string
	Passes        []InspectedPass
	ComputePasses []InspectedComputePass
	Copies        []InspectedCopy
	Readbacks     []InspectedReadback
}

// nextPosition answers the position in l of the pass, compute pass, copy or
// readback recorded next: how many it holds.
func (l *InspectedCommandList) nextPosition() int {
	return len(l.Passes) + len(l.ComputePasses) + len(l.Copies) + len(l.Readbacks)
}

// write writes l, the number-th command list of its frame, to text, as
// Inspection.String does: its passes, compute passes, copies and readbacks
// by their positions.
func (l *InspectedCommandList) write(text *inspectionText, number int) {
	text.writeLine("  list %d %q", number, l.Label)
	var passIndex, computePassIndex, copyIndex, readbackIndex int
	for position := range l.nextPosition() {
		switch {
		case passIndex < len(l.Passes) && l.Passes[passIndex].Position == position:
			l.Passes[passIndex].write(text)
			passIndex++
		case computePassIndex < len(l.ComputePasses) && l.ComputePasses[computePassIndex].Position == position:
			l.ComputePasses[computePassIndex].write(text)
			computePassIndex++
		case copyIndex < len(l.Copies) && l.Copies[copyIndex].Position == position:
			text.writeLine("    %s", l.Copies[copyIndex].describe())
			copyIndex++
		case readbackIndex < len(l.Readbacks) && l.Readbacks[readbackIndex].Position == position:
			readback := l.Readbacks[readbackIndex]
			text.writeLine("    readback %s", describeBufferOrRegion(readback.SourceBuffer, readback.SourceTexture, readback.SourceRegion))
			readbackIndex++
		}
	}
}

// InspectedPass is one pass of an inspected command list: its position,
// its index among the list's passes, compute passes, copies and readbacks,
// in the order recorded; its label; its colour targets and depth-stencil
// target with their loads, stores and resolves, a window's at mip level and
// layer zero; and its draws, in the order recorded.
type InspectedPass struct {
	Position     int
	Label        string
	ColorTargets []ColorTarget
	DepthStencil DepthStencilTarget
	Draws        []InspectedDraw
}

// write writes p to text, as Inspection.String does: its targets, then each
// draw, under its pass parameters and its material, each written where it
// differs from the draw's before it, a material again after pass
// parameters.
func (p *InspectedPass) write(text *inspectionText) {
	targets := make([]string, 0, len(p.ColorTargets)+1)
	for _, target := range p.ColorTargets {
		targets = append(targets, target.describe())
	}
	if p.DepthStencil.Texture != (Texture{}) {
		targets = append(targets, p.DepthStencil.describe())
	}
	text.writeLine("    pass %q → %s", p.Label, strings.Join(targets, " · "))
	var passParameters, material []string
	for index := range p.Draws {
		draw := &p.Draws[index]
		if drawPassParameters := describeParameters(draw.PassParameters); !slices.Equal(drawPassParameters, passParameters) {
			for _, parameter := range drawPassParameters {
				text.writeLine("      pass parameter %s", parameter)
			}
			passParameters = drawPassParameters
			material = nil
		}
		if drawMaterial := append([]string{draw.Material.describe()}, describeParameters(draw.Material.Parameters)...); !slices.Equal(drawMaterial, material) {
			text.writeLine("      %s", drawMaterial[0])
			for _, parameter := range drawMaterial[1:] {
				text.writeLine("        parameter %s", parameter)
			}
			material = drawMaterial
		}
		text.writeLine("        %s", draw.describe())
	}
}

// InspectedDraw is one draw of an inspected pass: the material it drew with;
// its pass parameters, one for each binding of its shader's @group(0), and
// its draw parameters, one for each of @group(2), by binding number; its
// instance buffers, each a range of a buffer at the offset it was bound,
// with no size, in the order bound; and its counts, an indexed draw's
// IndexCount and any other's VertexCount, with its instances.
type InspectedDraw struct {
	Material                                              InspectedMaterial
	PassParameters, DrawParameters                        []InspectedParameter
	InstanceBuffers                                       []BufferRange
	VertexCount, IndexCount, InstanceCount, FirstInstance uint32
}

// describe answers d as an inspection's text writes it: its counts, its
// instance buffers and its draw parameters.
func (d *InspectedDraw) describe() string {
	description := fmt.Sprintf("draw vertex count %d", d.VertexCount)
	if d.IndexCount != 0 {
		description = fmt.Sprintf("draw index count %d", d.IndexCount)
	}
	description += fmt.Sprintf(", instance count %d", d.InstanceCount)
	if d.FirstInstance != 0 {
		description += fmt.Sprintf(", first instance %d", d.FirstInstance)
	}
	if len(d.InstanceBuffers) > 0 {
		buffers := make([]string, len(d.InstanceBuffers))
		for index, buffer := range d.InstanceBuffers {
			buffers[index] = buffer.describe()
		}
		description += " · instance buffers " + strings.Join(buffers, ", ")
	}
	if len(d.DrawParameters) > 0 {
		description += " · " + strings.Join(describeParameters(d.DrawParameters), ", ")
	}
	return description
}

// InspectedComputePass is one compute pass of an inspected command list: its
// position, as an InspectedPass's; its label; and its dispatches, in the
// order recorded.
type InspectedComputePass struct {
	Position   int
	Label      string
	Dispatches []InspectedDispatch
}

// write writes p to text, as Inspection.String does: its label, then each
// dispatch.
func (p *InspectedComputePass) write(text *inspectionText) {
	text.writeLine("    compute pass %q", p.Label)
	for index := range p.Dispatches {
		text.writeLine("      %s", p.Dispatches[index].describe())
	}
}

// InspectedDispatch is one dispatch of an inspected compute pass: its
// shader, the compute function it ran, its parameters, one for each binding
// of its shader, by group and binding number, and its workgroup counts.
type InspectedDispatch struct {
	Shader     Shader
	EntryPoint string
	Parameters []InspectedParameter
	X, Y, Z    uint32
}

// describe answers d as an inspection's text writes it: its workgroup
// counts, its shader and compute function, and its parameters.
func (d *InspectedDispatch) describe() string {
	description := fmt.Sprintf("dispatch %d×%d×%d of %s, compute %s", d.X, d.Y, d.Z, handle.Describe(d.Shader), d.EntryPoint)
	if len(d.Parameters) > 0 {
		description += " · " + strings.Join(describeParameters(d.Parameters), ", ")
	}
	return description
}

// InspectedCopy is one copy or buffer clear of an inspected command list:
// its position, as an InspectedPass's; and its source and its destination,
// each a range of a buffer or a region of a texture, sizes filled in. A
// clear has no source, and zeroes its destination buffer's range. Of a copy
// between a buffer and a texture, the buffer's range gives its offset alone,
// its rows laid out as CommandList.CopyBufferToTexture says.
type InspectedCopy struct {
	Position                          int
	SourceBuffer, DestinationBuffer   BufferRange
	SourceTexture, DestinationTexture Texture
	SourceRegion, DestinationRegion   TextureRegion
}

// describe answers c as an inspection's text writes it: a copy from its
// source to its destination, or a clear of its destination.
func (c InspectedCopy) describe() string {
	destination := describeBufferOrRegion(c.DestinationBuffer, c.DestinationTexture, c.DestinationRegion)
	if c.SourceBuffer.Buffer == (Buffer{}) && c.SourceTexture == (Texture{}) {
		return "clear " + destination
	}
	return "copy " + describeBufferOrRegion(c.SourceBuffer, c.SourceTexture, c.SourceRegion) + " → " + destination
}

// InspectedReadback is one readback of an inspected command list: its
// position, as an InspectedPass's; and what it read, a range of a buffer,
// its size filled in, or a region of a texture, its size filled in.
type InspectedReadback struct {
	Position      int
	SourceBuffer  BufferRange
	SourceTexture Texture
	SourceRegion  TextureRegion
}

// describeBufferOrRegion answers what a copy, readback or write of an
// inspection names, as its text writes it: region of texture, or buffer's
// range where texture is zero.
func describeBufferOrRegion(buffer BufferRange, texture Texture, region TextureRegion) string {
	if texture == (Texture{}) {
		return buffer.describe()
	}
	return region.describe(texture)
}

// InspectedMaterial is a material as a draw drew with it: the material,
// which render/rendertest's reader leaves zero; its shader, the functions
// its stages ran, an empty fragment one meaning none, its render state, of
// the colour targets the pass has, each value its field's default spelt
// zero, as a State's zero value spells it, and its parameters, one for
// each binding of its shader's @group(1), by binding number.
type InspectedMaterial struct {
	Material                             Material
	Shader                               Shader
	VertexEntryPoint, FragmentEntryPoint string
	State                                State
	Parameters                           []InspectedParameter
}

// describe answers m as an inspection's text writes it: the material, or
// "material" where its handle is zero, then its shader, functions and render
// state, as an InspectedPipeline's, its parameters left to the lines after.
func (m *InspectedMaterial) describe() string {
	name := "material"
	if m.Material != (Material{}) {
		name = handle.Describe(m.Material)
	}
	pipeline := InspectedPipeline{Shader: m.Shader, VertexEntryPoint: m.VertexEntryPoint, FragmentEntryPoint: m.FragmentEntryPoint, State: m.State}
	return name + " of " + pipeline.describe()
}

// InspectedParameter is the value a draw or dispatch bound to one binding,
// a pass's, its material's or its own, by the binding's name, group and
// number: a texture as the view the binding saw of it, its counts,
// dimension and aspect filled in; a sampler, each field at its default
// spelt zero; a range of a buffer, its size filled in, at the offset it
// bound, a dynamic offset included; or the bytes of a uniform block set as
// a value, or bound to a temporary buffer, as the frame's submit found
// them. Default says the binding drew render's default, unbound, refused or
// naming an asset since freed, and holds nothing else.
type InspectedParameter struct {
	Name           string
	Group, Binding uint32
	Default        bool
	TextureView    TextureView
	Sampler        SamplerDescriptor
	Buffer         BufferRange
	Uniform        []byte
}

// describe answers p as an inspection's text writes it: its binding, its
// group and number before its name as WGSL declares it, and its value:
// "default", a view of a texture, a range of a buffer, a uniform block's
// bytes in hex, four to a word, or a sampler.
func (p *InspectedParameter) describe() string {
	var value string
	switch {
	case p.Default:
		value = "default"
	case p.TextureView.Texture != (Texture{}):
		value = p.TextureView.describe()
	case p.Buffer.Buffer != (Buffer{}):
		value = p.Buffer.describe()
	case p.Uniform != nil:
		var words strings.Builder
		words.WriteString("uniform")
		for start := 0; start < len(p.Uniform); start += 4 {
			fmt.Fprintf(&words, " %x", p.Uniform[start:min(start+4, len(p.Uniform))])
		}
		value = words.String()
	default:
		value = p.Sampler.describe()
	}
	return fmt.Sprintf("@group(%d) @binding(%d) %s = %s", p.Group, p.Binding, p.Name, value)
}

// describeParameters answers each of parameters described, in their order.
func describeParameters(parameters []InspectedParameter) []string {
	descriptions := make([]string, len(parameters))
	for index := range parameters {
		descriptions[index] = parameters[index].describe()
	}
	return descriptions
}

// InspectedAsset is a texture, a buffer or a shader whose gfx object an
// inspected frame made, named by its handle, with its label: a loaded
// asset's path, or the label its maker gave.
type InspectedAsset struct {
	Texture Texture
	Buffer  Buffer
	Shader  Shader
	Label   string
}

// describe answers a as an inspection's text writes it: its handle and its
// label.
func (a InspectedAsset) describe() string {
	name := handle.Describe(a.Shader)
	switch {
	case a.Texture != (Texture{}):
		name = handle.Describe(a.Texture)
	case a.Buffer != (Buffer{}):
		name = handle.Describe(a.Buffer)
	}
	return fmt.Sprintf("%s %q", name, a.Label)
}

// InspectedWrite is a write into a texture or a buffer of an inspected
// frame: a range of a buffer, or a region of one mip level of a texture,
// over LayerCount layers from the region's.
type InspectedWrite struct {
	Buffer     BufferRange
	Texture    Texture
	Region     TextureRegion
	LayerCount uint32
}

// describe answers w as an inspection's text writes it: the range or region
// written, and its layers where it writes more than one.
func (w InspectedWrite) describe() string {
	description := describeBufferOrRegion(w.Buffer, w.Texture, w.Region)
	if w.LayerCount > 1 {
		description += fmt.Sprintf(" over %d layers", w.LayerCount)
	}
	return description
}

// InspectedPipeline is a pipeline an inspected frame made: its shader, the
// zero Shader for render's own, such as its mip shader; a render pipeline's
// vertex and fragment functions and its render state, as an
// InspectedMaterial's; or a compute pipeline's compute function.
type InspectedPipeline struct {
	Shader                               Shader
	VertexEntryPoint, FragmentEntryPoint string
	State                                State
	ComputeEntryPoint                    string
}

// describe answers p as an inspection's text writes it: its shader, or
// "render's own shader" for the zero Shader, then a compute pipeline's
// function, or a render pipeline's functions, "no fragment stage" for an
// empty fragment function, and its render state.
func (p InspectedPipeline) describe() string {
	shader := "render's own shader"
	if p.Shader != (Shader{}) {
		shader = handle.Describe(p.Shader)
	}
	if p.ComputeEntryPoint != "" {
		return fmt.Sprintf("%s, compute %s", shader, p.ComputeEntryPoint)
	}
	fragment := "no fragment stage"
	if p.FragmentEntryPoint != "" {
		fragment = "fragment " + p.FragmentEntryPoint
	}
	return fmt.Sprintf("%s, vertex %s, %s · %s", shader, p.VertexEntryPoint, fragment, p.State.describe())
}

// InspectedBindGroup is a bind group an inspected frame made, by what it
// binds.
type InspectedBindGroup struct {
	Kind BindGroupKind
}
