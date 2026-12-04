package canvas

import (
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// Assets is the task parameter a task reaches canvas's assets and tools
// through, declared in its signature as kernel.Read is:
//
//	func inspectOnKey(k *kernel.Kernel, event canvas.FrameEvent, assets canvas.Assets) kernel.NoResult
//
// It locks canvas's draw state and platform's FS for read, and, through
// the render.Frame and render.Inventory it holds, render's frame state, its
// asset table and gfx's Device, all for read, so tasks holding it run
// together, and with recording tasks. It is valid only while the task's job
// runs.
type Assets struct {
	state     kernel.Read[*drawState]
	files     kernel.Read[platform.FS]
	frame     render.Frame
	inventory render.Inventory
}

// Declare declares Assets' locks and answers it bound to what they guard.
func (Assets) Declare(access *kernel.Access) Assets {
	return Assets{
		state:     access.Read[*drawState](),
		files:     access.Read[platform.FS](),
		frame:     render.Frame{}.Declare(access),
		inventory: render.Inventory{}.Declare(access),
	}
}

// Preload loads image ahead of its first draw, so neither the caller's job
// nor the frame drawing it first decodes it: its file is acquired from
// render now, with render.Inventory.AcquireTextureInBackground, which
// decodes it in a job of render's own and writes it before the submit of
// the frame after, and canvas packs it as it is first drawn. A converted
// image's file is read through platform's FS and decoded in a job of
// canvas's own, scheduled once canvas next draws, and each frame of its
// sheet then converted in a job of its own, scheduled once the file is
// decoded, all on the kernel's workers, beside the frames canvas draws and
// the other files and frames preloaded, so its first draw only packs it. Preloaded answers when they are done.
// Those jobs run in the background: a worker takes one only when no other
// job is ready, so the frames drawn meanwhile wait at most for a decode or
// a conversion running. An image drawn first while its file is still
// decoding is decoded in that draw, as one not preloaded is, and a frame
// drawn first while its conversion is still queued or running is
// converted in that draw, from the file preloaded. An image preloaded and
// not yet drawn, or, for a converted image, preloaded since its path was
// last unloaded, is not loaded again, nor is the zero Image, the white
// texel, nor an image of a render texture, ImageFromTexture's, which loads
// nothing.
func (a Assets) Preload(image Image) {
	if image == (Image{}) {
		return
	}
	key := imageNames.findKey(image)
	if key.ofTexture {
		return
	}
	table := &a.state.Get().fileTable
	if key.options.Convert != nil {
		table.preloadConverted(image, key)
		return
	}
	table.preloadTexture(a.inventory, sourceKey{path: key.path, colorSpace: key.options.ColorSpace})
}

// Preloaded answers whether image's preload is done: false from the
// Preload of an image converting nothing until render has decoded its
// file, and of a converted image until its file is decoded and each frame
// of its sheet converted, or taken by a draw first, and true otherwise, so
// a loading screen that preloads its game's art holds until Preloaded
// answers true for each image. One never preloaded is done, as is one
// whose path was unloaded since, the zero Image and an image of a render
// texture. A file that cannot be decoded is done, and loads, and is
// reported, at its first draw. A converter that panics in its conversion
// job is logged by the kernel, and leaves its frame to its first draw,
// which converts it as it would one not preloaded.
func (a Assets) Preloaded(image Image) bool {
	if image == (Image{}) {
		return true
	}
	key := imageNames.findKey(image)
	if key.ofTexture {
		return true
	}
	table := &a.state.Get().fileTable
	if key.options.Convert != nil {
		return !table.isConverting(key.path, image)
	}
	return !table.isDecoding(a.inventory, sourceKey{path: key.path, colorSpace: key.options.ColorSpace})
}

// Unload unloads the images of path, or, when path ends in a slash, of
// every path in the folder it names, so Unload("level1/") unloads a
// level's art and not level10's: their regions of the sprite atlases are
// freed and their own textures released as canvas next draws, and a later
// draw loads them again. Their sizes ImageSize read are forgotten, and the
// reports canvas made of them once may be made again. Its mesh files are
// unloaded too, their buffers and meshes released as canvas next draws, so
// a game changing one puts its file again and unloads its path, and the next
// draw loads the new one; one that failed to load is loaded again at its
// next draw, and reported again if it fails.
func (a Assets) Unload(path string) {
	state := a.state.Get()
	state.fileTable.unload(a.inventory, state.reporter, path)
}

// ReloadChanged reloads every image file, font file and mesh file canvas
// read that changed since it read it, as fs.Stat answers its modification
// time and size, reading no file that did not, and calls render's
// Inventory.ReloadChanged, so the 2D materials' shaders and their includes
// reload in the same call. An embedded file never changes, so a game in
// development mounts its asset folder from disk above it; a memory mount
// stamps each put.
//
// The image files and mesh files are compared in the caller's job, and the
// path of each changed one unloaded as Unload unloads it, so the next draw
// reads it again, converts it and packs it, each Image of it kept, or loads
// it again, its MeshFile kept, and ImageSize reads its header again; one
// that fails is reported again. The font files are compared once the next
// frame is drawn, in a task of canvas's own under FontLibrary's write lock,
// under which a set's fonts are written: a set naming a changed file is
// made again of its descriptor, as WriteFontLibrary.MakeFontSet makes it,
// under the same FontSet, so its runs are laid out and their glyphs made
// anew, and the glyphs of its fonts before, their fields and their cells in
// the glyph atlas, are let go once the frame is drawn, and those fonts once
// its old layouts go idle. An icon's size, read as it was registered, is not read
// again.
//
// Nothing reloads by itself, which would stat every file every frame: a
// game binds ReloadChanged to a key, or a plugin of its own calls it every
// second. It and the task it asks for allocate only while they run.
func (a Assets) ReloadChanged() {
	a.inventory.ReloadChanged()
	state := a.state.Get()
	for _, changed := range state.fileTable.findChangedPaths(a.files.Get()) {
		a.Unload(changed)
	}
	state.fontReloadRequested.Store(true)
}

// ImageSize answers image's size in texels before it is drawn, its
// SourceRect's, or its sheet's frames', a converted image's before it is
// converted, read from its file's header alone,
// through platform's FS, and kept for its path until it is unloaded, and
// whether the header was read: false for a file that is missing or no
// image render loads, reported once for its path as
// ReportKindImageHeaderUnread, and for an image whose first frame does not
// lie within its file, which draws nothing. An image of a render texture,
// ImageFromTexture's, is measured on render's descriptor of the texture,
// false for one render does not hold. The zero Image, the white texel, is
// one texel.
func (a Assets) ImageSize(image Image) (m.Vec2, bool) {
	if image == (Image{}) {
		return m.Vec2{X: 1, Y: 1}, true
	}
	state := a.state.Get()
	key := imageNames.findKey(image)
	var size m.Vec2
	var read bool
	if key.ofTexture {
		var descriptor render.TextureDescriptor
		descriptor, read = a.inventory.TextureDescriptor(key.texture)
		size = m.Vec2{X: float32(descriptor.Width), Y: float32(descriptor.Height)}
	} else {
		size, read = state.fileTable.findSize(a.files.Get(), state.reporter, key.path)
	}
	if !read {
		return m.Vec2{}, false
	}
	frameRect, withinFile := key.options.findFrameRect(int(size.X), int(size.Y), 0)
	return frameRect.Size().Float(), withinFile
}

// ImageSlice answers image's slice insets, its ImageOptions.Slice, in texels
// of each frame, a negative one zero, as a Sliced sprite takes it, so a
// caller can size by a panel's corners, each its inset's texels times the
// sprite's TexelScale. It reads no file: an image given no Slice, the zero
// Image among them, answers zero insets. Insets meeting past the frame are
// answered as given, though a Sliced sprite shrinks them, which a caller
// tells by ImageSize.
func (a Assets) ImageSlice(image Image) Insets {
	if image == (Image{}) {
		return Insets{}
	}
	insets := imageNames.findKey(image).options.Slice
	return Insets{Left: max(insets.Left, 0), Top: max(insets.Top, 0), Right: max(insets.Right, 0), Bottom: max(insets.Bottom, 0)}
}

// ImagePivot answers image's pivot, its ImageOptions.Pivot, the point its
// entries are placed about, so a caller placing an image by a rectangle,
// whatever its pivot, moves its transform by it. It reads no file: an image
// given no Pivot, the zero Image among them, answers PivotCenter.
func (a Assets) ImagePivot(image Image) Pivot {
	if image == (Image{}) {
		return PivotCenter
	}
	return imageNames.findKey(image).options.Pivot
}

// MakeMaterial makes a 2D material of descriptor and answers it: canvas
// acquires its shader and makes the render materials underneath, which its
// user never holds, one of its vertex stage and one of canvas's mesh vertex
// stage, for meshes of canvas.Vertex, its parameters set on both, blending as descriptor's Blend says, with no depth test,
// since the sort key orders entries, and no culling. A shader render cannot
// load or compile, or entry points it lacks, are reported by render, and
// the material's entries are skipped. A material taking an argument has its
// shader preprocessed with the define CANVAS_ARGUMENT, and the argument's
// layout checked against the shader's struct Argument: a mismatch is
// reported once for the shader and the type as
// ReportKindArgumentLayoutMismatch, and the material's entries are skipped.
// Its maker gives it back once, with ReleaseMaterial.
func (a Assets) MakeMaterial(descriptor MaterialDescriptor) Material {
	state := a.state.Get()
	return state.materials.make(a.inventory, state.reporter, descriptor)
}

// ReleaseMaterial gives back material, made by MakeMaterial: the frame
// recording as it is released still draws its entries, and once canvas has
// drawn that frame, it releases the render materials and the shader, and
// material names nothing, its later entries skipped. A material canvas does
// not hold, released already, or the default material, the zero Material,
// is refused, reported once as ReportKindMaterialNotHeld.
func (a Assets) ReleaseMaterial(material Material) {
	state := a.state.Get()
	if !state.materials.release(material) {
		reportMaterialNotHeld(state.reporter, material, "releasing")
	}
}

// SetMaterialTexture binds texture whole to material's binding named name, a
// texture of its shader's @group(1), as render's Inventory.SetMaterialTexture
// does, refusing and reporting what it refuses.
// A draw uses material's parameters as they stand when canvas draws the
// frame, after every task hung off FrameEvent, so a change made by one of
// them shows in that frame's entries, whether made before or after it
// records them; a change made by a task the kernel does not order before
// canvas's drawing may show in this frame or only in the next.
// A material canvas does not hold, or the default material, the zero
// Material, whose parameters are canvas's, is refused, reported once as
// ReportKindMaterialNotHeld.
func (a Assets) SetMaterialTexture(material Material, name string, texture render.Texture) {
	state := a.state.Get()
	renderMaterials, held := state.materials.findHeld(material)
	if !held {
		reportMaterialNotHeld(state.reporter, material, "setting a texture of")
		return
	}
	for _, renderMaterial := range renderMaterials {
		a.inventory.SetMaterialTexture(renderMaterial, name, texture)
	}
}

// SetMaterialUniform binds value, plain data with no pointers mirroring a
// WGSL struct, to material's uniform block named name, of its shader's
// @group(1), such as the time a swaying material animates by, set from
// whichever clock owns it, as render's Inventory.SetMaterialUniform does,
// checking value's layout and refusing and reporting what it refuses.
// A draw uses material's parameters as they stand when canvas draws the
// frame, after every task hung off FrameEvent, so a change made by one of
// them shows in that frame's entries, whether made before or after it
// records them; a change made by a task the kernel does not order before
// canvas's drawing may show in this frame or only in the next.
// A material canvas does not hold, or the default material, the zero
// Material, whose parameters are canvas's, is refused, reported once as
// ReportKindMaterialNotHeld.
func (a Assets) SetMaterialUniform[T any](material Material, name string, value T) {
	state := a.state.Get()
	renderMaterials, held := state.materials.findHeld(material)
	if !held {
		reportMaterialNotHeld(state.reporter, material, "setting a uniform of")
		return
	}
	for _, renderMaterial := range renderMaterials {
		a.inventory.SetMaterialUniform(renderMaterial, name, value)
	}
}

// RequestInspection asks for an inspection of the first frame whose
// FrameEvent is published after the call, and asks render for its own
// inspection of that frame, one at a time: a request while one is pending,
// asked for and not yet delivered, joins it. While a request is pending,
// canvas writes down each frame it draws, and InspectedEvent delivers the
// one render inspected, once render has delivered its own; every other
// frame pays one check, and allocates nothing for it.
func (a Assets) RequestInspection() {
	a.state.Get().inspector.request()
	a.frame.RequestInspection()
}

// ReadInspection answers event's inspection, with render's beside it. It
// answers it only while the jobs of event's publication run, so a handler
// of InspectedEvent calls it in a task it joins into the out dependency it
// returns; later, it answers an error.
func (a Assets) ReadInspection(event InspectedEvent) (Inspection, error) {
	inspection, ok := a.state.Get().inspector.read(event.Beat)
	if !ok {
		return Inspection{}, fmt.Errorf("canvas: reading the inspection of beat %d, which is read only while InspectedEvent's jobs run", event.Beat.Tick)
	}
	return inspection, nil
}
