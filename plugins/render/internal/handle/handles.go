// Package handle holds render's handle types, which render names with
// public aliases, the slot map that hands out their slots, and the functions
// that write a handle into a gfx object's label and read it back, which only
// render and render/rendertest reach: rendertest's reader makes the handle it
// finds behind a gfx object from the label render gave that object.
package handle

import (
	"fmt"
	"strconv"
	"strings"
)

// handle is what every one of render's handles is: a slot in a SlotMap and
// the generation the slot was handed out under, never zero, so the zero
// handle names none. Each handle type embeds it, so they stay distinct types.
type handle struct{ index, generation uint32 }

// Handle is a handle type: one embedding handle alone, with the kind of asset
// it names in the labels of its gfx objects.
type Handle interface {
	~struct{ handle }
	// labelKind answers the kind of asset the handle names, such as
	// "texture", in the labels of its gfx objects.
	labelKind() string
}

// Texture names one of render's textures: pointer-free and comparable, its
// zero value naming none.
type Texture struct{ handle }

// labelKind answers "texture", the kind its gfx textures' labels name.
func (Texture) labelKind() string { return "texture" }

// Buffer names one of render's buffers: pointer-free and comparable, its
// zero value naming none.
type Buffer struct{ handle }

// labelKind answers "buffer", the kind its gfx buffers' labels name.
func (Buffer) labelKind() string { return "buffer" }

// Shader names one of render's shaders: pointer-free and comparable, its
// zero value naming none.
type Shader struct{ handle }

// labelKind answers "shader", the kind its gfx shader modules' labels name.
func (Shader) labelKind() string { return "shader" }

// Mesh names one of render's meshes: pointer-free and comparable, its zero
// value naming none.
type Mesh struct{ handle }

// labelKind answers "mesh", the kind a mesh's reports name.
func (Mesh) labelKind() string { return "mesh" }

// Material names one of render's materials: pointer-free and comparable, its
// zero value naming none.
type Material struct{ handle }

// labelKind answers "material", the kind a material's reports name.
func (Material) labelKind() string { return "material" }

// Readback names one of render's readbacks in flight: pointer-free and
// comparable, its zero value naming none.
type Readback struct{ handle }

// labelKind answers "readback", the kind a readback's reports name.
func (Readback) labelKind() string { return "readback" }

// TemporaryChunkLabel is the label render gives each chunk of its temporary
// arena, after the buffer handle MakeLabel names, so a reader of gfx's calls
// tells a chunk from a buffer a user made.
const TemporaryChunkLabel = "render: a chunk of the temporary arena"

// StagingBufferLabel is the label render gives each buffer of its staging
// pool, which readbacks and pass timings are copied into, so a reader of
// gfx's calls tells one from a buffer a user made.
const StagingBufferLabel = "render: a staging buffer"

// PassTimingsLabel is the label render gives what it reads pass timings back
// with: its closing command list, each timed frame's query set, and the
// buffer that query set is resolved into, so a reader of gfx's calls leaves
// them out.
const PassTimingsLabel = "render: pass timings"

// The labels render gives its bind groups, by what they bind, so a reader of
// gfx's calls tells one kind from another: a material's own, one of pass,
// draw or compute parameters, the default of a group nothing is set to, and
// one of render's mip generation.
const (
	MaterialBindGroupLabel  = "render: a material's bind group"
	ParameterBindGroupLabel = "render: a bind group of pass or draw parameters"
	DefaultBindGroupLabel   = "render: the default bind group"
	MipBindGroupLabel       = "render: a bind group of mips"
)

// Describe answers h as text names it: the kind of asset it names, its slot
// and the generation the slot was handed out under, such as "texture 3.1".
func Describe[H Handle](h H) string {
	key := struct{ handle }(h).handle
	return fmt.Sprintf("%s %d.%d", h.labelKind(), key.index, key.generation)
}

// MakeLabel answers the label of the gfx object behind h, naming h as
// Describe does and then label, the one its user gave.
func MakeLabel[H Handle](h H, label string) string {
	return "render " + Describe(h) + ": " + label
}

// ParseLabel answers the handle a gfx object's label names, and false for a
// label MakeLabel did not make for an H.
func ParseLabel[H Handle](label string) (H, bool) {
	h, _, ok := SplitLabel[H](label)
	return h, ok
}

// SplitLabel answers the handle a gfx object's label names and the label its
// user gave, which MakeLabel joined, and false for a label MakeLabel did not
// make for an H. It allocates nothing.
func SplitLabel[H Handle](label string) (H, string, bool) {
	var h H
	rest, renderFound := strings.CutPrefix(label, "render ")
	rest, kindFound := strings.CutPrefix(rest, h.labelKind())
	keyText, userLabel, _ := strings.Cut(rest, ": ")
	keyText, spaceFound := strings.CutPrefix(keyText, " ")
	indexText, generationText, dotFound := strings.Cut(keyText, ".")
	index, indexErr := strconv.ParseUint(indexText, 10, 32)
	generation, generationErr := strconv.ParseUint(generationText, 10, 32)
	if !renderFound || !kindFound || !spaceFound || !dotFound || indexErr != nil || generationErr != nil {
		return h, "", false
	}
	return H{handle{index: uint32(index), generation: uint32(generation)}}, userLabel, true
}
