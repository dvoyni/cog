package canvas

import (
	"errors"
	"fmt"
	"io/fs"
	"slices"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/meshfile"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// renderer is canvas's private state for drawing a frame's entries into
// render, and records them: the default material and the clear and
// composite materials, made at canvas's first draw; the atlas set, which
// keeps what the entries draw from; the mesh files drawn; and what each
// draw reuses from the frame before, so a steady frame allocates nothing:
// the cameras drawn, the entries' keys, the instance data and the batches.
type renderer struct {
	// materials are the slots of the 2D materials the frame draws with, the
	// default material's, SDFMaterial's and TextMaterial's zero until made,
	// the others written over each frame; clearMaterial and
	// compositeMaterial are zero until made.
	materials         frameMaterials
	clearMaterial     render.Material
	compositeMaterial render.Material
	// atlases keeps the atlases and where each image frame and glyph drawn
	// lies in them.
	atlases atlasSet
	// unloadedPaths are the paths Assets.Unload queued for the frame, in
	// the order asked, written over each frame.
	unloadedPaths []string
	// cameraDraws are the frame's cameras that draw, in the order they
	// draw, and mainWindow the main window they were drawn against, the
	// target of those naming none.
	cameraDraws []cameraDraw
	mainWindow  platform.Window
	// culledCameras are the frame's cameras that draw nothing, culling every
	// entry of their layers, or having none, and not clearing, kept only
	// for a frame inspected, which inspects them too.
	culledCameras []culledCamera
	// drawnEntries are the frame's entries as drawn, each written at its
	// entry's index, skippedCount how many of them are skipped,
	// layerRuns the runs of each camera's layers, in turn, and
	// visibleEntries the entries each camera draws, in turn, all written
	// over each frame.
	drawnEntries   []drawnEntry
	skippedCount   int
	layerRuns      [][]sortedEntry
	visibleEntries []sortedEntry
	// instances are the instance data of the command list being drawn, and
	// batches the frame's batches, each camera's in turn; both are written
	// over each frame.
	instances listInstanceData
	batches   []batch
	// loadedMeshes are the mesh files drawn, each at its MeshFile's index,
	// loaded at its first draw and kept until its path is unloaded; the zero
	// MeshFile's, at 0, draws nothing.
	loadedMeshes []loadedMesh
	// listMeshes are the temporary meshes of the frame's per-frame
	// triangles, each at its triangles' index, acquired from the command
	// list being drawn at the first of its cameras drawing them, zero until
	// then, written over for each command list, and vertexAttributes and
	// vertexBuffers the layout of the mesh made or acquired last.
	listMeshes       []render.Mesh
	vertexAttributes []render.VertexAttribute
	vertexBuffers    [1]render.VertexBuffer
	// colorTargets is a camera's pass's one target.
	colorTargets [1]render.ColorTarget
}

// newRenderer answers a renderer that has drawn nothing, its atlas set
// made of its parameters, as newAtlasSet makes it.
func newRenderer(atlasPageSize, atlasLayerCeiling, ownTextureSize, mipLevelCount uint32) *renderer {
	return &renderer{
		atlases:      newAtlasSet(atlasPageSize, atlasLayerCeiling, ownTextureSize, mipLevelCount),
		loadedMeshes: []loadedMesh{{tried: true}},
	}
}

// init makes the default material, over the default shader, which it keeps
// acquired, blending premultiplied colour over what the target holds;
// SDFMaterial's and TextMaterial's slots, their arguments' layouts checked,
// a mismatch reported once; the
// clear material, over the viewport shader, which it keeps acquired too,
// replacing what the target holds, which draws a camera's clear over its
// viewport, and what a multisampled camera that clears resolved; the
// composite material, over the viewport shader, blending as the default
// material does, which draws what a multisampled camera that does not clear
// resolved; and the atlas set's pack material, over the viewport shader,
// and its sRGB sprite atlas, the white texel packed into it first.
func (r *renderer) init(inventory render.Inventory, reporter *reporter) {
	r.materials.defaultSlot = makeMaterialSlot(inventory, reporter, MaterialDescriptor{Label: "canvas default", Shader: defaultShaderPath})
	r.materials.sdfSlot = makeMaterialSlot(inventory, reporter, sdfMaterialDescriptor)
	r.materials.textSlot = makeMaterialSlot(inventory, reporter, textMaterialDescriptor)
	viewportShader := inventory.AcquireShader(viewportShaderPath)
	r.clearMaterial = inventory.MakeMaterial(render.MaterialDescriptor{
		Label:              "canvas clear",
		Shader:             viewportShader,
		VertexEntryPoint:   viewportVertexEntryPoint,
		FragmentEntryPoint: viewportFragmentEntryPoint,
	})
	var compositeState render.State
	compositeState.ColorTargets[0].Blend = BlendNormal()
	r.compositeMaterial = inventory.MakeMaterial(render.MaterialDescriptor{
		Label:              "canvas composite",
		Shader:             viewportShader,
		VertexEntryPoint:   viewportVertexEntryPoint,
		FragmentEntryPoint: viewportFragmentEntryPoint,
		State:              compositeState,
	})
	r.atlases.init(inventory, viewportShader)
}

// drawCameras draws the entries state sorted through each of its cameras,
// into the window Camera.FindWindow finds in manager for those naming no
// texture: one command list for each distinct order, its cameras' passes in
// the order they draw, each a pass into its target over its viewport,
// cleared there when it clears, then an instanced draw of each batch of the
// entries its layers hold over their atlas, each batch scissored to its
// clip, a multisampled camera's into a texture of its viewport then
// resolved and drawn over its viewport. A camera culls the entries whose bounds miss its
// view, or their clip's part of it; one drawing no entry that does not
// clear draws nothing, nor does one makeCameraDraw finds draws nothing. It
// makes the materials and the sRGB atlas at the first frame setting a
// camera, and loads a mesh's file from files at the first frame recording
// it. The frame's command list finds each entry's images and glyphs through
// the atlas set, the glyph atlas made at the first run of text, and keys
// the entry while nothing has missed, then the set places what missed, a
// glyph's field read from library's glyph table, a converted image's file
// read from files, decoded and converted, every entry keyed again if an
// atlas moved, and the rest once placed; the lowest order's render command
// list records the uploads before any camera's pass. Once every entry is
// keyed, it drops the skipped ones from state's sorted entries, reporting
// each once, and regroups the rest by their batch keys. First, whether a
// camera is set or not, it begins the atlas set's frame and unloads the
// paths state's file table queued, the mesh files of those paths among
// them.
func (r *renderer) drawCameras(frame render.Frame, inventory render.Inventory, files fs.FS, manager *platform.WindowManager, library *fontLibrary, state *drawState) {
	r.cameraDraws = r.cameraDraws[:0]
	clear(r.culledCameras)
	r.culledCameras = r.culledCameras[:0]
	r.mainWindow = manager.FirstOpenWindow()
	r.batches = r.batches[:0]
	r.layerRuns = r.layerRuns[:0]
	r.visibleEntries = r.visibleEntries[:0]
	r.atlases.beginFrame()
	r.unloadedPaths = state.fileTable.takeUnloadedPaths(r.unloadedPaths[:0])
	for _, unloaded := range r.unloadedPaths {
		r.atlases.unload(inventory, unloaded)
		r.unloadMeshFiles(inventory, unloaded)
	}
	// A frame of entries always sets a camera, the default one standing in.
	if len(state.frameCommandList.cameras) == 0 {
		return
	}
	if r.materials.defaultSlot.material == (render.Material{}) {
		r.init(inventory, state.reporter)
	}
	r.materials.slots = state.materials.appendSlots(r.materials.slots[:0])
	list := &state.frameCommandList
	entryCount := uint32(len(list.entries))
	r.drawnEntries = slices.Grow(r.drawnEntries[:0], int(entryCount))[:entryCount]
	r.skippedCount = 0
	// Every image and glyph the frame draws is marked drawn before any is
	// packed, so packing the frame's new ones evicts none the frame draws.
	var keyedCount uint32
	for entry := range entryCount {
		if file := list.meshFile(entry); file != (MeshFile{}) && r.loadMesh(inventory, files, state.reporter, &state.fileTable, file) {
			state.inspector.addLoadedMeshFile(file)
		}
		list.findPlaced(entry, inventory, &r.atlases, r.loadedMeshes)
		if !r.atlases.missed() {
			r.findDrawnEntry(list, entry, state.defaultFilter)
			keyedCount++
		}
	}
	// Growing an atlas replaces its texture, so every entry is keyed again.
	if r.atlases.placeMissed(inventory, files, &library.glyphs, state.reporter, &state.fileTable, state.inspector) {
		keyedCount = 0
		r.skippedCount = 0
	}
	for entry := keyedCount; entry < entryCount; entry++ {
		r.findDrawnEntry(list, entry, state.defaultFilter)
	}
	if r.skippedCount > 0 {
		state.sorter.dropSkipped(r.drawnEntries)
		for entry := range entryCount {
			if reason := r.drawnEntries[entry].skip; reason != skipReasonNone {
				reportSkip(state.reporter, reason, list, entry, &r.materials)
			}
		}
	}
	state.sorter.regroup(r.drawnEntries)
	for index := range list.cameras {
		camera := &list.cameras[index]
		drawnCamera, ok := makeCameraDraw(inventory, manager, state.reporter, camera)
		if !ok {
			continue
		}
		runsStart := len(r.layerRuns)
		r.layerRuns = state.appendLayerRuns(r.layerRuns, index)
		drawnCamera.layerRuns = r.layerRuns[runsStart:]
		entriesStart := len(r.visibleEntries)
		for _, layerRun := range drawnCamera.layerRuns {
			r.visibleEntries = drawnCamera.plan.view.appendVisibleEntries(r.visibleEntries, layerRun, r.drawnEntries)
		}
		drawnCamera.entries = r.visibleEntries[entriesStart:]
		switch {
		case drawnCamera.plan.clear != clearNone || len(drawnCamera.entries) > 0:
			r.cameraDraws = append(r.cameraDraws, drawnCamera)
		case state.frameInspected:
			r.culledCameras = append(r.culledCameras, culledCamera{drawingBefore: len(r.cameraDraws), draw: drawnCamera})
		}
	}
	for orderStart := 0; orderStart < len(r.cameraDraws); {
		orderEnd := orderStart + 1
		for orderEnd < len(r.cameraDraws) && r.cameraDraws[orderEnd].camera.Order == r.cameraDraws[orderStart].camera.Order {
			orderEnd++
		}
		r.drawOrder(frame, inventory, r.cameraDraws[orderStart:orderEnd], state)
		orderStart = orderEnd
	}
}

// drawOrder draws cameraDraws, the cameras of one order in the order they
// draw, of state's entries, as one command list at that order, each as its
// plan says: first the atlas set's uploads, which the lowest order's list
// records, leaving none for the others, then each camera's viewport quad,
// its ClearColor or what a multisampled camera resolved, and its batches as
// instance data, then each camera's entries' pass, a multisampled camera's
// textures acquired before it and its composite after it. The instance
// data is in temporary buffers, one per stride. A multisampled camera whose
// textures render could not make, which it logged, draws nothing.
func (r *renderer) drawOrder(frame render.Frame, inventory render.Inventory, cameraDraws []cameraDraw, state *drawState) {
	r.instances.reset()
	for index := range cameraDraws {
		drawnCamera := &cameraDraws[index]
		switch drawnCamera.plan.viewportQuad {
		case quadResolved:
			// What it resolved into is drawn whole, untinted.
			resolved := drawnImage{region: m.Rect{Width: 1, Height: 1}}
			drawnCamera.viewportInstance = uint32(len(r.instances.fixed))
			r.instances.fixed = appendShapeInstances(r.instances.fixed, &Shape{Tint: m.White}, &resolved)
		case quadClear:
			// The viewport's vertex stage reads only the instance's tint,
			// region and page.
			drawnCamera.viewportInstance = uint32(len(r.instances.fixed))
			r.instances.fixed = appendShapeInstances(r.instances.fixed, &Shape{Tint: drawnCamera.camera.ClearColor}, r.atlases.placed(Image{}, 0))
		}
		batchesStart := len(r.batches)
		r.batches = appendBatches(r.batches, &r.instances, drawnCamera.entries, &state.frameCommandList, r.drawnEntries, &r.atlases)
		drawnCamera.batches = r.batches[batchesStart:]
	}
	list := frame.BeginCommandList("canvas", cameraDraws[0].camera.Order)
	r.instances.acquireBuffers(&list)
	r.acquireListMeshes(&list, cameraDraws, state)
	r.atlases.recordUploads(&list, inventory)
	for index := range cameraDraws {
		drawnCamera := &cameraDraws[index]
		entriesTarget := drawnCamera.plan.entriesTarget
		if drawnCamera.plan.composite == compositeNone {
			r.drawEntries(&list, drawnCamera, entriesTarget, state)
			continue
		}
		descriptor := drawnCamera.plan.multisampledDescriptor
		entriesTarget.Texture = frame.AcquireTemporaryTexture(descriptor)
		descriptor.Label = "canvas resolved camera"
		descriptor.SampleCount = 1
		entriesTarget.Resolve.Texture = frame.AcquireTemporaryTexture(descriptor)
		if entriesTarget.Texture == (render.Texture{}) || entriesTarget.Resolve.Texture == (render.Texture{}) {
			continue
		}
		r.drawEntries(&list, drawnCamera, entriesTarget, state)
		r.drawComposite(&list, drawnCamera, entriesTarget.Resolve.Texture)
	}
	list.End()
}

// drawEntries draws drawnCamera's entries, of state's, in a pass into
// entriesTarget, its plan's with the textures acquired for it, the viewport
// and the scissors moved from the target's pixels to the colour target's by
// its plan's colorTargetOrigin. Its clear, when by a quad, is drawn over the
// viewport first, then each batch, from the instance data of its material's
// stride, scissored to the part of the viewport the entries draw into, and
// a clipped batch to its clip's part of that, a batch whose clip holds no
// pixel of it not drawn. A batch of per-frame triangles draws their
// temporary mesh, and a batch of meshes of one file the mesh loaded of it,
// an instance for each, both through the material's mesh vertex stage for
// canvas.Vertex's layout, and its own vertex stage for any other; one whose
// mesh render refused draws nothing.
func (r *renderer) drawEntries(list *render.CommandList, drawnCamera *cameraDraw, entriesTarget render.ColorTarget, state *drawState) {
	plan := &drawnCamera.plan
	r.colorTargets[0] = entriesTarget
	pass := list.BeginPass(render.PassDescriptor{Label: "canvas camera", ColorTargets: r.colorTargets[:]})
	toColorTarget := plan.colorTargetOrigin.Negate()
	viewport := plan.view.viewport.Translate(toColorTarget)
	pass.SetViewport(render.Viewport{X: float32(viewport.X), Y: float32(viewport.Y), Width: float32(viewport.Width), Height: float32(viewport.Height), MaxDepth: 1})
	pass.SetPassUniform("canvas_camera", plan.block)
	// A run of text draws its icons from the sRGB sprite atlas, beside the
	// glyph atlas.
	spriteAtlas := r.atlases.findSpriteAtlas()
	if plan.clear == clearByQuad {
		drawInstances(&pass, r.clearMaterial, r.instances.fixedRange, drawnCamera.viewportInstance, 1, spriteAtlas, render.TextureView{}, FilterNearest, WrapNone)
	}
	for _, drawnBatch := range drawnCamera.batches {
		// The entries draw between FitInscribe's bars, which the clear
		// covered, and within their clip.
		scissor, clipDrawn := plan.view.placeClip(drawnBatch.key.clip)
		if !clipDrawn {
			continue
		}
		scissor = scissor.Translate(toColorTarget)
		pass.SetScissorRectangle(render.ScissorRectangle{X: uint32(scissor.X), Y: uint32(scissor.Y), Width: uint32(scissor.Width), Height: uint32(scissor.Height)})
		material, _ := r.materials.find(drawnBatch.key.material)
		instances := r.instances.findRange(drawnBatch.key.stride)
		key := drawnBatch.key
		var mesh render.Mesh
		var standardLayout bool
		switch {
		case key.triangles != 0:
			mesh = r.listMeshes[key.triangles-1]
			standardLayout = state.frameCommandList.triangles[key.triangles-1].standardLayout
		case key.meshFile != (MeshFile{}):
			loaded := &r.loadedMeshes[key.meshFile.index]
			mesh = loaded.mesh
			standardLayout = loaded.standardLayout
		default:
			drawInstances(&pass, material.material, instances, drawnBatch.firstInstance, drawnBatch.instanceCount, key.texture, spriteAtlas, key.filter, key.wrap)
			continue
		}
		if mesh == (render.Mesh{}) {
			continue
		}
		renderMaterial := material.material
		if standardLayout {
			renderMaterial = material.meshMaterial
		}
		bindInstances(&pass, renderMaterial, instances, key.texture, spriteAtlas, key.filter, key.wrap)
		pass.Draw(mesh, render.DrawArgs{InstanceCount: drawnBatch.instanceCount, FirstInstance: drawnBatch.firstInstance})
	}
	pass.End()
}

// acquireListMeshes acquires from list the temporary mesh of each of
// state's per-frame triangles that a batch of cameraDraws draws, once each,
// over temporary buffers of their vertex and index bytes, their layout
// translated into render's, forgetting those of the list before.
func (r *renderer) acquireListMeshes(list *render.CommandList, cameraDraws []cameraDraw, state *drawState) {
	r.listMeshes = slices.Grow(r.listMeshes[:0], len(state.frameCommandList.triangles))[:len(state.frameCommandList.triangles)]
	clear(r.listMeshes)
	for index := range cameraDraws {
		for _, drawnBatch := range cameraDraws[index].batches {
			trianglesIndex := drawnBatch.key.triangles
			if trianglesIndex == 0 || r.listMeshes[trianglesIndex-1] != (render.Mesh{}) {
				continue
			}
			triangles := &state.frameCommandList.triangles[trianglesIndex-1]
			r.setVertexBuffer(list.AcquireTemporaryBuffer(triangles.vertices), triangles.layout)
			descriptor := render.MeshDescriptor{Label: "canvas triangles", VertexBuffers: r.vertexBuffers[:], Topology: triangles.topology}
			if len(triangles.indices) > 0 {
				descriptor.Indices = render.IndexBuffer{Range: list.AcquireTemporaryBuffer(triangles.indices), Format: triangles.indexFormat}
			}
			r.listMeshes[trianglesIndex-1] = list.AcquireTemporaryMesh(descriptor)
		}
	}
}

// setVertexBuffer sets the renderer's one vertex buffer to vertices, laid
// out as layout says, translated into render's layout.
func (r *renderer) setVertexBuffer(vertices render.BufferRange, layout meshfile.Layout) {
	r.vertexAttributes = r.vertexAttributes[:0]
	for _, attribute := range layout.Attributes {
		r.vertexAttributes = append(r.vertexAttributes, render.VertexAttribute{Format: render.VertexFormat(attribute.Format), Offset: uint64(attribute.Offset), Location: attribute.Location})
	}
	r.vertexBuffers[0] = render.VertexBuffer{Range: vertices, Layout: render.VertexLayout{Stride: uint64(layout.Stride), Attributes: r.vertexAttributes}}
}

// drawComposite draws resolved, what drawnCamera, a multisampled camera,
// resolved its entries into, over its viewport, in a pass into its plan's
// composite target with its load: replacing what the viewport holds or
// blended over it, as its plan's composite says. Its colour was encoded as
// the target's as its entries drew, so it is drawn as it is.
func (r *renderer) drawComposite(list *render.CommandList, drawnCamera *cameraDraw, resolved render.Texture) {
	plan := &drawnCamera.plan
	r.colorTargets[0] = plan.compositeTarget
	pass := list.BeginPass(render.PassDescriptor{Label: "canvas camera composite", ColorTargets: r.colorTargets[:]})
	viewport := plan.view.viewport
	pass.SetViewport(render.Viewport{X: float32(viewport.X), Y: float32(viewport.Y), Width: float32(viewport.Width), Height: float32(viewport.Height), MaxDepth: 1})
	// The viewport vertex stage reads no projection, and the zero camera
	// encodes nothing.
	pass.SetPassUniform("canvas_camera", cameraBlock{})
	material := r.compositeMaterial
	if plan.composite == compositeReplace {
		material = r.clearMaterial
	}
	drawInstances(&pass, material, r.instances.fixedRange, drawnCamera.viewportInstance, 1, render.TextureView{Texture: resolved}, render.TextureView{}, FilterNearest, WrapNone)
	pass.End()
}

// drawInstances draws instanceCount instances of instances from
// firstInstance into pass with material, each a quad's six vertices, as
// bindInstances binds them.
func drawInstances(pass *render.Pass, material render.Material, instances render.BufferRange, firstInstance, instanceCount uint32, texture, spriteAtlas render.TextureView, filter Filter, wrap Wrap) {
	bindInstances(pass, material, instances, texture, spriteAtlas, filter, wrap)
	pass.DrawVertices(render.PrimitiveTopologyTriangleList, 6, render.DrawArgs{InstanceCount: instanceCount, FirstInstance: firstInstance})
}

// bindInstances selects material in pass, and binds instances, texture, and
// spriteAtlas beside it unless it is zero, read through filter, repeating
// along the axes of wrap, for the draw after it. Setting a material resets
// the draw parameters, so each draw sets its own.
func bindInstances(pass *render.Pass, material render.Material, instances render.BufferRange, texture, spriteAtlas render.TextureView, filter Filter, wrap Wrap) {
	pass.SetMaterial(material)
	pass.SetBuffer(instancesBindingName, instances)
	pass.SetTextureView("canvas_atlas", texture)
	if spriteAtlas != (render.TextureView{}) {
		pass.SetTextureView("canvas_sprite_atlas", spriteAtlas)
	}
	pass.SetSampler("canvas_sampler", filter.makeSamplerDescriptor(wrap))
}

// findDrawnEntry writes entry, of list, the frame's, as drawn among the
// frame's drawn entries, at its index, as list finds it through the
// frame's materials, the atlas set and the mesh files loaded, an image
// naming no filter of defaultFilter, counting it when it is skipped.
func (r *renderer) findDrawnEntry(list *commandList, entry uint32, defaultFilter Filter) {
	drawn := &r.drawnEntries[entry]
	list.findDrawnEntry(drawn, entry, &r.materials, &r.atlases, r.loadedMeshes, defaultFilter)
	if drawn.skip != skipReasonNone {
		r.skippedCount++
	}
}

// loadMesh loads file at its first draw: stamped in table, read from files and decoded, its
// vertices and indices made into buffers and a mesh over them through
// inventory, kept at its index among the loaded meshes. A file that is missing, is no mesh file,
// is of a version canvas does not know, is cut short or has zero bounds
// draws nothing, reported once for its path through table, as does one whose
// mesh render refused, which render reports. It answers whether it loaded
// file now.
func (r *renderer) loadMesh(inventory render.Inventory, files fs.FS, reporter *reporter, table *fileTable, file MeshFile) bool {
	if int(file.index) >= len(r.loadedMeshes) {
		r.loadedMeshes = slices.Grow(r.loadedMeshes, int(file.index)+1-len(r.loadedMeshes))[:file.index+1]
	}
	loaded := &r.loadedMeshes[file.index]
	if loaded.tried {
		return false
	}
	loaded.tried = true
	path := meshFileNames.findKeyAt(file.index)
	table.stamp(files, path)
	data, err := fs.ReadFile(files, path)
	var decoded meshfile.File
	if err == nil {
		decoded, err = meshfile.Decode(data)
	}
	if err == nil && decoded.Bounds == (m.Box3{}) {
		err = errors.New("its bounds are zero, and a mesh needs them given, or it would vanish as its origin left a view")
	}
	if err != nil {
		notLoaded := Report{Kind: ReportKindMeshFileNotLoaded, Err: fmt.Errorf("canvas: loading mesh file %q, which draws nothing: %w", path, err)}
		table.reportOnce(reporter, path, meshFileNotLoadedLogKey, notLoaded)
		return false
	}
	loaded.bounds = decoded.Bounds
	loaded.standardLayout = decoded.Layout.Stride == vertexLayout.Stride && slices.Equal(decoded.Layout.Attributes, vertexLayout.Attributes)
	loaded.vertexBuffer = inventory.MakeBuffer(path, render.BufferUsageFlagVertex, decoded.Vertices)
	r.setVertexBuffer(render.BufferRange{Buffer: loaded.vertexBuffer}, decoded.Layout)
	descriptor := render.MeshDescriptor{Label: path, VertexBuffers: r.vertexBuffers[:], Topology: render.PrimitiveTopology(decoded.Topology)}
	if decoded.IndexCount > 0 {
		loaded.indexBuffer = inventory.MakeBuffer(path, render.BufferUsageFlagIndex, decoded.Indices)
		descriptor.Indices = render.IndexBuffer{Range: render.BufferRange{Buffer: loaded.indexBuffer}, Format: render.IndexFormat(decoded.IndexFormat)}
	}
	loaded.mesh = inventory.MakeMesh(descriptor)
	return true
}

// unloadMeshFiles releases each mesh file loaded of the paths
// Unload(prefix) unloads, or forgets that it failed, so its next draw loads
// it again.
func (r *renderer) unloadMeshFiles(inventory render.Inventory, prefix string) {
	for index := 1; index < len(r.loadedMeshes); index++ {
		loaded := &r.loadedMeshes[index]
		if loaded.tried && isUnder(meshFileNames.findKeyAt(uint32(index)), prefix) {
			loaded.unload(inventory)
		}
	}
}

// startAfresh starts the renderer afresh once render has recovered a lost
// device, which left every texture and buffer canvas made empty under its
// handle: the atlas set starts afresh, and each mesh file loaded, or
// failed, is released and forgotten, so its next draw loads it again.
func (r *renderer) startAfresh(inventory render.Inventory) {
	r.atlases.startAfresh(inventory)
	for index := 1; index < len(r.loadedMeshes); index++ {
		r.loadedMeshes[index].unload(inventory)
	}
}

// culledCamera is a camera of a frame inspected that draws nothing, as it
// would draw, after drawingBefore of the cameras that draw.
type culledCamera struct {
	drawingBefore int
	draw          cameraDraw
}
