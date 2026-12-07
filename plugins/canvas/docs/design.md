# canvas: design

The design of `github.com/dvoyni/cog/plugins/canvas`, the plugin on render that
draws sprites, shapes, text and meshes through 2D materials. It was mapped in
[canvas: sprites, text and meshes on render, every look a 2D material, generic enough to build on](https://github.com/dvoyni/cog/issues/860);
each section links the ticket that holds its detail. The vocabulary is in
[`CONTEXT.md`](../CONTEXT.md).

Status: built, every section, by the tickets of the
[map](https://github.com/dvoyni/cog/issues/860) and of
[canvas: what ui needs of it](https://github.com/dvoyni/cog/issues/992),
but for what follows, which is not in the code:

- the optional command that bakes distance fields at build time, for
  shipping them pre-baked (*Distance fields and profiles*);
- marked as designed for and built later: the atlas's compaction, sidecar
  formats such as Aseprite's or TexturePacker's with per-frame pivots, and
  a one-pixel outline on a pixel font;
- marked as an improvement not built: spreading a frame's glyph generation
  across frames.

The capability through which an agent reads canvas's inspection,
`canvas_inspection` (*Agent tool*), designed under the map
[mcp: v1's agent interface, a broker plugin and every provider's capabilities, carried onto the v2 kernel](https://github.com/dvoyni/cog/issues/1082),
is built.

What is ruled out, or kept in the improvement plans, is under *Out of Scope*.

## Problem Statement

render draws meshes with materials into passes and leaves everything above
that to the plugins that draw: it does no culling, sorting or batching, and
ships no materials. Every game that draws in 2D (sprites, a tilemap, a UI,
labels over units) would build the same layer on render, each with its own
bugs: an atlas packing images at run time, a glyph cache and a shaper, text
layout that measures what it draws, a sort of the frame's sprites by layer,
batching across images, a camera's matrices with a logical size and
pixel-perfect scaling, and a contract for custom shading that does not freeze
what a sprite carries.

v1's canvas was that layer, and what went wrong with it is what this design
must do better. Its 96-byte instance record was frozen, with no way to add a
member per sprite. Its clip was a discard in the fragment shader. A material
was keyed by its values, so a changing value made a new set every frame. Its
halo's two-layer idiom clashed with painter's order. Its glyph pages were never
reclaimed, and an atlas refusal was cached for good. It laid text out rune by
rune, kerning only, and measured text apart from drawing it, so the two
drifted. It culled nothing, and it blended in an intermediate texture that cost
a pass and 8 MB a window.

## Solution

canvas is to render what Godot's canvas items are to its renderer: one model
through which sprites, text and meshes are drawn, every look a 2D material. A
plugin that draws in 2D uses canvas, and render for what canvas does not
cover, and never reaches gfx:

- it **records entries** every frame into its **command list**: sprites, shapes,
  runs of text and meshes, each a plain value with a **sort key**, singly or in
  bulk, and keeps no sprite object;
- it names **images** and **mesh files** by path, loaded at their first draw
  and ready in that frame, images packed into **atlases** with no acquire,
  release or count;
- it sets the frame's **cameras** as values: a position, zoom and rotation, the
  layers they draw, a target and a **viewport** of it, a **logical size** and
  its **fit**, and **pixel-perfect** scaling;
- it draws through **2D materials**, whole WGSL files over canvas's include,
  each entry giving its material its own **material argument**;
- it writes text in **font sets** chosen by **language**, with **spans**,
  **icons** and **markup**, and measures it through the same **layout** it
  draws;
- canvas sorts the frame's entries, culls them per camera, batches them,
  records one of render's command lists for each camera order among every plugin's, and
  forgets the frame;
- an **inspection** of a frame in canvas's terms, and **reloads** of changed
  images, fonts and mesh files, come with it.

canvas imports no ECS, ships a default, an SDF and a text material, and does
no lighting, post effects or particles. UI layout and widgets, and the ECS
plugin of sprite and text components, are plugins on canvas with maps of their
own, as v1's ui sat on v1's canvas.

## User Stories

The actors are a **game developer** composing a game that draws in 2D, a
**plugin author** building on canvas (the ECS plugin, a UI, a tilemap), an
**agent** looking into a running game through a tool plugin, and a **test
author** testing canvas or a plugin on it.

### Recording a frame

1. As a game developer, I want to record sprites, shapes, text and meshes every frame with calls such as `DrawSprite`, and keep no sprite object, so that what is drawn is what my game's state says this frame.
2. As a plugin author, I want each entry to be a plain value, so that an ECS component can be exactly that value.
3. As a plugin author, I want bulk calls taking parallel slices of entries and of their arguments, so that an ECS chunk's columns go in as they are.
4. As a plugin author, I want each recording task to record into a command list of its own, so that parallel systems never contend.
5. As a game developer, I want an entry recorded outside the frame refused and reported, so that a task on the wrong beat is named, not silently lost.
6. As a plugin author, I want the atlas, text layout, the 2D material contract and the camera's matrices to be public pieces that canvas's own entries use, so that my tilemap or UI has the power of the built-ins.

### Order and layers

7. As a game developer, I want entries sorted by a layer, then an order within the layer, so that I place the ground, the units and the UI with no depth buffer.
8. As a game developer, I want entries of equal keys drawn in the order I recorded them, so that a game that sets no keys gets call order.
9. As a game developer, I want a function that maps a y position onto an order, so that I y-sort units with no scale to choose.
10. As a game developer, I want ties between command lists broken by the order their tasks were registered in, so that I choose no number for them.
11. As a game developer, I want a layer that may regroup its entries of equal keys, so that a UI's or particles' entries batch where their order among themselves does not matter.

### Sprites

12. As a game developer, I want a sprite's transform to be one 2D affine matrix, so that it moves, turns, scales and skews, and mirrors by a negative scale.
13. As a game developer, I want a sprite's size apart from its transform's scale, so that a sliced or tiled sprite keeps its corners and tiles at their texel size.
14. As a game developer, I want a sprite placed, turned and scaled about its image's pivot, named or measured in texels, so that a unit stands on its feet.
15. As a game developer, I want a pivot measured on a converter's input, so that a trimmed sprite and a distance-field halo stay where the art is.
16. As a game developer, I want a tint that multiplies, white when I give none, so that I fade or colour a sprite without a material.
17. As a game developer, I want a crop that leaves part of a sprite out where it lies, so that a health bar empties from one side without re-centring.
18. As a game developer, I want nine-slice sprites drawn as one instance that can rotate, with an optional hollow centre, so that panels and frames are one entry.
19. As a game developer, I want tiled sprites wrapped without seams at a texel scale I choose, so that water and walls repeat cleanly.
20. As a game developer, I want a filter per sprite, with its default in canvas's config, so that a pixel-art game sets nearest filtering once.

### Images and the atlas

21. As a game developer, I want to name an image by its path and options without loading it, so that a component holds it as a plain value.
22. As a game developer, I want an image loaded and packed at its first draw and drawn in that frame, so that I never handle a loading state.
23. As a game developer, I want images packed into atlas pages without laying them out myself, so that sprites over different images batch.
24. As a game developer, I want to preload an image from any task, decoding its file and converting a converted image on the kernel's workers, and to learn when that is done, so that a loading screen takes its decode and its conversion, and holds until they are done.
25. As a game developer, I want to unload images by path or prefix, so that a level's art goes at the level's end.
26. As a game developer, I want a full atlas to evict what was drawn least lately, or give an image a texture of its own, never refuse it for good, so that a long session never loses a sprite.
27. As a game developer, I want a sheet's frames packed apart, so that filtering and mips never bleed between frames.
28. As a game developer, I want any rectangle of a file to be an image of its own, so that a file holding several sheets or an irregular sheet needs no tool of mine.
29. As a game developer, I want an image's size from its header before it is drawn, so that a UI lays itself out ahead of its first frame.
30. As a game developer, I want converters run on an image before it is packed, such as baking a distance field, so that derived art needs no build step.
31. As a game developer, I want each image's mips made from its own texels, or none for pixel art, so that sprites shrink cleanly without mixing neighbours.
32. As a game developer, I want a failed image drawn magenta and reported once, so that a missing asset is loud on screen without crashing.
33. As a game developer, I want a render texture drawn as an image, so that a minimap or a curved display is a sprite or a mesh over it.

### Shapes

34. As a game developer, I want filled and stroked rectangles and lines as literal entries with a sort key, batching with sprites, so that a UI's boxes cost no extra draws.
35. As a game developer, I want a zero width to draw a hairline one target pixel wide at any zoom, so that debug lines and borders never vanish.
36. As a game developer, I want a translucent stroke whose corners don't darken, so that a border reads as one colour.
37. As a game developer, I want rounded corners and a glow or outline around a shape, so that a button glows with no image baked per size.

### 2D materials

38. As a plugin author, I want to make a 2D material from a whole WGSL file that includes canvas's modules, so that a look is a material, not a feature of canvas's.
39. As a plugin author, I want a fragment-only material to serve sprites, glyphs and meshes alike, so that one dissolve or outline shader draws on every entry.
40. As a plugin author, I want each entry to give its material an argument of a type the material declares, with any number of fields, so that per-entry data is mine to shape without breaking batches.
41. As a plugin author, I want an argument's Go type checked against its WGSL struct, and a draw's argument of another type refused and reported, so that a layout mismatch is named, not drawn as garbage.
42. As a plugin author, I want a material's parameters set by name, documented as standing when canvas draws, so that I know when a change shows.
43. As a game developer, I want premultiplied blending with normal, additive, multiply, screen and opaque modes ready, so that glows and shadows batch with the rest.
44. As a game developer, I want outlines, halos, glows and drop shadows to be one distance-field material taking a profile, so that every outline in a frame batches, each with its own colour.
45. As a game developer, I want a sprite's alpha baked into a distance field, so that any sprite gets a halo.
46. As a plugin author, I want a material whose vertex stage moves vertices to grow its entries' bounds, so that swaying grass is not culled at the view's edge.
47. As a plugin author, I want time to be a material parameter set from my clock, so that a paused game's materials stop with it.

### Text

48. As a game developer, I want text to name a font set and a size, never a font, so that switching the language switches the typeface.
49. As a game developer, I want each language's fonts and a default font in a set, so that a character the language's fonts lack still draws.
50. As a game developer, I want text shaped with bidi and proper line breaks, so that Arabic, Hebrew, Chinese and Japanese draw correctly.
51. As a game developer, I want a run of text to be one entry with a transform and a pivot of its box, so that labels turn, scale and stand over units.
52. As a game developer, I want a run's outline drawn under its fill in the same entry, so that overlapping labels never paint one's outline over another's fill.
53. As a plugin author, I want to measure text through the same layout canvas draws, so that a button sized to its label never disagrees with it.
54. As a game developer, I want a label drawn every frame shaped once, so that text costs nothing while it stays the same.
55. As a game developer, I want wrapping, alignment, line height and letter spacing, so that paragraphs and dialogue lay out without code of mine.
56. As a game developer, I want spans with tints of their own, shaped and wrapped with their paragraph, so that a coloured word wraps with its sentence.
57. As a game developer, I want icons registered by name and placed in text like glyphs, replaced everywhere when registered again, so that button prompts switch with the controller.
58. As a game developer, I want markup read only when a run asks, so that text a player typed draws as written.
59. As a game developer, I want colours registered by name for markup, so that a translator writes a keyword's colour and a theme changes it in one place.
60. As a game developer, I want to make a text's glyphs ahead of time, so that a title's first frame doesn't make them.
61. As a game developer, I want a font's metrics at a size, so that I align text to other content.
62. As a game developer, I want bitmap fonts for pixel art, so that a pixel font keeps its pixels.
63. As a game developer, I want variable fonts and font collections, so that one file serves a weight or a region.
64. As a game developer, I want a font that fails to load reported once and replaced, so that text never vanishes.

### Meshes

65. As a game developer, I want to draw a mesh file named by a path, loaded at its first draw, so that a polygon is drawn like an image.
66. As a game developer, I want to put mesh files I build into a memory mount, or ship them, so that generated and exported meshes load alike.
67. As a game developer, I want triangles given with the draw for one frame, so that a trail, a rope or a skin needs no file.
68. As a plugin author, I want a standard vertex layout drawn by canvas's own vertex stage, so that fragment-only materials serve meshes.
69. As a plugin author, I want meshes in a vertex layout of my own, drawn by my material's vertex stage over canvas's include, so that grass can carry its sway per vertex.
70. As a game developer, I want a mesh to sample an image's region as a sprite does, so that a terrain polygon fills with tiling grass.
71. As a game developer, I want many entries of one mesh file drawn as one instanced draw, so that a forest of one tree costs one draw.
72. As a game developer, I want a mesh's bounds required, so that a mesh never vanishes when its origin leaves the view.
73. As a plugin author, I want the mesh file format in a library of its own, so that an exporter or a 3D plugin uses it without render.

### Cameras

74. As a game developer, I want to set the frame's cameras as plain values, so that following, smoothing and shake are my code over a value.
75. As a game developer, I want a frame that sets no camera seen through a default one, so that a first sprite shows with no setup.
76. As a game developer, I want viewports as fractions of a target, so that split screen is two cameras.
77. As a game developer, I want a camera drawing into a render texture before the window that shows it, so that a minimap is up to date in the same frame.
78. As a game developer, I want a logical size fitted to the viewport by expanding, inscribing with bars, overlapping or stretching, so that my game shows the area it was designed for on any window.
79. As a game developer, I want a pixel-perfect camera, so that pixel art keeps square, still pixels at any window size and DPI.
80. As a game developer, I want a camera's order among every plugin's render command lists, so that 2D draws under a 3D scene and a UI over it.
81. As a game developer, I want a UI camera whose top left is the world's origin, one unit to a point, so that world coordinates are UI coordinates.
82. As a game developer, I want multisampling per camera, so that hard edges smooth at once.
83. As a game developer, I want to convert a click between the screen and the world through what the player saw, so that picking matches the picture.
84. As a game developer, I want entries culled per camera, so that a large map costs only what each camera sees.
85. As a game developer, I want a clip that is a rectangle of the world, so that a scrolled log stays clipped under every camera, zoom and DPI.

### Inspection, reloads and reports

86. As an agent, I want to ask for an inspection of the next frame and read each camera's batches and entries and what it culled, beside render's account of the same frame, so that I can tell why something is or isn't on screen.
87. As an agent, I want the inspection written as text, so that I can log it.
88. As a game developer, I want inspections to cost other frames nothing, so that the tool can stay attached.
89. As a game developer, I want to reload every changed image, font, mesh file and 2D material's shader with one call, so that I iterate on art without restarting.
90. As a game developer, I want each failure reported once, and again only after its cause was repaired and failed anew, so that the log isn't flooded and a new failure isn't hidden.

### Agent tool

91. As an agent, I want the next frame's inspection from canvas, as canvas's text followed by render's of the same frame, inline or written to any absolute path I name for a busy frame, so that one call shows me one moment in both accounts.
92. As an agent, I want a path that is not absolute refused before a frame is spent, so that I learn my mistake at once.
93. As an agent, I want a second inspection asked for while one is pending to join it, so that two calls at once share one frame rather than one failing as busy.
94. As an agent, I want an inspection that no frame serves within 2 s to say so with the likely causes, so that a paused or minimised game does not leave me waiting.
95. As an agent, I want the tool never to step or change the game, writing only the file I named, so that looking never disturbs what I look at.
96. As a game developer, I want canvas's tool offered only when my game lists mcp, and to cost nothing while no agent calls, so that a game without mcp runs as it did.

### Testing and performance

97. As a test author, I want a harness that runs canvas on render's fake GPU in a real kernel, so that my plugin's frames are tested without a GPU.
98. As a test author, I want to record a frame from my test without writing a plugin, so that a test states its entries where it asserts them.
99. As a test author, I want frames read back in canvas's terms (cameras, batches, entries, culls), so that a UI test asserts its button's entries without reading draws.
100. As a test author, I want to expect canvas's reports by kind, so that a test of a refusal passes and any other report fails it.
101. As a test author, I want pixel tests on wgpu's software adapter, so that slicing, profiles and pixel-perfect snapping are checked for real.
102. As a plugin author, I want canvas to allocate nothing in a steady frame once warm, so that drawing doesn't feed the garbage collector.

## Implementation Decisions

### The package and the plugin

([canvas: the feature list, where 2D ends and its users begin, and its name](https://github.com/dvoyni/cog/issues/864), [canvas on the kernel: its resources, tasks and parameters, and how its frame hangs off render's](https://github.com/dvoyni/cog/issues/873), with the naming rule from [canvas prototype: the calls a user makes to draw one 2D frame](https://github.com/dvoyni/cog/issues/871))

- **A package of its own,** `plugins/canvas`, importing kernel, metronome, platform, render, libs/m and libs/meshfile, `plugins/mcp/capability` for its agent tool, which imports neither the protocol's SDK nor its schemas (see *Agent tool*), and `go-text/typesetting`, imported by its font package alone. It imports no ECS, and reaches no gfx: what canvas needs that render lacks is a delta to render.
- **The name** is `canvas`. "2D" was its codename while charting, and "2d" cannot be a Go package name. gfx's glossary avoids "canvas" for the Surface, which now points at the plugin; v1's canvas is kept in v1 at tag `v1-final`.
- **`canvas.PluginName`** is `"canvas"`, listed after render, platform and metronome, whose `Clock` times its jobs for the inspection. A plugin that records into canvas is listed after canvas.
- **An immediate-mode API.** A user records entries every frame, and no sprite object persists. canvas buffers the frame's entries, sorts and batches them, records them into render, and forgets them. It cannot draw each call straight into render, because sorting and batching need the whole frame. Only its atlases, its glyphs and layouts, and the assets it loaded outlive a frame.
- **Shaped for an ECS plugin it does not import:**
  - an entry is a plain value, so a component can be exactly it: `Sprite`, `Shape` and `Mesh` are pointer-free, and their handles (`Image`, `MeshFile`, `Material`, `FontSet`) are plain, pointer-free, comparable values;
  - a bulk call sits beside each single one, so a query's chunk is recorded at once, its arguments included;
  - each recording task records into its own command list, so parallel systems never contend.
- **Naming:** a struct that is only a call's parameter is named `…Options` (`ImageOptions`, `DrawTrianglesOptions`). A value an ECS component holds is named for what it draws: `Sprite`, `Text`, `Shape`, `Mesh`. Shapes and every other entry are literals, with no constructors: a constructor answering a shape left its sort key to be set afterwards.
- **Built to be built on.** The atlas, the batcher, text layout (shaping, wrapping and measuring without drawing), the 2D material contract and the camera's matrices are public pieces. canvas's own sprites, shapes and text use only those, so a user's tilemap or UI has the same power as the built-ins.
- **`Config`,** under `PluginName`:
  - `DefaultFilter`, the filter of a sprite or a mesh whose `Filter` is zero; its own zero is linear, so a pixel-art game sets `FilterNearest` once;
  - `RegroupedLayers`, the layers whose entries of equal keys canvas may regroup by batch;
  - `Language`, the current language at start, a tag such as `"en"`;
  - `DefaultFontSet`, a `font.SetDescriptor` for the zero `FontSet`; its zero is JetBrains Mono alone;
  - `TextSize`, the em of a run whose `Size` is zero, in world units; zero means 16;
  - `LayoutIdleFrames`, how many frames `DrawText` keeps a layout no draw uses; zero means 120;
  - `AtlasPageSize`, the atlas's page side, zero meaning 2048, a multiple of the atlas grid holding the white texel's cell of one texel rounded up to the atlas grid and its gutter, 12 at the default 3 mip levels and 5 at one, a side that is not raised to the next that is and reported once as `ReportKindAtlasPageSizeRaised`, and `AtlasLayerCeiling`, a ceiling on its layers, zero meaning 256, WebGPU's default limit on a texture's layers, since render answers no device's limits;
  - `OwnTextureSize`, the size past which an image gets a texture of its own, zero meaning half the page side;
  - `DoNotGenerateMipMaps`, and `MipLevels`, zero meaning 3, more than 12 lowered to 12 and reported once as `ReportKindMipLevelsLowered`, since 13 levels' smallest page would pass WebGPU's default limit of 8192 texels on a texture's side;
  - `GlyphFieldEm` and `GlyphFieldRange`, a distance-field glyph's default em and range, in field texels, zero meaning 48 and 16.
- **Resources it installs:**
  - `FontLibrary` and `Targets`, each an interface of reads alone;
  - `Handlers{RecordFrame, Recover, DeliverInspection}`, its subscriptions to `render.FrameEvent`, `render.RecoveredEvent` and `render.InspectedEvent`, one field each, for others to order their handlers around;
  - a private state: its atlases, caches, tables and command lists.

  There is no `Tasks` resource, since canvas offers no task for others to schedule, and it declares no sockets.
- **Task parameters it offers,** each declaring render's and platform's locks on its user's behalf, as render's parameters declare gfx's:

  | Parameter | Locks | Carries |
  |---|---|---|
  | `CommandList` | canvas's state, `FontLibrary`, and through an `Inventory` it holds render's asset table, `gfx.Device` and `platform.FS`, all read | its task's command list: every `Draw…` call and `SetCamera` |
  | `Assets` | the same reads, and through a `render.Frame` it holds render's frame state, read | `MakeMaterial` and the material setters, `Preload`, `Preloaded`, `Unload`, `ImageSize`, `ImageSlice`, `ImagePivot`, `RequestInspection`, `ReadInspection` and `ReloadChanged` |

  A command list takes render's locks because an image's or a mesh file's first draw loads it. A recording task that also needs `Assets`, such as for `ImageSize`, declares both; the two take the same reads.
- **Every lock is a read,** so recording tasks run together; canvas's state is synchronized within, as render's is. The exceptions:
  - `FontLibrary`'s writing side takes `Write[canvas.FontLibrary]`, with platform's FS read through `ElevateFontLibrary`, so a task making a font set runs apart from every recording task;
  - canvas's own task copying `Targets` takes `Write[canvas.Targets]`.

  canvas's drawing declares render's `Frame` and `Inventory`, both reads, and reads canvas's state.
- **Events it publishes:** `FrameEvent`, inside its handler of `render.FrameEvent`, and `InspectedEvent`.
- **Events it subscribes to:** `render.FrameEvent`; `render.RecoveredEvent`, which is a fresh start (see *Device loss*); and `render.InspectedEvent`, after which it publishes its own `InspectedEvent` for a frame it was asked to inspect (see *Inspection*).
- **Sockets it binds:**
  - `platform.ReadMountSocket`, its built-in assets embedded and mounted under `cog.canvas` at the lowest priority, as render binds `cog.render`: the include and the shipped materials' shaders, and, as a mount of its own under the same prefix, the font package's `BuiltInFiles`, JetBrains Mono and its licence;
  - mcp's `capability.Socket`, if a plugin declares it, with its inspection capability (see *Agent tool*).

### The frame on the kernel

([canvas on the kernel: its resources, tasks and parameters, and how its frame hangs off render's](https://github.com/dvoyni/cog/issues/873))

```
render.FrameEvent ─ canvas's RecordFrame:
  after render's Ready, the job opening the frame for entries
  publishes canvas.FrameEvent{Beat, Ready, AcquireWait, GPULatency}, that job its Ready
    users' recording tasks, after e.Ready, joined into its out dependency
  after that out dependency:
    the sort task: the command lists merged and the entries sorted once
    the drawing job: each camera order's render command list in turn, culled, batched and recorded
    the Targets task, under Write[canvas.Targets]: each target's size and scale as drawn
  all joined into render's out dependency, so render's second pickup of loads
  and gfx's flush wait for canvas's drawing
```

- **canvas publishes `canvas.FrameEvent` inside its handler of `render.FrameEvent`,** as render publishes its own inside gfx's `DrawEvent`.
  - The event carries render's `Beat`, `AcquireWait` and `GPULatency`. Its `Ready` is canvas's job opening the frame for entries, scheduled after render's `Ready`: an entry is accepted from that job until the sort task closes the frame, which is how one recorded outside the frame is told.
  - Recording tasks hang off it: they run after its `Ready` and are joined into its out dependency.
  - Users subscribing to `render.FrameEvent` with canvas ordered after them was weighed. Every user would have had to order their handler before canvas's, and a task that forgot would record into a frame already drawn.
- **Drawing is a sort task, then one drawing job.**
  - The sort task merges the command lists and sorts the entries once, and the frame's cameras into the order they draw.
  - The drawing job culls, batches and records each distinct camera order's render command list in turn, and is joined into the out dependency. Cameras of one order share a list, and one temporary buffer of instance data.
  - A camera's layers are runs of the sorted entries, since entries sort by layer first, found by binary search, with no pass over the entries for each camera.
  - A job for each order, run in parallel, was weighed. The kernel schedules work only from event handlers, and canvas's handler runs before the frame's cameras are set, so it cannot know their orders; a task publishing an event starts a batch of its own, which render's frame would not wait for. The benchmarks of several cameras say whether a fixed number of drawing jobs, each claiming the next order, pays.
  - A small task after them takes `Write[canvas.Targets]` and copies each target's size and scale as drawn, so a reader sees one value for its whole run, and a task converting clicks waits only for the copy. Writing `Targets` under a read lock was weighed: a reader could see it change mid-run.
- **A camera's `Order` is a `render.Order`.** canvas begins one of render's command lists for each distinct camera order, placed among every plugin's lists.
  - A 2D world camera at 0 draws under a 3D scene at 100, and a UI camera at 200 over it.
  - An order another plugin's list holds, or one of render's own (`math.MinInt32` and `math.MaxInt32`), is refused by render and reported once.
  - One list at a `Config.Order` was weighed. It could not put 2D both under and over a 3D scene.
- **The frame's edge cases:**
  - The default camera draws only a frame that recorded entries without setting a camera, or setting only cameras that keep it (see *Cameras*).
  - A camera set with `Clear` clears its viewport even when the frame has no entries.
  - A frame with neither entries nor cameras draws nothing, so a game that lists canvas but draws a frame in 3D alone keeps it.
  - An entry or a camera recorded outside the frame is refused and reported once per task, as render refuses a command list begun while no frame is recording. That covers a task on the update beat, and a task hung off `render.FrameEvent` that runs after canvas's drawing has begun.
- **Only one frame records at a time,** as render's `Frame` reaches the frame being recorded, so a command list holds the current frame's entries, with no keying by frame.

How a plugin's recording task reads, from the prototype with its verdicts applied:

```go
func drawUnits(k *kernel.Kernel, e canvas.FrameEvent, list canvas.CommandList, game kernel.Read[Game]) kernel.NoResult {
	g := game.Get()
	list.SetCamera(canvas.Camera{
		Position: g.Hero, Size: m.Vec2{Y: 360},
		Layers: canvas.MakeLayers(canvas.LayerRange{From: layerGround, To: layerLabels + 1}), Clear: true, ClearColor: g.Sky,
	})
	for _, unit := range g.Units {
		at := m.Translation2x3(unit.Position.X, unit.Position.Y)
		order := canvas.OrderOf(unit.Position.Y)
		list.DrawSprite(canvas.Sprite{Image: g.Shadow, Transform: at, Tint: m.Color{A: 0.4}, Layer: layerUnits, Order: order - 1})
		list.DrawSprite(canvas.Sprite{Image: g.Unit, Transform: at, Layer: layerUnits, Order: order})
		list.DrawTextWith(canvas.Text{
			String: unit.Name, Size: 12, Pivot: canvas.PivotBottom,
			Transform: m.Translation2x3(unit.Position.X, unit.Position.Y-36), Layer: layerLabels,
		}, canvas.Outline(2, g.Black))
	}
	return kernel.NoResult{}
}
```

### Command lists, entries and the sort key

([canvas: the feature list, where 2D ends and its users begin, and its name](https://github.com/dvoyni/cog/issues/864), [canvas: sprites, their transforms, and how they are ordered and batched](https://github.com/dvoyni/cog/issues/867), [canvas on the kernel](https://github.com/dvoyni/cog/issues/873))

- **An entry** is one thing recorded into a command list for a frame, with its sort key: a `Sprite`, a `Shape`, a run of `Text`, or a mesh, a `Mesh` of a mesh file or triangles given for that frame alone. A frame's entries are forgotten once drawn.
- **`canvas.CommandList` is a task parameter whose `Declare` gives each registered task a command list of its own,** as ecs's `CommandBuffer` gives each system one.
  - The lists are ordered by registration: plugin order, then the order each plugin registers its tasks. That order breaks ties after layer and order, so there is no number to choose.
  - A task whose jobs run twice in one frame records both into its command list, in the order the jobs run. A game that needs them ordered gives their entries different layers or orders.
  - A `Frame` parameter beginning lists at orders the user picks, as render's command lists are, was weighed. It needed a unique number per list for a tie-break that rarely shows.
- **The sort key is `Layer int32`, then `Order int32`, then the command list's order, then the recording order.** The order is strictly painter's, with no depth buffer.
  - `Layer` and `Order` make one 64-bit key. The lists are joined in list order and sorted stably by it, so the last two parts cost no bits.
  - A radix sort, a byte to a pass, skips the passes whose digit is alike for every entry, such as the high bytes of a few layers.
  - Each entry carries its place among the merged lists through the sort, so the inspection still answers its command list's place and its own.
  - `int32` rather than `int`, which would widen the key to 96 bits, a third more passes.
  - Prior art agrees: every engine orders by a few integer keys and then painter's order.
- **`OrderOf(y float32) int32`** maps every float onto its own `int32` in the same order, for y-sorting with no scale to choose: `Order: canvas.OrderOf(position.Y)`. −0 sorts as +0, and NaN after every number.
  - It keeps the order, not the distance, so `OrderOf(y)-1` sorts just under `y`, as a unit's shadow does.
  - Y-sorted entries and hand-stacked ones belong in different layers, since `OrderOf(1)` is 1065353216.
- **Equal keys keep their call order** by default. A layer named in `Config.RegroupedLayers` may regroup its entries of equal keys by batch, for a UI or particles whose order within a key does not matter. v1 never merged entries that were not adjacent.
  - A run of equal keys regroups in the order its batches first appear: the entries of its first entry's batch, then those of the first batch left, each batch's in call order. Runs of different keys never mix.
- **Bulk calls take parallel slices,** `DrawSprites([]Sprite)` and `DrawSpritesWith([]Sprite, []T)`, and the same for meshes, so an ECS chunk's entry and argument columns go in as they are. The slice's order is the recording order. Slices of different lengths are refused, none of them recorded, and reported once for the command list as `ReportKindSliceLengthsDiffer`.
- **A command list may be narrowed** ([canvas: what ui needs of it](https://github.com/dvoyni/cog/issues/992)). `list.Narrowed(NarrowOptions{Layer, Order, Clip})` answers another `CommandList` that records into the same list.
  - Its layer and order replace each entry's own. Its clip is intersected with the entry's, and nothing is drawn where the two do not overlap, though a zero clip still means none.
  - Narrowing again composes, and `SetCamera` on a narrowed list panics.
    - The later call's layer and order win, zero as any other value, and entries keep within the clips of both. So narrowing a narrowed list's clip alone takes giving its layer and order again, which `Narrowed`'s comment says. Keeping the first layer and order was weighed: the later call's would be given and ignored.
  - An entry is narrowed as it is recorded, in the list's own copy, so a bulk call's slice is left as given, sorting, culling and batching know nothing of narrowing, and an inspected entry shows what was drawn.
  - Clips that do not overlap, those that only touch among them, leave the entry a clip of no area that is not the zero one, which every camera culls (see *Clips and culling*). Recording no entry was weighed: the inspection would then say nothing of why nothing is on screen.
  - A narrowed list's entries are of one sort key, so a layer named in `Config.RegroupedLayers` may draw them out of the order recorded, which `Narrowed`'s comment says.
  - ui hands one to each visual it draws.
- **`list.NextEntry()` answers where the next entry recorded will go** (same ticket), as the command list's index and the entry's index in it, the two figures an inspected entry carries, so a caller can say which entries it recorded. A camera is no entry, and a call that records nothing takes no place. Outside the frame nothing is recorded, so what it answers names no entry.

### Sprites, transforms and pivots

([canvas: sprites, their transforms, and how they are ordered and batched](https://github.com/dvoyni/cog/issues/867), with `TexelScale` from [canvas: what v1 offered that v2's design lacks](https://github.com/dvoyni/cog/issues/878))

- **A `Sprite`** draws an image's region through a transform about its image's pivot: `Sprite{Image, Frame, Transform, Size, Tint, Material, Crop, Clip, DrawMode, TexelScale, Filter, Layer, Order}`, recorded with `DrawSprite`, `DrawSpriteWith`, `DrawSprites` and `DrawSpritesWith`.
- **An entry's transform is an `m.Mat2x3`,** a new type in libs/m. It has 2 rows and 3 columns, since m indexes elements by (row, column), as mathgl names it, and it is stored column-major like the rest of m.
  - Its 24 bytes are WGSL's `mat3x2<f32>` byte for byte, so it is copied into the instance data as it is. WGSL names the columns first, which the type's doc comment says.
  - `m.Mat3` keeps its one meaning, the linear part of a 3D transform (`Scaling3`, `RotationZ3`, `Quat.Mat3`). A homogeneous `Mat3` would take 48 bytes in the instance data, and would allow a bottom row that canvas would have to honour or drop.
  - libs/m gains its multiply, inverse and point transform, `Translation2x3`, `Rotation2x3`, `Scaling2x3` and `TRS2x3(translation, rotation, scale)`, and `.Mat3()` for the homogeneous form. `a.Mul(b)` applies `b` first.
  - A zero transform means identity.
  - v1 kept the parts and composed them in the vertex shader. A parts struct is the ECS plugin's, which writes the matrix into the entry.
- **`Size`** is in world units, zero meaning the frame's size in texels, and a zero on one axis keeps the aspect ratio, as in v1. It is apart from the transform's scale because a sliced or tiled sprite keeps its corners and its tiles at their texel size within it.
- **No hierarchy.** Parenting is the user's or the ECS plugin's, composed into the matrix.
- **Mirroring is a negative scale** about the image's pivot, so there is no flip. canvas culls no faces, so the reversed winding still draws, and a sliced sprite mirrors its corners with it. A material reading a direction in the image's space sees it mirrored, as it already sees it rotated.
- **The pivot is the image's:** `ImageOptions.Pivot`, a `Pivot{Fraction, Texels}`, the two added.
  - `Fraction` is a fraction of the frame's size from its centre, ±½ at its edges, and `Texels` is added in texels. "Bottom centre, 3 texels up" is `Pivot{Fraction: m.Vec2{Y: 0.5}, Texels: m.Vec2{Y: -3}}`.
  - Zero is the centre. The named pivots are `PivotCenter`, `PivotTopLeft`, `PivotTop`, `PivotBottom`, `PivotBottomLeft` and `PivotBottomRight`.
  - It is measured in the image's own space, x right and y down as its rows run, so it does not wait on the camera's axis.
  - A sheet has one, measured within each frame. Per-frame pivots come with sidecar formats, later.
  - **`Assets.ImagePivot(image)`** answers it, from the image's options alone, for a caller that places any image by a rectangle, as ui does ([ui: images, nine-slices, materials and tint](https://github.com/dvoyni/cog/issues/1018)).
- **No entry has an origin of its own.** An entry turning about another point composes a translation into its transform.
- **A converter's output bounds place it.** Size and pivot are measured on the converter's input. The region drawn is its output, at the bounds `Convert` answers within the input: a trim's keep the frame's coordinates, and a grown image's begin above and left of 0, 0.
  - A trimmed sprite stays where it was.
  - A halo entry over `ImageFromFile(path, ImageOptions{Convert: DistanceField{Spread: 8}})`, given the sprite entry's transform and size, lines up at any pivot and size, its field reaching 8 texels beyond the art. Without the rule it would line up only with a centred pivot at the natural size.
  - A sheet's converter runs on each frame apart, measured on it, so a distance field never reads a neighbour's edges.
- **`Tint`** is a straight-alpha `m.Color`, premultiplied by canvas, zero meaning white. It only multiplies. v1's tint ramp, neutral at `#6D6D6D` so that it could lighten, is gone: a flash to white is a material that takes its amount as an argument.
- **`Material`:** zero means the default material.
- **`Crop{Left, Top, Right, Bottom}`** is the fraction of the full rectangle left out from each side, zero drawing all of it. A cropped entry draws part of its full rectangle and keeps its pivot, so a fill bar shrinks from one side rather than re-centring.
- **`Clip`** is a rectangle of the world, zero meaning none, per entry rather than a stack (see *Clips and culling*).
- **`DrawMode`** is `Stretched`, `Sliced`, `Tiled`, `TiledX` or `TiledY`.
  - **Nine-slice insets** are `ImageOptions.Slice`, an `Insets` in texels, and `ImageOptions.SliceHollow` draws nothing in the centre cell, for frames, as v1's `NineSliceNoCenter` did.
  - **A sliced sprite is one instance.** The fragment stage remaps its coordinate piecewise and samples with `textureSampleGrad`, so it can rotate. v1 sliced on the CPU into up to nine instances, with rotation and origin zeroed.
    - The CPU writes the centre cell's edges into the instance data, as fractions of the frame and of the unit square, so the fragment stage maps one cell onto the other with no division by the atlas's size.
    - Corners larger than the sprite, at its `TexelScale`, shrink keeping their ratio until they meet, as insets meeting past the frame do, and a negative inset is zero. v1 kept the leading corner whole and cut the trailing one, which a mirrored panel shows the wrong way round.
    - A hollow centre is a question of coverage, as a rounded shape's corners are: `canvas_covers` answers false there, so a material discarding what it does not cover draws nothing in it, whatever its blend, and `canvas_sample` answers it transparent without sampling.
  - **A tiled sprite** wraps within its region, whose gutter wraps on the axes its image tiles along, so it tiles without seams, as v1's did. The shader samples with gradients of the unwrapped coordinate, so the seam does not drop to the smallest mip.
    - `Tiled` repeats along both axes, from its top left corner. `Wrap` decides only whether a seam blends: along an axis the image does not wrap, each tile's edge meets the next unblended.
    - An image drawn from a texture of its own, or a render texture's, has no gutter, so its sampler repeats along the axes it wraps, a change of which breaks a batch. A render texture's image of part of it then reads the texture's opposite edge at its seam, and one of a format encoding nothing, decoded after filtering, blends its seams in encoded colour, darker than an sRGB texture's.
    - The software adapter's linear filter wrapped the coordinate and clamped its footprint, so it never blended across a repeating texture's edge; the wgpu fork's software backend now wraps each texel of the footprint on its own, as its gather and compare samples did.
    - **`TiledX` and `TiledY`** repeat along their axis and stretch across the other, for a tiled nine-slice's edges, `Tiled` staying both ([canvas: what ui needs of it](https://github.com/dvoyni/cog/issues/992)). `TexelScale` sizes their tiles along the axis they repeat, and the sprite's size stretches them across, as v1's `TileX` and `TileY` did. The three share one mode of `canvas_sample`: the instance data's tiles are zero along a stretched axis, where it takes the square's point as it is. One tile across, wrapped as the others are, was weighed: a pixel a multisampled camera shades past the sprite's edge would read the opposite edge.
  - **`Assets.ImageSlice(image)`** answers an image's slice insets, beside `ImageSize`, for a caller sizing by them (same ticket). It reads the image's options alone, so it answers before any draw, a negative inset zero. Insets meeting past the frame are answered as given: shrinking them takes the frame's size, which it would have to read the file's header for, and could fail to.
- **`TexelScale`,** zero meaning 1, is the scale a sliced sprite's corners and a tiled sprite's tiles take their texels at, for art drawn at 2× or a UI's own scale; a stretched sprite ignores it. A sprite has one draw mode, so it is never sliced and tiled at once, and one field serves both. v1's separate flags allowed both, an exclusion it documented without enforcing.
  - **canvas's sampling helper is the one documented way** for a material to sample an entry's image, written in canvas's material guide. It takes its own derivatives, so a material calls it in uniform control flow, before any discard, as canvas's default material does. The remapping cannot move to the vertex stage, since tiling wraps per pixel, and v1's [canvas: wrap a tiled sprite's uv inside its atlas sub-rect in the shader, so tiling no longer leaves the atlas](https://github.com/dvoyni/cog/issues/440) showed that a custom fragment stage sampling on its own silently stretches tiled and sliced sprites.
- **`Filter`** is `FilterLinear` or `FilterNearest`, per entry, as v1 chose it per sprite. Zero, `FilterDefault`, means `Config.DefaultFilter`, for sprites and meshes alone; a run's zero filter is its font's (see *Text: runs and layouts*). It is not the image's, since a filter is baked into no pixel, and an image with two filters would be packed twice.
- **The material argument** goes through `DrawSpriteWith` and `DrawSpritesWith`, checked at the draw (see *2D materials*).
- **Edges are hard,** sprites' and shapes' alike. A camera's multisampled target, which render resolves, smooths every entry at once.

### Images, the atlas, regions, gutters and mips

([canvas: auto-atlasing, what is packed and when, and how a sprite names its region](https://github.com/dvoyni/cog/issues/866), with `SourceRect` and `ImageSize` from [canvas: what v1 offered that v2's design lacks](https://github.com/dvoyni/cog/issues/878), and `ImageFromTexture` from [canvas prototype](https://github.com/dvoyni/cog/issues/871))

**Naming and residency**

- **An `Image`** is a path in the FileSystem and its `ImageOptions`, interned into a plain, pointer-free, comparable value by `ImageFromFile(path, options…)`, or a render texture and its options, by `ImageFromTexture` (see *A render texture is not packed*).
  - Making one loads nothing. Each `ImageFromFile` takes the table's lock and hashes its path, so a game makes an `Image` once, as it names its art, and keeps it, rather than calling `ImageFromFile` for each entry it draws.
  - `ImageFromFile` takes at most one set of options, so the common case reads `ImageFromFile("water.png")`. A second set is reported once and ignored.
  - Its options are its colour space (`ColorSpaceSrgb`, the zero, or `ColorSpaceLinear`), `Wrap` for the axes it tiles along, a sheet's `Grid{Columns, Rows}`, its `Pivot`, `SourceRect`, `Slice` and `SliceHollow`, and a converter.
  - Images are never released; a game's paths are a bounded set.
  - Every resource is a path: bytes that are not files go into a memory mount, and a user's generated pixels are loaded that way too.
- **A sprite names its `Image`, and a `Frame` for a sheet,** counted along its rows, as v1 named sprites by path.
  - **Its first draw loads it.** render picks up a load requested during recording at its second pickup point, so the image is decoded, packed and drawn in that frame. The first frame recording it loads it even when every camera culls it, since its bounds need its size.
  - **The decode lands on that frame.** `Assets.Preload(image)` from any task moves it onto the kernel's workers, for a loading screen, and `Assets.Preloaded(image)` answers when the image's decode and a converted image's conversion are done, so the loading screen holds until then.
  - **A failed load** draws render's magenta and is reported once.
- **canvas owns residency.** There is no acquire, no release and no count.
  - An image stays from its first draw until it is unloaded by path or prefix, `Assets.Unload("level1/")`, as v1's `UnloadSprite` did. A later draw loads it again. A prefix is a folder, ending in a slash, so `"level1/"` leaves `"level10/"` as it is.
  - Otherwise, when its atlas is at its ceiling, images are evicted by last use, never one drawn this frame. Those last drawn in one frame go in their paths' order.
  - `Assets` holds read locks alone, so `Preload` acquires the file from render at once, its body decoded in render's background, or queues a converted image's file for canvas's decode jobs, and `Unload` is queued: the next drawing job, the one task writing canvas's renderer, frees the regions and takes the preloaded sources before it packs that frame's images. An image unloaded in a frame that draws it is loaded again in that frame.
  - **What the caller's side keeps of a path sits in one private file table,** keyed by path under one mutex: its stamp, its header's size as `ImageSize` read it, its preloads (a texture acquired, a converted image's file queued or decoding, its frames queued, converting or converted), and the keys of the reports raised for it, with the queues of unloaded prefixes, of the files waiting for a decode job and of the frames waiting for a conversion job. `Unload` is one call on it, forgetting what lies under the prefix, re-arming exactly the reports recorded there, releasing its preloads, taking its frames from a decode or a conversion running, and queueing the prefix, so a new per-path report raised through the table needs no change to `Unload`. Reports of no path, such as an image of a render texture's, are raised as before. The drawing job's state stays with its owners, the atlas set's packed frames and the renderer's mesh files, which take the queued prefixes; the intern tables stay out, since a handle outlives an unload.
  - Glyphs are cached and evicted the same way.
- **Options that change no pixel are not packed.** The pivot, the slice insets and `SliceHollow` are not part of what is packed, so images that differ only in them share their regions.
- **Sheets:** each frame is packed as a region of its own, with its own gutter, so frames never bleed into one another under filtering, and each tiles and takes mips cleanly. v1 named frames as pixel insets into one packed image. Sidecar formats such as Aseprite's or TexturePacker's are a user's, or later work.
- **Any rectangle of a file:** `ImageOptions.SourceRect`, in texels, zero meaning the whole file.
  - The image is that rectangle, packed as a region of its own with its own gutter, as a sheet's frames are. Its natural size is the rectangle's, and its pivot is measured within it.
  - A `Sheet` grid may cut a source rectangle, for a file holding several sheets. Several rectangles of one file decode it once.
  - An irregular sheet is one image per rectangle, and a tiled nine-slice is nine.
  - A sheet's zero `Columns` or `Rows` is one, so `Grid{Columns: 8}` is a strip. Each frame is the rectangle's size divided by the grid, texels left over unused.
  - A `SourceRect` reaching past its file, or one whose frames hold no texel, and a sprite's `Frame` past its sheet's last draw nothing, culled as an entry no camera sees, reported once for its path as `ReportKindFrameOutOfBounds`; `Assets.ImageSize` answers false for them. Drawing the whole file instead was weighed: a sheet is often large enough to need a texture of its own, and a bad frame is an addressing mistake, not a missing asset, which draws render's magenta. Unloading the path looks again at its next draw. A cell is keyed by the rectangle of the file it holds and its wrap, so images of equal rectangles written two ways share it.
  - v1's per-draw insets were weighed. A rectangle cut at the draw can't be packed apart, so it would bleed under filtering and couldn't tile.
  - The option is not called *region*: a region is a rectangle of an atlas, where an image is packed.
- **An image's size before it is drawn:** `Assets.ImageSize(image) (m.Vec2, bool)`, as v1's `SpriteSize` was.
  - It reads only the file's header, with `image.DecodeConfig` through platform's FS, cached per path.
  - It answers the size in texels of a sheet's frame; of a converted image's input, since size and pivot are measured on the input; and of a render-texture image's texture, through render's `Inventory.TextureDescriptor`.
  - A missing file answers false and is reported once.
- **A render texture is not packed.** `ImageFromTexture(texture, options…)` interns one into an `Image`, drawn through a 2D-array view of its own, of its mip level 0 and layer 0 alone, where a camera into it draws. It takes its colour space from its options as any image does, so a Unorm texture holding encoded colour is marked `ColorSpaceSrgb` (see *Blending in the target's space*).
  - Its size, and the rectangle a `SourceRect` or a sheet's frame cuts from it, come from render's `Inventory.TextureDescriptor` at its first draw, its texels taken as premultiplied, as a camera draws them.
  - Its view is the batch's texture, so it breaks a batch as a change of atlas does.
  - A texture render does not hold at its first draw draws nothing, reported once for the texture as `ReportKindImageTextureRefused`, and `Preload` loads nothing for it.
  - A view of every level was weighed: a camera draws level 0 alone, so a sprite drawn smaller than its texture would read levels no camera wrote.

**Atlases and pages**

- **An atlas holds one format.**
  - canvas keeps a plain sprite atlas for each colour space a load asks for, sRGB by default, each made the first time it is needed.
  - It keeps an atlas for each converter and the format it answers, so equal converters' images share one (see *Converters*).
  - Glyphs have an atlas of their own (see *Text: glyphs*).
- **The white texel** that shapes draw over is reserved in the sprite atlas when it is made, and never released, so shapes batch with sprites. v1 did the same.
- **An atlas is one 2D-array texture, and each layer is a page.** A region's page travels in its instance data, so entries on any page of one atlas share one binding and batch. Only a change of atlas breaks a batch.
- **Growing:** a full atlas doubles its layer count. canvas makes a new array and copies the old layers into it on the GPU, so an atlas is always one texture. The copy is of every mip level of each old layer, so pages packed before the growth keep their mips. An atlas growing again before its copy is recorded copies its old layers once, into its last array. The page side and the ceiling on layers are `Config` fields. Under WebGPU's defaults (8192², 256 layers) memory bounds a page first: one RGBA8 layer at 8192² is 256 MiB.
- **Overflow:** some images get a texture of their own:
  - one larger than the `Config` limit, zero meaning half the page side;
  - one that does not fit once the atlas is at its ceiling and nothing can be evicted.

  Their texture is a one-layer array, so the same shaders draw them, exactly their size with no gutter, so an image as large as a page takes a texture of a page's size, not a larger one: the sampler's clamping at the texture's edge continues its edge as a gutter would, and its mips are the whole texture's. A tiled one wraps through its sampler's address mode instead. Nothing is refused for good: a full atlas costs batches, not pixels, and it is reported once. v1 cached its refusals.
- **The allocator** is a shelf allocator that frees each region and merges free neighbours, as etagere does under WebRender and glyphon. No MaxRects or skyline implementation frees one rectangle, and v1 reused a slot only for an image of the same padded size. Compaction is not built now; regions are found through canvas's table, so they can move later.
- **The atlas type is public,** for users building caches of their own, such as a UI's rasterised text. canvas's sprites and glyphs are built on it (see *The atlas package*).

**From pixels to pages**

- **A plain image takes the GPU path.**
  - Its source is loaded through render's `AcquireTexture`, so render's loader, sharing and failures serve it unchanged.
  - canvas fills its padded cell with one draw, premultiplying it, so filtering a cut-out edge never darkens it. The fill clamps or wraps the coordinate per axis, so the same draw writes the gutter. Each page packed into that frame is one pass, a draw for each cell, recorded at the start of the frame's lowest camera order's render command list, before any camera's pass, so every camera sampling the atlas draws after it. A frame drawing nothing keeps its packings for the next that draws.
  - The source is released afterwards.
  - **Packing waits for the drawing job.** A batch key names its atlas, known only once its image is packed, so the drawing job finds each entry's batch key as it packs the frame's new images, and regroups the sorted entries by them; the sort task sorts by key alone.
- **Converters:** `ImageOptions.Convert` is a `Converter`, implemented by comparable values. ([canvas: an atlas per converter and the format it answers](https://github.com/dvoyni/cog/issues/935))

```go
type Converter interface {
	// Format answers the format of the atlas its output is packed into, for an image of space.
	Format(space ColorSpace) render.TextureFormat
	// Convert answers frame converted: texels in that format, row by row with no padding,
	// colour premultiplied, and their bounds within the frame.
	Convert(frame *image.NRGBA, space ColorSpace) (texels []byte, bounds image.Rectangle)
}
```

  - **canvas keeps an atlas for each converter,** by value, with the format it answers, made at the first image it converts. So images converted by equal converters share one atlas and batch together, and `DistanceField{Spread: 8}` and `{Spread: 16}` draw from two. One atlas per converter type, with per-image parameters, and an atlas an image names, through an `ImageOptions.Atlas` and a `MakeAtlas`, were weighed.
  - **A trim answers its image's colour space's RGBA8 format,** the plain atlas's, so its sprites batch apart from plain sprites and from shapes, whose white texel is in the plain sRGB atlas.
  - **`Convert` is given the colour space,** since premultiplying an sRGB texel takes decoding it, multiplying it by its alpha and encoding it again, as canvas's fill of a plain image does on the GPU. `libs/m` does it: `m.NewColorSrgb8(r, g, b, a).Premultiply().Srgb8()`. The decision first gave only `Format` the space, which left a converter of an sRGB atlas premultiplying in the encoded bytes, darkening a translucent edge.
  - **It answers bytes, not Go's image types,** so the atlas package takes them as they are and stays self-contained, and a format such as R8 needs no image type of its own.
  - `canvas.DistanceField{Spread}` bakes a distance field (see *Distance fields and profiles*), so the SDF pipeline runs through the general one.
  - Equal converters share an image: a converted cell is keyed by its file's rectangle, its converter and its wrap. One that is not comparable is refused at `ImageFromFile`, which drops it, since interning compares it, and is reported once at the image's first draw, as a second set of options is. Its image is drawn unconverted. So is a render texture's image given a converter, whose texels are never on the CPU, dropped by `ImageFromTexture` the same way.
  - A converted image is read through platform's FS, decoded and converted on the CPU in the job that first asks for it, as render compiles a shader in its caller's job: the drawing job, or, for one `Assets.Preload` asks for, canvas's decode and conversion jobs. The drawing job decodes a file once for the frames and rectangles it packs of it.
  - **A preload converts on the kernel's workers** ([canvas: a distance field converts at its first draw, in the frame job, and Preload can't convert it ahead, so a screen showing many fields stalls for seconds](https://github.com/dvoyni/cog/issues/1140)). A game naming a distance field for each piece of a board's art converted them all in its first frames, seconds of a frozen screen behind a loading screen already gone. `Preload` queues each frame of the image's sheet, holding the file decoded, in the file table; the next drawing job publishes a private event counting the frames queued since, and its handler schedules a conversion job for each, holding canvas's state for read alone, which no task writes, so they run on every worker beside the frames canvas draws. Each job takes the frame queued first off the queue, converts it outside the mutex and keeps its output until its first draw takes it, which then only packs it. A converter's calls may so run at once, which its doc says. `Preloaded(image)` answers false while a frame of it is queued or converting, for a loading screen to hold on.
    - **The jobs run in the background** ([canvas: Preload's conversion jobs take every kernel worker, so frames drawn during a preload fall to 8–20 fps](https://github.com/dvoyni/cog/issues/1141)): `Configurator.RunInBackground` has a worker take one only when no other job is ready. Scheduled in one burst, they first queued ahead of every job of the frames after, which the kernel's workers take first come, first served, and a loading screen drawing while a game preloaded 223 distance fields fell to 8–14 frames a second. A worker still takes one whenever it finds nothing else, so the conversions use every worker idle between frames, and a frame's job that becomes ready while every worker converts waits for a conversion to end. Holding a worker back for the frames was weighed: it would double the preload on a kernel of two workers.
    - A frame drawn before its conversion ends takes the file preloaded and converts it in that draw, as one not preloaded is converted, and the conversion running drops its output. Waiting for the job in the drawing job was weighed: with the job not yet started, a kernel of one worker would wait for good.
    - An unload takes its path's frames the same way, so a conversion running for a file changed since drops its output.
  - **A preload decodes on the kernel's workers too** ([canvas/render: a preload's files are decoded serially inside the frame's and the caller's jobs, so the Deck drops to 25–37 fps while a game preloads its art](https://github.com/dvoyni/cog/issues/1143)). With the conversions off the frame, the decoding was what cost frames: `Preload` decoded a converted image's file in the caller's job, and render decoded a plain image's in the frame's decode job, one after another, so a game preloading 465 images on the Deck fell to 25–37 frames a second, or spread its preloads over 8 seconds to keep 90. `Preload` now reads nothing:
    - A converted image's file is queued in the file table, each frame of its sheet kept as decoding. The next drawing job publishes a private event counting the files queued since, and its handler schedules a decode job for each, holding canvas's state and platform's FS for read alone, in the background as the conversion jobs are. A decode job stamps the file, decodes it outside the mutex, queues each frame still decoding, and publishes the event scheduling their conversion jobs itself, so they follow at once, not at the next drawing job. A frame drawn first while its file decodes is taken and decoded in that draw, as one not preloaded is, and the decode job then queues the others alone; a file that cannot be decoded has its frames taken, so their first draw loads it through render, which reports it.
    - A plain image's file is acquired from render with `Inventory.AcquireTextureInBackground` (see *Delta to render*), which decodes its body in render's own background jobs and writes it once decoded, and `Preloaded` asks render's `TextureDecoded`. Decoding it in canvas and handing render the texels was weighed: render owns loading a file into a texture, its colour handling, mips and reloads, and a 3D plugin preloading a texture needs the same.
    - A converter that panics in its job is logged by the kernel, as any task's panic is, and leaves its frame to its first draw, so `Preloaded` does not answer false for good.
    - The jobs start as canvas next draws, not in `Preload`'s call, which has no kernel to publish through; a loading screen draws frames while it waits, as `ReloadChanged`'s font reload waits for the drawing job too.
    - A converted image stays preloaded until its path is unloaded, so preloading it again converts nothing, drawn or not. The output is then put into its cell of its converter's atlas with the atlas package's `Put`, its gutter wrapped or its edge continued as a plain image's is, and copied by the atlas's next `RecordCopies`, with no GPU fill. An output too large for a page, or one its atlas at its ceiling has nothing to evict for, is made a texture of its own with `MakeTexture` from its texels, its mips generated before any camera's pass.
  - Each frame is converted apart, its bounds beginning at 0, 0, as its own image, so a converter never reads a neighbour.
  - A file canvas cannot read or decode loads through render instead, unconverted, so render draws its magenta and reports it, as for any image. A report of canvas's own was weighed: it would copy render's failure handling, its magenta and its forgetting at unload. An output of no texel draws nothing.
  - A converted cell's frame is placed by its bounds within the cell, zero for a cell holding its frame, so only a converted image carries them.
  - A sprite's `Crop` is of the output, the square it draws. A crop of the frame was weighed: a side not cropped would have to reach the output's edge and a side cropped the frame's, a jump at the smallest crop.
  - A user's own converters are plain structs: trimming, palette swaps, outline extraction.

**Gutters and mips**

- **The gutter** is extruded, its edge continued, by default. It is wrapped from the opposite edge on an axis an image marks as tiling, so tiling wraps in the shader without seams. A tiled and a plain load of one file are different images.
- **Mips are generated unless `Config.DoNotGenerateMipMaps` is set,** which suits pixel-perfect games. With it set, a page has one level and a 2-texel gutter, packed with no atlas grid.
- **`Config.MipLevels`, zero meaning 3, fixes the gutter and the atlas grid,** both 2^(levels−1) texels: 4 at the default.
  - An image's left and top edges sit on an atlas grid line.
  - Its right and bottom gutters reach the next atlas grid line plus the gutter.
  - Bilinear sampling at the deepest level then reads only the image's own texels and gutter.
  - Each page is made with exactly that many levels, so nothing samples a level that mixes cells.
  - The page side must be a multiple of the atlas grid holding the white texel's cell; `Config.AtlasPageSize` is raised to the next side that is, and reported once.
  - At one level the atlas grid is 1 and the gutter 2, as with `DoNotGenerateMipMaps`: the gutter is the atlas grid, but never less than the 2 texels linear filtering needs.
  - The white texel is packed and put as the sRGB atlas is made, as any image's texels are put, its cell continuing it. Its cell lies on the atlas grid, so every level of its page's mips, which the first frame's list makes, is white throughout: the first frame drawing anything records its copy and those mips. Writing its cell at every level as the atlas was made, so no mips were needed, was the first build's; it was a workflow of its own beside every other image's.
  - An image's own texture has the page's levels, or as many as its size has, its mips the whole texture's.
  - A linear filter reads between levels linearly too; a nearest one takes the nearest level.

  | Levels | Smallest clean scale | Gutter = atlas grid | 16×16 cell | 64×64 cell | 256×256 cell |
  |---|---|---|---|---|---|
  | 2 | ½ | 2 | 20² | 68² | 260² |
  | 3 | ¼ | 4 | 24² | 72² | 264² |
  | 4 | ⅛ | 8 | 32² | 80² | 272² |
  | 5 | ¹⁄₁₆ | 16 | 48² | 96² | 288² |

- **Each image's chain comes from its own texels.** Every 2×2 block the mip filter averages lies inside one cell, so render's mip pass over a whole page is as clean as a chain per image. Box-filtering a whole atlas would otherwise mix images. canvas regenerates the mips of the layers it packed into, once per frame, with render's `CommandList.GenerateMips` after the passes that packed them (see *Delta to render*). A frame's packing passes and their mips are recorded at the start of its lowest camera order's render command list, before any camera's passes, so every camera sampling the atlas draws after them.
- **A gutter is for linear filtering;** an entry's filter is its own.

### The atlas package

([canvas: atlas residency as one module, owning where every image frame and glyph lies](https://github.com/dvoyni/cog/issues/927))

- **`plugins/canvas/atlas` is public,** a subpackage of canvas's module as `canvastest` is, not under `libs/`, since it is built on render's `Inventory` and `CommandList`. canvas's sprite atlases and glyph atlas are values of it, so a plugin's own cache, such as a UI's rasterised text drawn through a 2D material of its own that binds the atlas's texture, packs as canvas does.
- **What it holds:** an `Atlas` is one atlas, one 2D-array texture whose layers are its pages, of one format: `R8Unorm`, `RG8Unorm`, `RGBA8Unorm`, `BGRA8Unorm` or their sRGB forms. Each image is a cell of its own on the atlas grid its mip levels set, its gutter around it, packed by its page's shelf allocator. What the texels mean is the shader's business.
- **Its interface:**
  - `New(inventory, Descriptor)` makes an atlas of one page. The descriptor names its label, format and page side, its mip levels, its gutter, whether `Put` clears the gutter, and its ceiling of pages. A format it holds no texels of, or a page side off the atlas grid, panics. At more than one mip level the gutter is raised to a multiple of the atlas grid, and the atlas grid at least, as canvas's sprite atlases have always had it.
  - `Pack(inventory, width, height)` answers where an image lies, or `ErrTooLarge` for a cell no page holds, or `ErrFull` at its ceiling with no room. It grows the atlas itself, doubling its pages, and a growth not yet copied merges into one copy, so growing and reporting an atlas full are written once for glyphs and sprites.
  - `Put(region, texels, wrap)` copies an image's texels at once, the caller free to reuse them, and fills the whole cell, its rounding and gutter included: from the opposite edge along an axis it wraps, its edge continued along any other, or transparent black under `ClearGutter`. A cell packed again so keeps nothing of the image before it.
  - `Free(region)` gives a cell back, forgetting a put of it still to record. `Cell` and `TextureRect` place a region, and `Texture` and `PageCount` answer the texture as it is now and how many pages it has; a growth replaces the texture, so it is read as a draw binds it.
  - **Recording takes two calls,** in one list before anything samples the atlas. `RecordCopies` records a growth's copy of every mip level, releasing the texture it replaced, then the puts, from one temporary buffer. A caller filling cells on the GPU, as canvas does for plain images, records its passes next. `RecordMips` then records the mips of each page packed into since its last call, once a page. Neither records or allocates anything with nothing pending. One `Record` taking a fill callback was weighed: a method value passed every frame risks allocating, which the allocation gate would catch.
  - `Empty` frees every region, as a lost device leaves the texture empty, keeping its pages and forgetting what was still to record. `Release` releases its texture.
  - An atlas is not safe for concurrent use: one task at a time packs, puts and records it, as canvas's drawing job does its own.
- **What it leaves to its users:** what each region holds and how it is found again; what to evict when `Pack` answers `ErrFull`, and when to free a cell; filling a cell on the GPU; binding its texture as it is now; and starting afresh after a lost device. canvas's atlas set keeps each of these for its own atlases: its table of images, eviction by last use, its pack pass and `startAfresh`.
- **An image's own texture is not an atlas.** An image too large for a page, or one packed when its atlas is full, has no pages, no gutter and no growth, so it stays a texture of canvas's own.
- **The package has a `Wrap` of its own,** and `canvas.Wrap` stays canvas's. `Put` is named so because "write" did not say which way the bytes go.

### canvas's atlas set

([canvas: the atlas set, owning where every image frame and glyph lies](https://github.com/dvoyni/cog/issues/934))

- **`atlasSet` is where canvas keeps what its entries draw from,** private and the drawing job's alone: the plain atlas of each colour space, the atlas of each converter and the format it answers, and the glyph atlas, each image's drawn frames (packed, of a render texture drawn through a view, or found to draw nothing), images' own textures, the glyphs packed, and the frame count eviction reads. Mesh files stay the renderer's.
- **The renderer's frame is five steps:**
  1. `beginFrame`;
  2. `unload` for each path `Assets.Unload` queued, which the file table hands over through a method of its own, beside the mesh files' unload;
  3. `find` for each entry's frames and `findGlyphs` for a run of text's glyphs, marking each drawn and noting what they miss, the entry keyed while nothing has missed;
  4. `placeMissed`, which packs only what was missed, so packing evicts nothing the frame draws, and answers whether growing an atlas replaced its texture, every entry then keyed again, and the rest keyed once placed;
  5. `recordUploads`, in the lowest order's render command list before any pass: each atlas's `RecordCopies`, then the GPU fills of plain images from a temporary buffer of their own, then the mips of images' own textures, plain or converted, then each atlas's `RecordMips`.
- **Batching and text read what the set placed,** never its tables: a drawn frame answers `inPlainAtlas()`, which a run of text's icons need, a converter's atlas not among them, and `wrapsBySampler()`, which the batch key needs, false for an image in any atlas, whose gutter wraps it.
- **Its tests run in rendertest's harness,** a test plugin's task making and calling atlases on the recording adapter, as a user's plugin would. What a put copies is read through the test's export of the bytes it staged, since the recording adapter's textures hold no texels.

### Entry kinds and drawn entries

([canvas: entry kinds as one module, answering every per-kind question of a frame's entries](https://github.com/dvoyni/cog/issues/928), [canvas: each entry kind's questions in one place, and the frame's drawn entries](https://github.com/dvoyni/cog/issues/938))

- **The private `commandList` answers every per-kind question of a frame's entries,** each one switch in `commandlist.go` that only dispatches:
  - `sortKey`, `material` and `argument`;
  - `meshFile`, the file a mesh draws, which the renderer loads before the entry's frames are found;
  - `findPlaced`, which finds each image frame and glyph the entry draws through the atlas set, marking them drawn;
  - `findDrawnEntry`, its bounds, batch key or skip;
  - `appendInstances`, into the stream of its material's stride;
  - `inspect`, its part of the `InspectedEntry`, its place among the command lists added by `drawState`.
- **Each kind's record answers `findBounds`, `batchKey` and `appendInstances`.** A mesh's and per-frame triangles' bounds are their box through their transform, written once. Batching, the sorter and the renderer name no kind, so a new kind touches its record, `commandlist.go` and the public `InspectedEntry`.
- **The material slots are one `frameMaterials` value:** the default material's, `SDFMaterial`'s and `TextMaterial`'s, and those `Assets` made as the frame began drawing. Its `find(material)` is the one lookup, and the command list takes it as one input.
- **A frame's answers are one `[]drawnEntry`,** each written at its entry's index, never appended: the entry's bounds grown by its material's `CullMargin`, its batch key, and why it is skipped, zero for none. The sorter's regroup, each camera's cull and batching read it. Three slices appended in step were misaligned by an unplaced sprite.
- **A skip is one of seven reasons:**
  - a material canvas does not hold;
  - an argument layout mismatch;
  - an argument refused;
  - a frame that draws nothing;
  - a mesh file that draws nothing;
  - a vertex stage missing;
  - a run that draws no glyph.

  `findDrawnEntry` reports nothing. Once every entry is keyed, the renderer drops the skipped entries from the sorter with `dropSkipped`, and reports each once through `reportSkip`. A frame skipping nothing does neither.
- **The renderer's frame runs in four steps:**
  1. `atlases.beginFrame`, and the unloads;
  2. for each entry, its mesh file loaded, `findPlaced`, then `findDrawnEntry` while nothing has missed;
  3. `atlases.placeMissed`, then `findDrawnEntry` for every entry from the first miss on, or for every entry when an atlas moved;
  4. `dropSkipped` and the skips reported, the regroup, the cull for each camera, then the batches, each entry's instances from `appendInstances`.
- **Mesh files' loaded state stays the renderer's,** read by the command list as an input.
- **What the command list answers from a record and a material slot is tested plainly:** the sort keys, materials and arguments, and the material skip reasons. Bounds, image skips and batch keys' textures depend on the atlas set's placements, so they stay tested through the kernel. The sorter's and batching's tests take their keys from the command list.

### Shapes

([canvas: sprites, their transforms, and how they are ordered and batched](https://github.com/dvoyni/cog/issues/867), [canvas prototype](https://github.com/dvoyni/cog/issues/871), [canvas: what v1 offered that v2's design lacks](https://github.com/dvoyni/cog/issues/878))

- **A `Shape`** fills or strokes a rectangle, or draws a line: `Shape{Kind, Rect, From, To, Width, Radius, Transform, Tint, Material, Clip, Layer, Order}`, its `Kind` `Fill`, `Stroke` or `Line`, recorded with `DrawShape` and `DrawShapeWith`. It is a literal, `canvas.Shape{Kind: canvas.Fill, Rect: r, Tint: c, Layer: l}`, like every other entry.
- **Shapes are sprites over the sprite atlas's white texel,** as v1's were. They take what a sprite takes (a transform, a colour as tint, a material and its argument, the sort key and a clip) and batch with sprites.
- **A fill is one sprite. A stroke is four fills inside the rectangle that do not overlap,** so a translucent colour does not darken its corners. **A line is one rotated fill** centred on its segment.
- **`Width` is in the shape's own space,** as its rectangle is, which its transform maps into the world: world units under a transform that does not scale. Zero means a hairline one target pixel wide at any zoom and any transform, the vertex stage sizing the thin axis from the camera's pixel size and the transform's columns. v1 drew nothing at zero.
- **A shape's instances share the sprite's instance data,** read by canvas's one vertex stage: each holds the part of its unit square it draws (the whole, a line's band, or one of a stroke's sides), the square's size in the shape's own space, its width and its radius. A stroke's top and bottom span its rectangle and its left and right the height between them, each as thick as its width, or its radius where that is larger, so a rounded corner's curve lies within them.
- **Distance effects around shapes:** the SDF material reads a shape's distance analytically from its rectangle, as v1's halo on fills did, so `DrawShapeWith(Shape{…, Material: canvas.SDFMaterial}, canvas.Glow(8, gold))` glows a button.
  - A shape drawn with a profile grows its quad by the profile's outer reach, the offset's length and a pixel, through the SDF material's own vertex stage, `canvas_sdf_vertex`. Its bounds grow the same way, so a glow is drawn while its shape lies outside the view by less than its reach. This is the one place a quad grows, since a sprite's distance field is baked larger.
    - A stroke's four sides grow without overlapping, each side's band reaching inwards as far as outwards, so a band inside the stroke draws once.
    - The include tells a shape from a sprite by its instance's part: a fill draws `CANVAS_PART_FILL`, and an entry that is no shape `CANVAS_PART_WHOLE`, which `canvas_is_shape` reads, so the SDF material reads a shape's distance from `canvas_shape_distance` and a sprite's from its image.
  - The same distance gives `Shape.Radius`, in the shape's own space as `Width` is: rounded corners for fills and strokes, which neither version had. The include's `canvas_shape_distance` answers a fragment's signed distance from its shape's edge in the shape's own space (a fill's rectangle, a stroke's band, a line's band), which the SDF material reads, and `canvas_covers` whether a rounded shape covers it. A material discards the fragments it does not cover, after sampling, as the default material does; one that does not draws rounded shapes square, which the include says. The edge is hard, as every entry's is.
  - A user baking a distance-field image per box was weighed. Every size and radius would have been a new image.

### 2D materials, material arguments and blending

([canvas: what a 2D material is, and how a distance-field outline is one](https://github.com/dvoyni/cog/issues/865), [canvas: the 2D camera, its projection, viewport modes and several cameras](https://github.com/dvoyni/cog/issues/869), spelt in [canvas prototype](https://github.com/dvoyni/cog/issues/871))

- **A 2D material is canvas's `Material`, a plain handle,** pointer-free and comparable, so an ECS component can hold it.
  - It is made from a descriptor: `Assets.MakeMaterial(MaterialDescriptor{Label, Shader, VertexEntryPoint, FragmentEntryPoint, Blend, Argument, CullMargin})`, and given back with `ReleaseMaterial`. The frame recording as it is released still draws it: canvas gives back its render material and its shader once it has drawn that frame, and the handle then names nothing, so a later entry of it is skipped, reported once as `ReportKindMaterialNotHeld`, as is a release of a material canvas does not hold, or of the default one, and a parameter set on either.
  - canvas makes the render material underneath, which its users never hold.
  - Its material parameters at `@group(1)` are set with canvas's own setters on `Assets`, `SetMaterialTexture`, `SetMaterialUniform[T]` and the rest, as render's. A draw uses them as they stand when canvas draws at the frame's end, which the setters' doc comments and this design say.
  - The zero `Material` is the default material.
- **Its shader is a whole WGSL file,** a path, that includes canvas's include from the `cog.canvas` mount; nothing is spliced into the code. A material with only a fragment entry point uses canvas's vertex stages: a sprite's, and a `canvas.Vertex` mesh's.
- **One model for every entry, split only at the vertex stage.** Every kind of entry's vertex stage writes the same varyings, so a fragment-only material serves sprites, glyphs and meshes alike. A glyph is a sprite drawn with the text material, as Godot runs sprites, text and meshes through one `canvas_item` shader.
- **A sprite has no vertex buffer.** Its corners come from `vertex_index`. Its instance data is an element of a storage buffer at `@group(2)`, read at `instance_index`: canvas's fixed part, then its material argument.
- **The material argument** is the value each entry gives its material, of the one type the material declares with `ArgumentOf[T]()`: a struct with any number of fields, a plain value such as a `float32`, or none. It is plain data: `ArgumentOf` panics on a type holding a pointer, a string, slice, map, channel, function or interface, whose bytes copied to the GPU would mean nothing.
  - **Reading it:** the fragment stage reads it from the instance data, by the instance's index the vertex stage passes as the flat varying `instance`. Varyings therefore never cap it; only its size does, which every instance of its stride pays. A material that needs a lot of data per entry keeps an index in its argument into a buffer it holds as a material parameter.
  - **Its layout** is checked against the shader's WGSL `Argument` struct with render's `Inventory.CheckLayout[T]`, binding `canvas_instances` at the path `[].argument` (see *Delta to render*), by render's rules for uniform blocks: the size, then each field's offset in order, names ignored and `_` fields treated as padding. It is checked as each material is made, and a mismatch is reported once for the shader and the Go type as `ReportKindArgumentLayoutMismatch`, the material's entries skipped.
  - **Its type, at the draw:** a draw's argument type is compared with the material's by `DrawSpriteWith[T]` and the other `…With` calls. It is checked as canvas draws the frame, where the material's slot is at hand: an argument the material does not declare, or one of another type, is refused, reported once for the material and the type as `ReportKindArgumentRefused`, and the entry is skipped.
  - **Without one:** a plain draw on a material that takes an argument gives it the zero value, with the instance data's tail zeroed. Each material documents what its zero draws.
  - **In ECS:** a user's argument type is a component, paired in a query with the `Sprite` component that holds the `Material` handle.
  - **The name:** an entry supplies the argument for what its material declares, as a call's argument fills a parameter. render's *material parameter* is shared by every draw of a material; the glossary keeps the two apart.
  - **Why:** no engine lets a user add a member to its per-sprite record, each offering one small per-instance value instead (Unity's 32-bit user value, Bevy's `MeshTag`, Godot's instance uniforms), and v1's record was frozen at 96 bytes. Bevy 0.20's sprite material, cached by value, breaks batches without bindless, v1's "material keyed by its values". An argument is a struct of the material's own, and is no part of the material, so it breaks no batch.
- **Blending is premultiplied throughout.**
  - A material's `Blend` is a `render.BlendState` whose colour is premultiplied. Zero means normal, unlike render's zero, which blends none.
  - canvas tests the whole value against zero, not its operation alone, since render's components leave a zero operation meaning add.
  - Constructors give the usual modes, and any other state is taken as it is:

    | Constructor | Factors |
    |---|---|
    | `BlendNormal()` | One, OneMinusSrcAlpha |
    | `BlendAdditive()` | One, One |
    | `BlendMultiply()` | Dst, OneMinusSrcAlpha |
    | `BlendScreen()` | One, OneMinusSrc |
    | `BlendOpaque()` | One, Zero, Add written out in full, which render keys as no blending |

  - Under normal blending, an entry that outputs alpha 0 adds its colour, so glows batch with the rest. A material of another blend is made from one of canvas's shipped shaders, so canvas ships no material per blend.
  - The rest of render's state is canvas's: no depth test, since the sort key orders entries, and no culling.
- **`CullMargin`,** in world units, zero meaning none, grows the bounds of a material's entries, for a vertex stage that moves vertices, such as wind sway or a shockwave.
- **No time.** render's frame carries none, and game time stops when the game pauses while real time does not, so a material that animates takes its time as a material parameter, set by whichever task owns its clock. A value every draw of a material shares is a material parameter, and a value per entry is its material argument.
- **canvas ships three embedded materials:**
  - **default,** the zero `Material`: texture × tint; shapes draw with it over the white texel;
  - **`SDFMaterial`,** a distance field drawn through a `Profile`, its argument, its shader `cog.canvas/sdf.wgsl`. It is a `Material` of a slot no `MakeMaterial` makes, of generation zero, so canvas holds it: releasing it or setting its parameters is reported once, as for the default material;
  - **`TextMaterial`,** a run's when its `Material` is zero, built on the same include, its argument the `Profile` drawn under the fill, its shader `cog.canvas/text.wgsl`, held by canvas as `SDFMaterial` is. It ignores the profile's `Spread`: each glyph's instance data carries its field's spread in its `width`, which a stroke's width otherwise holds, rather than in a field of its own, which would round every instance up from 144 bytes to 160; the include's `canvas_glyph_spread` reads it, so a custom material of runs does too. The glyph atlas has one mip level, so the text material samples it at that level, and samples it a second time only for a profile with an offset.

### Distance fields and profiles

([canvas: what a 2D material is, and how a distance-field outline is one](https://github.com/dvoyni/cog/issues/865), [canvas: auto-atlasing](https://github.com/dvoyni/cog/issues/866), [canvas: sprites, their transforms, and how they are ordered and batched](https://github.com/dvoyni/cog/issues/867))

- **Distance-field effects are one profile.** Outline, halo, glow and drop shadow each map a distance to a colour over a distance field. They differ only in the curve and the blending:

  | Effect | Constructor | Curve | Blending |
  |---|---|---|---|
  | outline | `Outline(width, color)` | a hard band | normal |
  | halo | `Halo(plateau, reach, color)` | solid out to a plateau, then falling off | normal |
  | glow | `Glow(reach, color)` | falling off from the edge | added |
  | drop shadow | `DropShadow(offset, softness, color)` | a soft band, offset | normal |

  A `Profile{Inner, Outer, Plateau, Falloff, Color, Offset, Spread}`, in field texels, is the SDF material's argument. Every outline and glow in a frame therefore batches, each entry with its own colour.
  - **The band** runs from `Inner` inside the edge to `Outer` outside it, solid out to `Plateau`, then falling off along (1 − t) to the power `Falloff`, t running from 0 at `Plateau` to 1 at `Outer`. A `Falloff` of zero is a hard edge at `Outer`. Each edge is anti-aliased over the distance's change across a pixel, and a fall always spans at least one pixel.
  - **The constructors' bands lie under the whole entry,** `Inner` the largest float32, so the entry drawn over the band leaves no light seam where its own anti-aliased edge meets the band's inner one. A translucent entry shows the band through it. A ring alone sets its own `Inner`.
  - **`Color` is premultiplied.** `Glow` gives its colour an alpha of zero, which adds under the material's normal blending, so a glow needs no material of its own.
  - **The band's colour is the profile's times the entry's tint,** as every entry is tinted: a sprite's zero tint is white, and a shape's transparent, so a shape drawn with the SDF material gives a tint, `m.White` to draw the profile's colour as it is. `SDFMaterial`'s doc says so.
  - **`Spread` is the field's,** zero meaning 8 as `DistanceField`'s does, since the material turns a field's alpha into texels by it. It is the argument's, not the instance data's: the SDF material reads everything it needs from its argument, as a user's material does, and the fixed part, which every material's entries carry, holds nothing for one material alone. A user baking a field with another spread sets it on the profile too. A shape ignores it. A `_ float32` after it pads the struct to WGSL's size of 48.
  - **An image no `DistanceField` baked** is read as a field all the same, so its alpha's anti-aliased edge makes a band less than a texel wide.
  - **A sprite's band stops at its region,** since its field holds only its spread beyond the art: an offset or a reach past it is cut off at the sprite's quad.
- **The drop shadow's offset is in world space,** the space the transform maps into. The vertex stage turns it into the image's space through the inverse of the transform's linear part, so every entry's shadow falls the same way, mirrored or not, and zooms with the world.
- **No underlay and no declared reach.** v1 collected halos on one layer under the images, and its two-layer idiom clashed with painter's order. canvas has no such concept.
  - A halo is two entries: the SDF material over the sprite's baked distance field, then the default material over the sprite.
  - Keeping halos behind overlapping images is the user's choice of layer and order.
  - The baked field holds its spread in its own pixels, so it is simply a larger sprite, and nothing has to grow a quad.
- **`DistanceField{Spread}` bakes a single-channel distance field** from an image's alpha, on the CPU, writing the distance into alpha. It runs as a converter at the image's first use, answering its colour space's RGBA8 format, so the fields of one spread share an atlas. A small command bakes fields at build time, optionally, for shipping them pre-baked (not built).
  - Its texels are white, premultiplied as its format encodes them, their alpha ½ on the art's edge, where the alpha crosses ½, falling to 0 `Spread` texels outside and rising to 1 `Spread` texels inside, `Spread` zero meaning 8. Its output is the frame grown by `Spread` on each side.
  - An R8 field would hold a quarter of the bytes, kept in [Improvement plans, by plugin](https://github.com/dvoyni/cog/issues/872): the SDF material would then have to tell a converted image's field, in red, from a plain image's or a pre-baked one's, in alpha.
  - **The distance transform is Gustavson and Strand's anti-aliased one, seeded by dead reckoning.** Each texel wholly outside the art measures to the part of the edge its nearest seed holds, a seed being a texel the art covers at all, and inside the same towards the texels not wholly covered. A seed's edge is its square when wholly covered, or the straight edge its coverage places across its coverage's gradient, clipped to the texel. A texel the edge crosses measures along its own gradient.
  - Seeds spread as 8SSEDT spreads them: one sweep down the grid and one up, each row first along the sweep and then back, each texel taking a neighbour's seed where its edge lies nearer. Sweeping until none changes was tried, the first build: over the glyphs of JetBrains Mono and Noto Sans SC, at a spread of 8, two sweeps find the least distance over every seed as often as it, within the same 0.18 of a texel at worst, and over feuds' board art, at a spread of 36, they change no texel's alpha by more than one. With them the transform takes 8 ms an image of that art where the first build took 115 ([canvas: DistanceField.Convert takes ~60 ms per 512-texel image](https://github.com/dvoyni/cog/issues/1142)). The sweeps pass over each strip of 32 texels of a row that no seed lies within the spread of, as most of a unit's grid is, its far outside and deep inside.
  - Starting from the seeds nearest by their centres was tried: a nearly covered texel can be nearer by its centre than one barely covered whose edge lies closer, and the error spread outwards, 0.9 of a texel at an anti-aliased disc's edge. Measured to the edge's segment, a hard-edged rectangle's field is exact, and an anti-aliased disc's within one 255th of its alpha.
- **A field made from pixels can only be single-channel;** MSDF needs vector outlines. MTSDF glyphs, should they come, keep their true distance in alpha too, so one SDF material reads `.a` from both.

### canvas's include and its groups

([canvas: the 2D camera, its projection, viewport modes and several cameras](https://github.com/dvoyni/cog/issues/869), [canvas: what a 2D material is](https://github.com/dvoyni/cog/issues/865), spelt in [canvas prototype](https://github.com/dvoyni/cog/issues/871))

- **The groups:**

  | Group | Holds |
  |---|---|
  | `@group(0)` | the camera's pass parameters, set once per camera pass |
  | `@group(1)` | the 2D material's parameters |
  | `@group(2)` | canvas's instance data, read at `instance_index`, and the atlases a batch samples, an atlas changing from batch to batch |

  A custom shader declares only `@group(1)`, and the struct of its material argument.
- **One include, `cog.canvas/canvas.wgsl`, declares every binding of groups 0 and 2,** with the functions over them: world to clip, snapping, a mesh's varyings with the region remap, the sampling helper and the output's encoding.
  - **The sampling helper answers the image premultiplied,** reading the atlas's texels as they are, since canvas packs an image premultiplied (see *From pixels to pages*). Premultiplying after sampling was built first, while each image drew from render's texture of its file, of straight alpha: linear filtering then mixed a cut-out edge's colour with the black of its transparent neighbours before premultiplying, fringing the edge dark. The quads canvas draws over a viewport read through a shader of their own, `cog.canvas/viewport.wgsl`: a camera's clear and what a multisampled camera resolved, premultiplied already and drawn as they are, and the packing of an image into its cell, which premultiplies it. canvas's own materials include it as a custom one does, so nothing of the camera is hard-coded where a custom shader cannot reach it. render interns layouts across shaders sharing an include, so every 2D material's pass parameters are one bind group, set once per camera pass.
- **The instance data**, `CanvasInstanceData`, is canvas's fixed part (its transform as `mat3x2<f32>`, its premultiplied tint, its region and its page, whether `canvas_sample` decodes its image from sRGB, and what its draw mode, slice insets and crop need: its mode, a sliced sprite's centre cell within its frame and within its square, and a tiled sprite's tiles across its square, 144 bytes in all), then the argument. Its storage binding is `canvas_instances`.
- **The include's instance data type names the shader's `Argument` struct,** since WGSL's declarations may come in any order. A material with no argument declares none, and canvas preprocesses a material's shader that has one with the define `CANVAS_ARGUMENT`, which the include's `#if` reads, since WGSL forbids an empty struct. A shader reading its argument through `canvas_argument` therefore compiles only with the define, and its binding declaration for tests is generated with render's `declarebindings -variantsonly -variant CANVAS_ARGUMENT`.
- **The pass parameters:**
  - `world_to_clip`, a `mat3x2<f32>` from the world to the viewport's clip space, the fit, zoom, rotation and pivot in it, and `clip_to_world`, its inverse, for an effect that needs a fragment's world position;
  - `pixel_size`, one target pixel in world units, for a hairline's width and distance fields' anti-aliasing at any zoom;
  - `viewport_origin` and `viewport_size`, in pixels, mapping a fragment's `@builtin(position)` into its viewport;
  - `snap`, the grid entries snap to, zero unless the camera is pixel-perfect;
  - `encode`, whether the output encodes sRGB.

  Nothing of the user's is in the pass.
- **Every vertex stage writes the same varyings,** sprites' and meshes' alike: the position, the coordinate in the atlas and over the image's region, the premultiplied tint, and the flat `instance`, its instance data's index, so a fragment-only material serves both.
- **A custom vertex stage that skips the snapping function draws its entries unsnapped,** which the include's docs say.

### Text: glyphs

([canvas: fonts and text, from glyph representation to layout](https://github.com/dvoyni/cog/issues/868), [canvas: what v1 offered that v2's design lacks](https://github.com/dvoyni/cog/issues/878); findings in [canvas research: glyphs as bitmaps, SDF, MSDF or MTSDF, and shaping in Go](https://github.com/dvoyni/cog/issues/862))

- **A glyph is a single-channel distance field in R8 by default.** The SDF material's profiles need the true distance, which bitmaps and plain MSDF lack. A single channel costs a quarter of MTSDF's texels, which CJK multiplies (3,500 hanzi at a 32 px em are about 24 MB as MTSDF), and needs no port of msdfgen.
- **A font may be a bitmap font instead:** its `BitmapEm` is a pixel size, its em in its own pixels, for pixel fonts, which a field would round. It draws no distance effects. A one-pixel outline on a pixel font would be a material sampling neighbouring texels, not built now. The sketch's `Bitmap` became `BitmapEm` as it was built, beside `FieldEm`, since a name says what it holds.
  - Its glyphs are rasterized anti-aliased at its pixel size by the same rasterizer a field starts from, over the whole texels their outlines span, and kept as coverage in the glyph table beside fields, keyed alike.
  - A run whose language a bitmap font measures is laid out at its size rounded to the nearest whole multiple of the pixel size, one at least, and `Metrics` rounds it alike, so each of the font's pixels is a whole number of world units. Rounding the em in the layout's input keeps measuring and drawing together, and sizes rounding alike share a layout.
  - Under a pixel-perfect camera each glyph's quad lands on the world-unit grid as any quad does, and its texels, whole multiples of a unit, on whole pixels, square. A font whose advances are whole pixels, as a pixel font's are, keeps every glyph of a run on one grid.
  - A bitmap glyph's instance data's `width`, a field's spread, is -1, which the include's `canvas_glyph_is_bitmap` reads, so the text material reads its coverage times the tint and draws no profile. A run's zero filter is nearest when a bitmap font measures its language; a field font's fallback glyph in such a run is read nearest too, as a batch has one filter.
- **The field's em and range are a font's,** `FieldEm` and `FieldRange`, in field texels, zero meaning `Config.GlyphFieldEm` and `Config.GlyphFieldRange`, whose zeros mean 48 and 16, Godot's defaults. Half the range is the field's spread, the most it reaches outside a glyph's edge and inside it. They allow outlines up to 8 field pixels and clean text down to about 6 px. A CJK font takes a larger em, such as 64, since thin strokes need two field texels across, as MapLibre and `gogpu/gg` double theirs.
- **The glyph atlas is R8Unorm, linear,** with a 1-texel transparent gutter, since a field's range already fades to zero at its cell's edge, and no mips. Bitmap glyphs share it, and the text material reads their coverage rather than a distance.
  - It is one 2D-array texture of pages of `Config.AtlasPageSize`, made at the first glyph drawn, each glyph's field a cell on no atlas grid, packed by the pages' shelf allocators. It grows as a sprite atlas does, doubling its pages up to `Config.AtlasLayerCeiling`.
  - At its ceiling, the glyph drawn least lately is evicted and the new glyph takes its cell, never one drawn this frame. Of glyphs last drawn in one frame, the one made first, at the lower index in the glyph table, goes first, so eviction can be tested exactly; images go in their paths' order instead, as glyphs have none. The order is made once a frame, at the first glyph that needs it, so a frame of many new glyphs sorts the atlas once. An evicted glyph's field stays in the glyph table, so its next draw packs it again without making it.
  - A glyph whose cell no page holds, or one the atlas at its ceiling has no room for with nothing to evict, draws nothing, reported once as `ReportKindAtlasFull`, and is tried once in each later frame drawing it; the atlas grows only for a cell a page holds.
  - Each field packed is put into its cell, and copied by the lowest order's render command list from one temporary buffer with the atlas's other puts, after its growth's copy, as an image's cell is filled, so it lands in the texture the atlas has then. `Inventory.WriteTexture` was tried first: its writes land before every render command list, so a field on a page a growth was still to copy had to be written into the texture copied from, and one written into a texture grown into was lost when a later frame's growth merged past it. The whole cell is copied, its gutter transparent black, so a cell freed and packed again keeps nothing of the glyph before it.
  - A glyph's field lives in the `FontLibrary` resource's glyph table, each at an index its laid-out glyphs name, made under the read lock and guarded by a lock of its own; where it is packed is the drawing job's, at the same index.
- **Glyphs are made at run time, at their first use,** in the job recording the text, ready that frame as an image is.
  - The outline is rasterized anti-aliased at the field's em with x/image's vector rasterizer, then the distance transform behind `DistanceField` runs over the coverage, as TinySDF does. canvas has one distance generator.
  - The field reaches half the range rounded up past the outline's bounds on every side. Its bounds, about the pen on the baseline, are kept in em, so a run of any size scales them by its own em.
  - `DrawText` lays the run out with the pooled shaper, whose face of the font makes the fields of the glyphs the table lacks, outside its lock, so jobs make theirs together; a glyph two jobs made at once is kept once.
  - A glyph of no outline, such as a space's, has no field, and is left out of a layout made for drawing.
  - By x/image's measured 3.9 µs a Han glyph at 32 px and an estimated tens of microseconds for the transform, 200 new hanzi cost a few milliseconds, with no worker thread. The benchmarks measure it.
  - `FontLibrary.Preload(set, text)` makes the glyphs of known strings ahead of time, behind a loading screen. It shapes the string on one line in the set's fonts for the current language, at any size, since a field serves every size, and makes the fields its glyphs lack; it caches no layout, since it knows no run's size or wrapping. Nothing is baked at build time.
  - Glyphs are cached and evicted by last use as images are, and leave the cache with their set.
- **Small text stays on distance fields.** v1 hinted glyphs at their size on screen, and distance fields lose hinting, so stems can read soft below about 14 px on a 1× display. Whether they do needs eyes: the first build's pixel tests include a 12 px label for the owner to judge. Building hinted bitmaps beside fields now was weighed: two glyph paths and caches per frame, and a label that changes look as it zooms across the threshold.
  - **The first build's 12 px label read badly,** read at one point a pixel: a field of 48 texels to the em drawn at 12 px spans 4 texels a pixel, and a stroke about a pixel thin, such as an `e`'s bar or an `m`'s middle stem, vanished. Its edge was anti-aliased over the distance's own change across the pixel, which cancels across a thin stroke, two rows either side of it reading the same distance, so the edge turned hard and missed it.
  - **So the text material draws small text as a bitmap renderer would.** A glyph whose field spans more than 2 texels a pixel is small text:
    - its fill is read at four points of each pixel, on a rotated grid, and averaged;
    - every edge is anti-aliased over the field's texels a pixel spans, from the field coordinate's change across the pixel, which never cancels;
    - an unturned glyph's quad moves so its pen lands on a whole pixel, as a grid-fitted bitmap glyph's does, so each glyph of a kind draws alike and a whole number of pixels from its neighbours. The pen rides in the glyph's instance data's `tiles`, which only a tiled sprite otherwise uses, read through the include's `canvas_glyph_pen`. Snapping the quad was tried first: glyphs of different widths, whose fields begin different distances from their pens, rounded apart.
  - **The owner compared it at 12 px** with canvas drawing throwaway bitmap glyphs, rasterized at their size, and with x/image's plain and grid-fitted bitmaps: the bitmaps read best, a grid-fitted one best of all, and the fixed field close behind. Distance fields stay for every size; bitmap glyphs for small text are kept in [Improvement plans, by plugin](https://github.com/dvoyni/cog/issues/872), with that comparison. Go has no TrueType bytecode interpreter, so "hinted" there means grid-fitted.

### Text: shaping, font sets and languages

([canvas: fonts and text, from glyph representation to layout](https://github.com/dvoyni/cog/issues/868), spelt in [canvas prototype](https://github.com/dvoyni/cog/issues/871), with `Metrics` from [canvas: what v1 offered that v2's design lacks](https://github.com/dvoyni/cog/issues/878))

- **Shaping is `go-text/typesetting`'s,** pinned in cog's `go.mod`: HarfBuzz shaping, UAX #9 bidi, and UAX #14 and #29 boundaries. It is the only full pure-Go shaper, used by Gio, Fyne and Ebitengine.
  - No go-text type is in canvas's API or the font package's, and only the font package imports go-text, so a breaking minor version touches its internals only.
  - The font package skips `fontscan`'s system scan, since fonts come from the FileSystem alone, and implements `shaping.Fontmap` over its sets.
  - v1 laid text out rune by rune with x/image, kerning only.
- **Text names a font set and a size, never a font.** A `font.SetDescriptor{Label, Default, Languages}` has a default `font.Font` and `font.LanguageFonts{Languages, Fonts}` entries, so one font may serve several languages.
  - A `font.Font{Path, BitmapEm, FieldEm, FieldRange, Index, Variations}` carries its options: bitmap or field, the field's em and range, a collection's `Index`, and a variable font's `Variations`.
  - Fallbacks belong to a set, so a title set falls back to a bold CJK font and a body set to a regular one.
- **Language tags match exactly.** A game shipping both Chinese scripts lists `zh-Hans` and `zh-Hant`.
- **A character is drawn by the language's fonts that have it, then by the default font, then by the first other font of the set that has it, then as the default font's missing-glyph box,** reported once per set as `ReportKindCharacterMissing`. This is how games localise: switching the language switches the typeface. ([#1121](https://github.com/dvoyni/cog/issues/1121))
  - The other fonts are tried in the set's order, `font.Set.Fonts`': each `LanguageFonts` entry's fonts as its descriptor lists them, a font named again tried where it first appears. A name typed by a player in another script, or a language's native name in a Latin language picker, draws untagged; v1's `FallbackFonts` chain found a glyph in any configured font too.
  - It costs a lookup in each font's character map, the first time a set is asked a character in a language, and nothing after, since the font found is cached. A character no font has costs a lookup in every font once.
  - A character found this way is shaped in the run's language by a font chosen for another, so a Han character takes the forms of the first CJK font the set lists, not its own language's: text that must draw in a language's forms names it, as a run's or a span's `Language`. Its segment is shaped apart from its neighbours, as a language font's is from the default font's.
  - The font package's shaper splits each paragraph into runs of one font through go-text's `shaping.Fontmap`, which it implements over the run's set and language, and each glyph laid out keeps the font that drew it, which its field is made of and keyed by.
  - A layout's `MissingRunes` are the runes no font of the set has, as the shaper found while choosing each rune's font, objects and the runes go-text gives the font beside them, such as a tab or a space, never among them. canvas reports the first, until the set has reported one.
- **The language also goes to the shaper,** so a Pan-CJK font picks its regional forms by OpenType's `locl`.
- **The current language is the `FontLibrary` resource's,** starting from `Config.Language` and changed by `SetLanguage` on its writing side. A run's optional `Language` overrides it, for a name in another language, as a span's overrides the run's for a part of it (see *Text: spans, icons and markup*).
- **The font that draws a character is cached per set, language and character,** so a change of language clears nothing. v1 cached it without the language, and a change needed `ClearGlyphsCmd`. The cache is the `font.Set`'s, safe for concurrent use, and it leaves with its set.
- **A set is made on purpose,** never loaded by drawing. Making it loads every font file it names, in the task that makes it, at a start or a loading screen. It lives until it is destroyed, and its glyphs then leave the cache.
  - A set is a plain, pointer-free `FontSet` handle, which an ECS component holds.
  - The zero `FontSet` is the default set, made from `Config.DefaultFontSet`, whose zero is JetBrains Mono alone, embedded in the font package as v1's default font was, and mounted at `cog.canvas/jetbrainsmono.ttf` beside its licence. Until canvas starts, no mount is bound, so the default set is JetBrains Mono, parsed from the embedded file once for the process and shared by every kernel's sets, since a parsed go-text font is read-only; canvas's `Start` publishes a private event whose handler makes the set of `Config.DefaultFontSet` in a task under FontLibrary's write lock and platform's FS read, so a task reading FontLibrary that is ready after it waits for it.
  - A font of an empty `Path` is the built-in JetBrains Mono, so a set's zero `Default` is too, and a variation of it sets JetBrains Mono's weight.
  - A font's measures are read as it loads, under the write lock, through a face kept no longer, since a go-text face caches as it is read and is not safe for concurrent use; a loaded font keeps its parsed font and its variations' coordinates. Each layout takes a `font.Shaper`, holding go-text's shaper, segmenters, line wrapper and a face of each font it shaped, from a pool the `FontLibrary` resource keeps with canvas's scratch, since layouts are made under its read lock. go-text's shaper keeps its state of a font by its parsed font, so each loaded font has a parsed font of its own, the built-in font's copied, sharing its read-only tables.
  - go-text keeps a font's file in memory, so four CJK fonts in one set hold about 60 MB; a Pan-CJK font serving them all is one file.
- **The `FontLibrary` resource** holds the font sets, the current language, the icons and the registered colours.
  - **Its reading side** is an interface of reads alone: `Language()`, `Layout(text)`, `Preload(set, text)` and `Metrics(set, size, language)`.
  - **Its writing side,** `WriteFontLibrary`, is answered only from a write handle, `ElevateFontLibrary(kernel.Write[FontLibrary], kernel.Read[platform.FS]) WriteFontLibrary`, as `platform.ElevateFileAccess` answers `WriteFS`, so a task holding the read lock cannot make a set. It holds `MakeFontSet(descriptor)`, `DestroyFontSet(set)`, `SetLanguage(tag)`, `RegisterIcon(name, icon)` and `RegisterColor(name, color)`, and it is no resource. Making a set reads platform's FS, so `ElevateFontLibrary` takes FS's read handle as well.
  - **One replace path** ([canvas: whether a font set is replaced through one path that retires what it replaces](https://github.com/dvoyni/cog/issues/930)): the writer's private `replace(set, slot)` names the slot, swaps it in at the set's index and retires the slot it replaces. `MakeFontSet` replaces at a free index, `DestroyFontSet` replaces with an empty slot under the next generation and frees the index, a reload replaces each changed set under its own handle, and the default set is made of `Config.DefaultFontSet` under the zero handle, all through writers one constructor builds. A slot holds its handle, its `*font.Set` and its fonts' file stamps.
  - **Retiring a slot** lets go of what its fonts made. The glyph table forgets their glyphs, so a glyph of theirs laid out again is made anew, and queues their fields. The drawing job, once it has drawn its frame, empties the fields queued, frees their cells in the glyph atlas and forgets them as drawn, as it gives back the 2D materials released, so a glyph made after lands in their room. A glyph is let go only once its frame is drawn, since an entry recorded before a replace, in the frame it ran in, still draws it; the drawing job holds `FontLibrary`'s read lock, so no replace runs while it draws. Without freeing, the glyph atlas would double its pages up to its ceiling before eviction began. The spec drained the queue as the next frame began, behind a second queue; draining it after drawing needs one.
  - **A glyph's index is never reused,** about 140 bytes per glyph ever made, its emptied field and its forgotten drawn glyph, since a reused one could draw an old glyph's texels.
  - **The pool of shapers is made anew** as a slot with fonts is retired, since its shapers hold faces of the fonts and a pool cannot be walked; every shaper is taken and given back within one read, so all are in the pool under the write lock. The spec counted retirements for each shaper to clear its faces as it was next taken; a fresh pool lets them go without a count every taker must check. The retired slot's layouts are found no more, go idle and are pruned, and nothing then holds its fonts, so a destroyed or reloaded set's memory comes back. How text draws does not change.
- **Failures:**
  - A font file that fails when its set is made is reported once for its path as `ReportKindFontNotLoaded`, and the set is made without it: a file that fails to read or parse, or a collection with no font at the `Index`. A failed default font is replaced by the embedded JetBrains Mono, and a language whose fonts all failed is drawn by the default font.
  - A destroyed or never-made set is drawn and measured with the default set and reported once for the set as `ReportKindFontSetNotHeld`, since an ECS component may outlive its set. Destroying it, or the default set, which is never destroyed, is reported the same way, as releasing the default material is.
  - v1 drew nothing for a failed font and measured it zero.
- **Font files:** TTF and OTF; collections (`.ttc`, `.otc`) by a font's `Index`, zero meaning the first face; variable fonts through its `Variations`, a small fixed array of `font.Variation{Axis, Value}` so the value stays comparable, zero meaning the default instance. `font.AxisTagFromName("wght")` answers a `font.AxisTag`, an axis's four bytes; a name of other than four bytes answers the zero tag. It has no logger to report through, so a `font.Variation` of the zero axis and a non-zero value is reported once for its font's path when its set is made, as `ReportKindVariationIgnored`, and ignored; a zero `Variation` is an unused one. The sketch's `canvas.Tag` and `Variation.Tag` became `AxisTag` and `Variation.Axis` as they were built: a constructor of one value from another kind is `<Type>From<Source>`, and a language's tag already uses the word.
- **Colour glyphs** (emoji) are not drawn as colour: a colour glyph draws its plain outline if its font has one, and otherwise falls to the default font.
- **Font metrics:** `FontLibrary.Metrics(set, size, language)` answers `font.Metrics{Ascent, Descent, LineGap, LineHeight, XHeight, CapHeight}` in world units, as v1's `FontMetrics` did; the type was canvas's `FontMetrics` until it moved into the font package, where its package names the font. It reads the font serving that language in the set, an empty language meaning the current one.

### The font package

`plugins/canvas/font` is a public subpackage of canvas's module, as `atlas` is: it loads a set's fonts, and none of go-text reaches its interface.

- **The descriptors are its own, with no alias in canvas:** `Font`, `Variation`, `AxisTag` with `AxisTagFromName`, `SetDescriptor`, `LanguageFonts` and `Metrics`. Users write `font.SetDescriptor{Default: font.Font{Path: ...}}`, and canvas's `FontSet` handle stays canvas's, told apart from `font.Set` by package.
- **`Load(files, descriptor) (*Set, []LoadError)`** loads every font a descriptor names, each once: a font serving several languages, or named again, is one `*Loaded`, which the glyph table keys its glyphs by. `Set` answers its `Descriptor`, its `Default` font, the `LanguageFont` measuring a language, the `CharacterFont` drawing a character, false when no font of it has the character, and its `Fonts`, each once. A `Loaded` answers the `Font` it was loaded of, the `DrawnEm` a size is laid out at, and its `Metrics` at a size.
- **A `LoadError{Font, Err}`** is a font that did not load, or one whose variation names no axis, `ErrVariationIgnored`. The spec's `FontError` became `LoadError` as it was built: a type's name does not repeat its package's, and says what it is on its own.
- **`CharacterFont` is safe for concurrent use,** keeping its cache under its own lock, since jobs lay text out together under `FontLibrary`'s read lock.
- **JetBrains Mono is embedded in the package,** which `BuiltInFiles` answers with its licence, so canvas's mount of `cog.canvas/jetbrainsmono.ttf` reads that copy.
- **A `Shaper` lays runs out and fills glyphs' outlines,** and is not safe for concurrent use, since a go-text face caches as it is read: each job laying text out takes one of canvas's pool.
  - `LayOut(Input{Set, Runes, Objects, Language, Em, WrapWidth, LineHeight, Tracking, Align})` answers a `Layout{Size, Baseline, LineWidths, NarrowestWidth, ClusterPositions, Glyphs, MissingRunes}`, each `Glyph{Font, ID, Rune, Pen}` naming the font that draws it, its `GlyphID` there, and the index of the first rune of the cluster it was shaped of. Graphemes, line breaks, each paragraph's direction, runs of one font, shaping, tracking, wrapping, placing and aligning are the package's.
  - **An icon crosses as an `Object{Rune, Width, Raise}`,** a rune laid out as a box of its width in world units, raised by its raise, which a line breaks around as around a letter; it is a glyph of a nil `Font`. canvas sizes an icon from the cap height of the font measuring the run's language before laying out, and an object of no width, an icon of a name none is registered under, is the default font's missing glyph.
  - `Rasterize(font, id, em, padding)` answers a glyph's `Coverage{Bounds, Width, Height, Texels}`, filled at the font's variations, which canvas makes a field of through its distance transform, or keeps as a bitmap font's glyph.
  - `ClearFaces` lets go of the shaper's faces, so a retired set's parsed fonts can go.
  - **A `Layout` holds a `Cluster{Rune, Line, Bounds, IsWordStart, IsWordEnd, IsWrappedWithoutSpace, IsLineRightToLeft}` beside each of its `ClusterPositions`:** the index of its first rune, which canvas finds its byte by, its line, the rectangle it covers there, whether a word starts with it or ends where it starts, whether the next line starts right after it with no space between, and whether its line's paragraph reads right to left. The wrap is read from the runes where the line wraps, not from which glyph go-text trimmed, since in mixed text the space a line wraps at may be drawn within the line. A grapheme drawn in two fonts is two glyph clusters, and its bounds cover both.
  - `canvas.TextAlign` is converted to `font.Align` at the call, as `canvas.Wrap` is to `atlas.Wrap`.
  - **A rune may have a language of its own,** given in `Input.RuneLanguages`, one a rune of `Runes` or none (see *Text: spans, icons and markup*).
- **What stays canvas's:**
  - the reports, each of `Load`'s and `CharacterFont`'s answers reported once per path or per set;
  - the file stamps, taken over a descriptor's paths before `Load`, since the package reads none;
  - the language, the icons, the colours and the markup, the pool of shapers and its scratch, the glyph table and its fields, and the layout cache;
  - `TextLayout`, which holds a `font.Layout` with its spans' icons, its em and its font filter, each glyph kept with the span its `Rune` leads back to.

### Text: runs and layouts

([canvas: fonts and text, from glyph representation to layout](https://github.com/dvoyni/cog/issues/868), spelt in [canvas prototype](https://github.com/dvoyni/cog/issues/871))

- **A run of text is one entry** with the sprite's sort key, its glyphs drawn in order: `Text{String, Markup, Spans, Font, Size, Language, Transform, Pivot, Tint, Material, Clip, Filter, WrapWidth, Align, LineHeight, Tracking, Layer, Order}`, recorded with `DrawText` and `DrawTextWith`.
  - **`Size`** is its em in world units, zero meaning `Config.TextSize`.
  - **`Transform`** is an `m.Mat2x3`, so text rotates and scales. v1's had only a position, its y at the top of the first line.
  - **`Pivot`** is a `Pivot` of the layout's box, zero meaning the centre, its `Texels` in em. The box is the wrap width, or the widest line without wrapping, by the lines' height. A label over a unit takes `PivotBottom`, a UI `PivotTopLeft`.
  - **`Tint`** is the fill's colour, zero meaning white. A zero `Material` means `TextMaterial`.
  - **`Filter`:** a run's zero filter is its font's, linear for a distance field and nearest for a bitmap font, never `Config.DefaultFilter`, since nearest filtering breaks a field. The prototype's pixel-perfect run first sampled every label's field with nearest filtering.
- **An outline is one entry.** The text material's argument holds one profile (outline, halo, glow or drop shadow), drawn under the fill in the same fragment, as TextMesh Pro draws its face, outline and underlay, and as Godot's `Label` draws a line's outlines within its own slot. All labels batch, and each outline sits under its own fill. A zero profile draws none, and a second effect is a second entry.
  - The fill is the tint where the field lies inside the edge, and the band the profile's colour faded by the tint's alpha alone, so a white outline stays white around red text, and a fading label fades its outline too. The fill is drawn over the band, premultiplied.
  - A profile's distances are in the font's field texels, so half the font's field range bounds an outline's reach. A band reaching past a glyph's quad, such as a drop shadow's offset beyond the spread, is cut off there, as a sprite's is.
  - The SDF and text materials share the include's `canvas_ramp`, `canvas_band_coverage` and `canvas_find_unit_offset`.
- **A run's glyphs are instances of the one entry,** each a quad over its field's bounds, scaled by the run's em about its pen, mapped by the run's transform after its pivot. Its bounds, for culling, are its glyphs' quads' bounding box in the world.
- **`TextLayout` is public:** text shaped, wrapped and measured, answered by `FontLibrary.Layout(text)` from the reading side with no frame. It answers `Size()`, `LineCount()`, `Baseline()` (its first line's, from the box's top), `LineWidth(line)` and `ClusterPosition(cluster)`, for a UI's carets, selections and baseline alignment. Measuring and drawing read the same layout, so they never disagree, as v1's drifted.
  - Its measures are in world units from the box's top left, y down. A line's width leaves every trailing space out.
  - **A run wrapped at the width it measures without wrapping keeps its lines** ([canvas: text wrapped at its own measured width can break onto two lines](https://github.com/dvoyni/cog/issues/991)), so a box sized to its text holds it. The wrap width, divided into shaping units and truncated, could fall a unit short, so it is rounded to the widest advance that measures no wider. A wrapped run wrapped again at its widest line may still break differently.
  - **Lines are broken by the shaper's own measure** ([canvas: lines broken by canvas's own measure](https://github.com/dvoyni/cog/issues/1080)): a line goes on a piece at a time, from one of Unicode's line breaks to the next, while it measures no wider than the wrap width, as its width is measured, its trailing spaces left out and its letters spaced between them alone, and a piece too wide for a line of its own is broken between grapheme clusters, so a word that fits its line is never split. The paragraph's shaped runs are cut to each line's glyphs and ordered as go-text's line wrapper orders them, each stretch reading against the paragraph reversed. go-text's wrapper, which broke them before, counted against the width every trailing space but the last, or all of them in text of the opposite direction, so `aa bb   cc` broke before `bb` at the width of `aa bb`, and where a word was too long for its line it split the spaces before it off as a line of their own.
  - **`NarrowestWidth()` is how narrow a run can be** ([canvas: a text's narrowest width, and layouts that outlive undrawn frames](https://github.com/dvoyni/cog/issues/1001)): the width of its widest piece from one of Unicode's line breaks to the next, a word or an icon with what no break parts from it, as laid out alone, its trailing spaces left out and its letters spaced between them alone. The shaper finds it as it shapes, `font.Layout.NarrowestWidth`, and it is the same at every wrap width. A run of no piece answers zero, which as a `WrapWidth` wraps nothing.
  - **A run wrapped at its narrowest width or wider is broken between its pieces alone** (same ticket), since none of them is too wide for a line of its own.
  - `ClusterPosition(cluster)` is where the grapheme cluster of that index in the run's text starts, on its line's baseline: its left edge in left-to-right text and its right edge in right-to-left text. One past the last answers where the text ends, and a hard break's cluster, a newline's, a carriage return and newline's or a line separator's, is where its line ends. A ligature's width is shared evenly by the clusters it draws, as browsers place a caret inside one.
  - A run is shaped at an em of 1,024 go-text units and scaled to its own, since go-text measures in 26.6 fixed point, which an em of a few world units would round coarsely.
  - A run's lines are measured by the font measuring its language, the language's first font in its set or else its default font, as `Metrics` reads, whichever fonts draw its characters, so a fallback glyph never changes a line's height.
  - **A text field is served by the layout alone** ([canvas: what a text field asks of a text layout](https://github.com/dvoyni/cog/issues/1004)), none of it allocating in a steady frame. Each cluster is a place a caret stands, so each query of a cluster takes `ClusterCount()` too, the text's end.
    - `ClusterCount()`, and `ClusterStart(cluster)`, where a cluster begins in bytes of the run's text. The text of a run of spans, markup's among them, is its spans' texts end to end, each icon U+FFFC.
    - `ClusterAt(point)` and `ClusterLine(cluster)`. `ClusterAt` answers where a press puts the caret, not the cluster the point is inside, so the field need not know which way a cluster reads: of the line the point is on, clamped to the box's lines, the cluster whose position is nearest across. A line wrapped within a word or between ideographs has no space at its end to stand before, so past it answers the next line's first cluster, and a drag there takes the line's last.
    - **Past a line's end `ClusterAt` answers the line's last place** ([canvas: a press past a line's end in mixed text, and two word rules](https://github.com/dvoyni/cog/issues/1055)), the end being at the right of a left-to-right paragraph's line and at the left of a right-to-left one's. Where a line ends in text of the opposite direction, that text's first cluster starts where the line ends, so the place nearest alone would never answer the end. Within the line, places and edges that meet are told from places apart by a tolerance of 1/256 em, since they are worked out apart and differ by rounding.
    - `ClusterUnder(point)` answers the cluster the point is inside, whichever half of it, or of its line the nearest that covers something ([#1055](https://github.com/dvoyni/cog/issues/1055)): what a double press selects by, since the caret's place in an ideograph's right half is the next word's. Stepping back from the caret's place does not find it where directions mix.
    - `IsWordStart(cluster)` and `IsWordEnd(cluster)`, a word running from a start up to, not including, an end. A word is one of UAX #29's starting with a letter or a number, or with a connector, such as an underscore, that a letter or a number follows, so `_foo` and `__init__` are each one ([#1055](https://github.com/dvoyni/cog/issues/1055)). go-text's `WordIterator` skips a word starting where the one before it ends, as an ideograph after an ideograph does, and one starting with a connector, so the shaper searches for them what lies between its words.
      - **A narrow no-break space is of a word only within it** ([canvas: a word after a narrow no-break space is no word](https://github.com/dvoyni/cog/issues/1059)). UAX #29 takes it for a connector, which would put it in the words beside it, so French quotes would select their spaces with the word. Within a word it stays, so a number's thousands and a Mongolian suffix are one word with what they follow, and so are two words it joins, as in `10 kg`.
    - **`FontLibrary.AppendClusterStarts(text, starts)` finds where a text's clusters start without laying it out** ([canvas: finding a text's characters without laying it out, so a masked field logs none](https://github.com/dvoyni/cog/issues/1077)), appending to the caller's slice the bytes `ClusterStart` answers of a run whose `String` is the text. A password field steps through and counts the characters it hides by them, and a layout of its text would report each character no font draws, so the field's hidden text would reach the log. The font package's shaper finds a layout's clusters by the same call, `Shaper.AppendClusterStarts`, so the two never disagree, and it asks no font and reports nothing. It allocates nothing but to grow the slice, once a pooled shaper's scratch is as long as the text.
    - `SelectionRects(from, to, rects)`, appending to the caller's slice the rectangles covering the clusters from `from` up to `to`, one for each stretch of a line, line by line and left to right, so mixed text may take several on a line. A hard break covers nothing. It panics unless `0 <= from <= to <= ClusterCount()`, a programming error its caller can check. Where directions mix it may append more stretches than it answers and join those that meet, so it may grow a slice that has room for its answer.
  - **The spaces a line ends in take their advances past the line's width** ([#1004](https://github.com/dvoyni/cog/issues/1004), [canvas: a line's width can count trailing spaces and half a letter spacing](https://github.com/dvoyni/cog/issues/1042)). go-text's wrapper took the last of them out of the line, which put the end of text ending in a space before the space, so a caret did not move as it was typed, and left the others in the line's width. The shaper places them after the line's last letter in the paragraph's direction, as UAX #9's rule L1 has it, also where they read with text of the opposite direction. The line's width and alignment leave them out, and they hang past them. A space is a glyph of no ink, as go-text takes it, so a no-break space ending a line is one too.
  - **A line says which way it reads** ([ui: editing a field by keyboard](https://github.com/dvoyni/cog/issues/1033)): `IsLineRightToLeft(line)` answers whether the line's paragraph reads right to left, so a field can mirror its arrows there, and place its text as a label's whose paragraph does.
- **`DrawText` lays text out through a cache** keyed by its inputs, so a label drawn every frame is shaped once. A layout unused for `Config.LayoutIdleFrames` frames is freed. Registering an icon again lays out again the cached layouts holding it. v1 cached no layout, and its UI measured each label three times a tick.
  - The key is what the shaper reads, and the shaper reads nothing else, so a field added to a run cannot change its layout without the key: its `String`, or its `Spans`' texts, languages and icons' names, each icon's with the serial it was registered under, encoded into a scratch buffer the lookup reads and copied only when the layout is cached, their tints left out, the set it is laid out in, the default set when canvas does not hold its own, its em, `Config.TextSize` when its `Size` is zero, its `WrapWidth`, `Align`, `LineHeight` and `Tracking`, and its language, its own or the current one. A change of language lays out anew in the language's fonts, and a set destroyed in the default set, and the layouts before go idle; no writer clears the cache. `RegisterIcon` gives each icon a serial of its own, zero meaning a name none is registered under, so a name registered again is another icon to the key, and its runs lay out anew. A set made anew, the default set as canvas starts among them, is another set to the key, so its runs lay out anew. Its transform, pivot, tint, material, clip, filter and sort key are the entry's, not the layout's.
  - `FontLibrary.Layout` answers from the same cache, so a label measured and then drawn is shaped once, and a layout used by either is kept.
  - **The default of `Config.LayoutIdleFrames` is 120,** raised from 2 ([canvas: what ui needs of it](https://github.com/dvoyni/cog/issues/992)). ui measures on the update beat and draws on the render beat, so a layout measured and not drawn has to outlive the frames between two updates. Freeing by time as well was weighed: sturdier, for one more setting.
  - **The font library takes its shapers from its pool and gives them back itself** ([canvas: whether text layout keeps its shaper pool and scratch behind its interface](https://github.com/dvoyni/cog/issues/931)): `Layout`, `Preload` and `DrawText` each make one call into it, and none names a shaper. A layout acquires one the first time it reads markup, encodes spans or shapes, so a plain string found in the cache takes none, and gives it back once its caller's callback, `DrawText`'s copying the run's spans, has returned.
  - The layout keeps every glyph shaped; the glyphs a run draws, each assigned its field and without those of no field, are found the first time the layout is drawn and kept beside it, so measuring makes no field.
  - It lives on the `FontLibrary` resource, looked up under its read lock and guarded by a lock of its own, a lookup taking it for read, so jobs look layouts up together. A layout missing is shaped outside the lock, and one two jobs shaped at once is kept once, as a glyph is.
  - Each layout is stamped with the frame it was last used in, the first use in a frame alone writing it, and the drawing job frees, once it has drawn, those unused for the idle frames, counted as render's pools count theirs: at the default 120, one drawn in frame 0 alone is freed at the end of frame 120.
  - **The layouts are filed by the frame they would be freed in** ([canvas: freeing idle text layouts walks every one of them each frame](https://github.com/dvoyni/cog/issues/1043)), in a ring of buckets linked through the layouts themselves, so filing allocates nothing. The end of a frame looks at its own bucket alone, freeing the layouts still unused and filing the rest again by their last use, so it costs what expires, not what is held: a label changing every frame holds 121 layouts at the default. Their memory, and the garbage collector's marking of them, are not helped by it. The ring has 1,024 buckets, and a layout kept for more frames is looked at once a lap of it.
  - A run's layout is a value sharing the cache's slices, so a steady frame of cached text allocates nothing.
- **An ECS component holds the text** and its system calls `DrawText`, since a `TextLayout` is not pointer-free.
- **Breaks** fall on UAX #14 boundaries, so CJK breaks between ideographs and closing punctuation never starts a line. A word too long for its line breaks between grapheme clusters, and `\n` is a hard break, as are `\r\n`, one grapheme cluster, the line and paragraph separators and UAX #14's other mandatory breaks. `WrapWidth` zero means no wrapping.
- **A paragraph's direction** is its first strong character's, by UAX #9, each paragraph between hard breaks its own, so a paragraph in Arabic starts at the right even after one in English.
- **`TextAlign`** is `TextAlignStart`, `TextAlignCenter` or `TextAlignEnd`, so a right-to-left paragraph aligns from its right.
- **Line height** is the font's ascent, descent and line gap times `LineHeight`, zero meaning 1, the leading it adds or takes split above and below each line, as CSS splits it. **`Tracking`** is letter spacing in em, zero meaning none, half of it on each side of a letter and none at a line's ends, so a line broken inside a paragraph is as wide as its words alone ([#1042](https://github.com/dvoyni/cog/issues/1042)). The shaper spaces the letters itself as it places a line, since go-text's `AddSpacing` leaves half a spacing at the end of a broken line.

### Text: spans, icons and markup

([canvas: fonts and text, from glyph representation to layout](https://github.com/dvoyni/cog/issues/868))

- **A `Span{Text, Tint, Icon, Language}` carries a tint of its own,** zero meaning the run's, **or an icon,** its `Text` then unread. A run's `Spans`, when given, are the run instead of its `String`. They are shaped and wrapped together, so a coloured word wraps with its paragraph, and a run's clusters are those of its spans' texts end to end, an icon a character of its own, which a combining mark after it joins.
  - `DrawText` copies a run's spans into its command list, and the frame's merge into its own, so a caller may build them in a buffer it reuses for each label.
  - **A span may have a `Language` of its own,** which markup sets with `\l:ja{text}` ([canvas: what ui needs of it](https://github.com/dvoyni/cog/issues/992)), zero meaning the run's. It is part of the layout cache's key.
    - It picks the fonts drawing the span's text, as the run's picks the rest's, and goes to the shaper with it. The run's language alone still measures the lines, sizes the icons, rounds the size to a bitmap font's pixels and picks the filter, so a span never changes a line's height and never splits a batch. A language no font of the set serves is drawn by the default font, as a run's is, and is no mistake.
    - The font package takes it a rune at a time, as `Input.RuneLanguages`. go-text's segmenter takes one language for a paragraph and splits by none, so bidi and scripts are still found over the whole paragraph, each rune's font is found in its own language, and each run go-text splits off is shaped in pieces of one language, a language not written in a piece's script shaped as go-text shapes a whole run in it. Segmenting each language's text on its own was weighed: bidi would then order a mixed line wrongly.
    - Text of two languages is shaped apart, so no kern or ligature forms between them.
- **An icon is registered under a name** on the writing side: `RegisterIcon(name, IconDescriptor{Image, Frame, Scale, Offset, Tinted})`.
  - Registering reads its image's frame's size then, from its file's header through platform's FS, so a layout knows its width before any draw; its image is packed into the sRGB sprite atlas at its first draw, as a sprite's is, ready that frame. Packing it as it is registered was weighed: the writing side reaches no atlas, which is the drawing job's.
  - `Scale` multiplies the cap height, zero meaning 1; `Offset` raises its bottom above the baseline, in em, a negative one lowering it; `Tinted` takes the span's tint, where it otherwise takes only the run's alpha, as v1's did; `Frame` picks a sheet's cell, so a game's button prompts are one image.
  - An icon is the cap height of the font measuring the run's language times `Scale` tall, its width by its frame's aspect ratio, its bottom on the baseline moved by `Offset`.
  - It is shaped as the object replacement character, U+FFFC, which the shaper gives the icon's width as its advance, and the line breaking reads a letter in its place, so a line breaks around an icon as around a letter: never inside it, nor between it and a letter beside it, where Unicode's line breaking breaks around U+FFFC.
  - Registering a name again replaces its image everywhere, so prompts switch with the controller with no string edited: the layout cache's key holds the serial it was registered under, so the layouts holding the name lay out anew and those before go idle. Forgetting the cached layouts naming it was built first, and made the cache read the spans' encoding.
  - An unregistered name draws the default font's missing-glyph box, as a character no font has draws it, reported once per name as `ReportKindIconNotRegistered`; registering it forgets that report.
  - An icon whose image the text material cannot draw is refused as it is registered, reported once per name as `ReportKindIconRefused`, and its name left unregistered: an image of a render texture or of linear colour, which the sRGB sprite atlas does not hold, or one whose file's header cannot be read or whose frame does not lie within its file. An icon drawn from a texture of its own, too large for a page or packed as the atlas at its ceiling had nothing to evict, draws nothing.
  - The text material binds the sRGB sprite atlas, the include's `canvas_sprite_atlas`, beside the glyph atlas, each quad's instance data naming which it samples, an icon's width zero where a glyph's is its field's spread (`canvas_glyph_is_icon`), so a run with icons is still one batch. Only a batch's draws bind it, since the pack material draws into it. Distance effects skip icons; an icon with an outline is a sprite entry of its own.
- **Markup is read only for a run whose `Markup` is set,** so text a player typed draws as written. ECS components and translation tables hold strings, not spans.
  - `\i:name` is an icon. A name is letters, digits, `_`, `-` and `/`, so "Press \i:a." keeps its full stop.
  - `\i{name}` is an icon whose name ends at its brace, so a letter may follow it: Japanese, Korean and Chinese put no space after an icon, and `\i:food×3` or `\i:silvers` would read the letters into the name. A brace rather than a terminator such as `\i:food;` was chosen, since `\i{` did not parse before, so no string written for the bare form changes meaning.
  - `\c:colour{text}` is a tinted span. Its colour is `#rgb`, `#rrggbb`, `#rrggbbaa`, or a name given to `RegisterColor`, so a translator writes `\c:keyword{fire}` and a theme changes it in one place. Spans nest, and icons sit in them.
  - `\l:tag{text}` is a span in the language of that tag, written as an icon's name is. Spans of colours and of languages nest in each other, the inner one's winning over the outer's.
  - `\\` is a backslash. Braces are counted within a span, so balanced ones pass, and `\}` is a lone closing brace within one, `\{` a lone opening one, which a span could not hold otherwise. Outside a span a brace is text.
  - Markup is read each time its run is drawn or laid out, into spans of its string's own substrings in the shaper's scratch, which `DrawText` copies as it copies a run's spans, so a steady label of markup allocates nothing, and a run takes the colour registered as it is drawn: a theme registering a name again recolours it with no layout made anew, since tints are no part of the layout's key.
  - Markup that does not parse draws as written and is reported once per string, as `ReportKindMarkupMalformed`, saying at which byte and why: a backslash before anything but `\`, `{`, `}`, `i:`, `i{`, `c:` and `l:`, or ending the string; a name or a language's tag that is empty; an icon's name in braces not closed by `}`; a colour of other than 3, 6 or 8 hexadecimal digits, or a name not registered, so a theme that never registered it shows the markup as written rather than a span silently in the run's tint; no `{` after a colour or a language; or a span left open.
    - A run of markup that does not parse lays out as its string written does, through the one layout, and its string is kept in a set of canvas's own, looked up by the string itself as the run is read, so a run read each frame makes no key and is reported the first time alone. Keying it apart in the layout cache was built first, and missed the report when a run of one span of the same string was laid out before it.
  - Backslashes rather than BBCode's brackets or TextMesh Pro's angle brackets, which ordinary game text uses.

### Meshes and mesh files

([canvas: custom 2D meshes, and how they share the material contract with sprites](https://github.com/dvoyni/cog/issues/870), spelt in [canvas prototype](https://github.com/dvoyni/cog/issues/871))

- **canvas publishes a standard layout, and any other layout is the user's.**
  - **`canvas.Vertex{Position, UV m.Vec2; Color m.Color}`,** 32 bytes a vertex as v1's `Vertex` was, is drawn by canvas's own mesh vertex stage, so a fragment-only material such as the SDF outline or a dissolve draws on a mesh as on a sprite. Its `Position3()` answers the position with a zero z, for `meshfile.CalculateBounds(vertices, canvas.Vertex.Position3)`.
  - `Color` follows the tint's rules: straight alpha, premultiplied by canvas, zero meaning white, so a vertex with no colour draws its image as it is. A vertex faded out takes `{1, 1, 1, 0}`.
  - There is no spare channel, as Godot's `CUSTOM0` and `CUSTOM1`. Data per entry is the material argument's; data per vertex is a layout of the user's own. A spare `vec4` would cost every vertex 16 bytes.
- **Any other layout is a vertex type with a `VertexLayout() meshfile.Layout` method,** as v1's types had one.
  - The `meshfile.VertexType` constraint makes a type without it a compile error, and its stride is checked against the type's size. The one method serves mesh files and per-frame meshes alike, and canvas translates it into render's layout.
  - Its material brings a vertex stage that includes canvas's include and calls its functions: world to clip, snapping, and the region remap.
  - A fragment-only material on a mesh of another layout has no vertex stage to read it: the draw is refused, reported once for the material as `ReportKindVertexStageMissing`, and skipped, as its batch key is found. A material whose vertex stage is one of canvas's, any name beginning `canvas_`, which the include and canvas's materials keep for their own, is refused alike, since none reads a vertex of another layout: `canvas_sprite_vertex`, `canvas_mesh_vertex`, `canvas_viewport_vertex`, and `SDFMaterial`'s and `TextMaterial`'s quad stages. Listing the names was weighed: a stage canvas adds later would slip past the list. Telling them apart by the vertex stage's inputs was weighed: gfx reflects them, but render answers no material's, and the stage's name, which canvas owns, is enough.
- **A mesh file is named by a path,** interned by `MeshFileFromFile(path)` into a plain, pointer-free `MeshFile` handle, as `ImageFromFile` interns an image, so an ECS component holds it. Nothing is made or released.
  - A game puts mesh files into a memory mount of its own, `filesystems.NewMemoryFS`, bound as a read mount, or ships them in any read mount, so meshes a tool exported into an `embed.FS` load alike.
  - **It loads at its first draw,** in the recording job, through platform's FS and libs/meshfile, made into render buffers and a mesh, and draws that frame, as an image does.
  - It stays until it is unloaded by path or prefix with `Assets.Unload`, as images are. A mesh fills no atlas, so there is no ceiling and no eviction.
  - A game changes one by putting the file again and unloading its path, and the next draw loads the new one, as a deforming terrain chunk does.
  - A missing or malformed file, or one of a version canvas does not know, draws nothing, reported once per path.
  - canvas needs no gap in render for meshes. Whether render later loads mesh files by path, with the sharing and reload its loader gives textures, is the 3D plugin's question.
- **A `Mesh`** draws a mesh file's triangles: `Mesh{File, Image, Frame, Transform, Tint, Material, Clip, Filter, Layer, Order}`, recorded with `DrawMesh`, `DrawMeshWith`, `DrawMeshes` and `DrawMeshesWith`. It carries what a sprite carries, a transform, a tint, a material and its argument, a clip and the sort key, and also:
  - **`Image` and `Frame`.** A mesh samples an image as a sprite does. Its UVs run 0 to 1 over the image's region, or its frame's for a sheet, and the vertex stage remaps them into the atlas.
    - A zero `Image` is the white texel, so an untextured polygon draws its vertex colours times its tint.
    - UVs outside 0 to 1 follow the image's edges through canvas's sampling helper, so an image packed to tile repeats: a terrain polygon whose UVs are its positions over the image's size fills with grass.
    - An image made from a render texture works too: v1's `DrawTexture` uses, a masked minimap and a curved display, are a mesh naming it.
    - A mesh's texture as a material parameter was weighed: every textured mesh would need a material of its own, and meshes could use neither the atlas nor its batching.
  - **`Filter`,** as a sprite's.
  - **No `Size` or `Pivot`:** a mesh's coordinates are world units before its transform, and its origin is its pivot. **No `DrawMode` or `Crop`:** its geometry is its shape.
- **Per-frame meshes** are for geometry that changes every frame: a trail, a rope, a waving flag, a deformed sprite, a 2D skeleton's skin.
  - `DrawTriangles(options DrawTrianglesOptions, triangles Triangles[V])` and `DrawTrianglesWith(options, triangles, argument)`. `DrawTrianglesOptions` holds a `Mesh`'s fields less the file. `Triangles[V]{Vertices, Indices, Topology, Bounds}` holds vertices of any layout, optional `[]uint32` indices, stored as 16-bit while the vertices fit, a topology and bounds.
  - They are copied into the frame's temporary buffers when recorded, so the caller may reuse its slices, and drawn through render's `AcquireTemporaryMesh`.
  - v1's `DrawTriangles` was this alone, non-indexed. The prototype's first version passed a mesh value whose file it ignored, so the options hold no file.
  - **As built** ([canvas: canvas.Vertex and per-frame triangles](https://github.com/dvoyni/cog/issues/913)):
    - A command list copies the vertex and index bytes into arenas of its own as they are recorded, merged into the frame's as its entries are. Each of render's command lists drawing them takes temporary buffers of their bytes and a temporary mesh over them, once per list, so a mesh two cameras of one order see is copied once.
    - The entry is `EntryKindTriangles`, its inspected entry holding its `TrianglesOptions`. Its batch key holds its own index among the frame's triangles, so it never joins a batch.
    - It is one instance of canvas's instance data, as a sprite's, its mode `CANVAS_MODE_MESH`. Its `tiles`, which only a tiled sprite and a glyph otherwise use, hold the axes its image wraps along, read through the include's `canvas_mesh_wraps`. `canvas_sample` wraps a mesh's UV within its region along those and clamps it along the others, where the gutter continues the edge, and takes its gradients before wrapping, as a tiled sprite's.
    - **Every 2D material makes two render materials,** one of its own vertex stage and one of `canvas_mesh_vertex`, both of its fragment stage, its parameters set on both. A mesh of `canvas.Vertex` always draws through the second, so a material naming a quad vertex stage, as `SDFMaterial` and `TextMaterial` do, still draws a mesh through canvas's. A mesh of another layout draws through the first, refused where that is canvas's own (see *canvas publishes a standard layout*). Making the mesh material at the first mesh's draw was weighed: the drawing job holds the material table only for reading, and a render material costs nothing until a draw makes its pipeline.
    - `canvas_mesh_vertex` premultiplies each vertex's colour, white for zero, and multiplies it by the instance's tint, since a mesh file's bytes are drawn as they are loaded, with no pass over them on the CPU.
    - Triangles of no vertices record nothing and report nothing, since an empty trail's `CalculateBounds` is zero and is no mistake. Zero bounds are reported once for each command list, as `ReportKindBoundsMissing`.
- **As built** ([canvas: mesh files and instanced draws](https://github.com/dvoyni/cog/issues/914)):
  - `MeshFile` names its path in a table of the process's, as `Image` does, its index one past its place, the zero one naming none. Images and mesh files intern through one table of keys, each kind with its own unloading.
  - The drawing job loads a file at the first frame drawing it, as it packs an image, reading it with `fs.ReadFile` and `meshfile.Decode`, and makes a vertex buffer, an index buffer when it has indices, and a mesh over them with render's `MakeBuffer` and `MakeMesh`. A file of zero bounds is refused as a malformed one is. A file whose layout is `canvas.Vertex`'s, stride and attributes alike, draws through `canvas_mesh_vertex`; one of any other through the material's own vertex stage. A failure is kept until its path is unloaded, so a file put again draws only once it is, and `Assets.Unload` forgets its report.
  - The entry is `EntryKindMesh`, its inspected entry holding the `Mesh`. Its batch key holds its `MeshFile`, so consecutive meshes of one file and the rest of the key join, and each instance is the instance data a per-frame mesh's is, through one `appendMeshInstance`.
  - Unloading a path releases each mesh file of it loaded, its mesh and buffers, freed after the frame's present, before the frame draws, so a mesh drawn that frame is loaded again.
- **Bounds are required everywhere.** `meshfile.Encode` refuses zero bounds, and a per-frame draw with zero bounds is refused and reported once, so forgetting them shows at once rather than as a mesh that vanishes when its origin leaves the view. A mesh that must never be culled gives bounds larger than any view.
- **Snapping under `PixelPerfect`:** the entry's translation snaps to the world-unit grid, and its vertices are not snapped one by one, so a mesh authored on the art grid stays on it and a rotated or scaled mesh moves whole, undistorted. A sprite snaps its first corner because its centre pivot lands half a unit off for an odd size; a mesh's origin is where its author put it. Snapping each vertex, Godot's `snap_2d_vertices_to_pixel`, wobbles a rotating mesh. The function is in canvas's include, for custom vertex stages to call.

### libs/meshfile

([canvas: custom 2D meshes, and how they share the material contract with sprites](https://github.com/dvoyni/cog/issues/870))

- **The mesh file format is a library, `libs/meshfile`, `github.com/dvoyni/cog/libs/meshfile`,** a package that a 3D plugin can share. It imports no render, so an offline exporter writing mesh files needs neither render nor gfx.
- **A file holds** a version; the layout in the library's own types, a `Layout{Stride, Attributes}` of `Attribute{Format, Offset, Location}`, its `Format`s mirroring WebGPU's vertex formats as render's do; the `Topology`, zero meaning a triangle list; optional indices, 16 bits while the mesh has at most 65,535 vertices, so no index is 0xFFFF, which a strip reads as a restart, and 32 beyond; the bounds as an `m.Box3`, 2D leaving z at zero; then the vertex bytes and the index bytes.
- **Its calls:**
  - `Encode[V VertexType](vertices, indices, topology, bounds)` writes typed slices, taking the layout from `V`. It refuses zero bounds, a vertex type whose layout's stride is not its size, and an index past the vertices, which 16 bits could not hold.
  - `Decode(data) (File, error)` answers the header and slices of the bytes, without copying them. It refuses a file that is not a mesh file, one of a version it does not know, and one cut short or running past the end its header gives.
  - `CalculateBounds[T](vertices []T, position func(T) m.Vec3) m.Box3` works over any layout and dimension. An empty slice answers the zero box, which `Encode` and canvas refuse as missing bounds.
- **The format is documented and versioned,** so a tool can write it.
- **glTF and OBJ were weighed:** 3D formats with far more than 2D needs, without a place for a custom layout. Raw vertex and index files would keep the layout apart from the data, where the two could disagree.

### Cameras

([canvas: the 2D camera, its projection, viewport modes and several cameras](https://github.com/dvoyni/cog/issues/869), changed by [canvas on the kernel](https://github.com/dvoyni/cog/issues/873), spelt in [canvas prototype](https://github.com/dvoyni/cog/issues/871))

- **y points down,** as an image's rows run, so an image stands upright under an identity transform.
- **A world unit at zoom 1** is one point of a window, 2 pixels across on a display of scale 2, or one pixel of a texture.
- **A `Camera` is a plain value:**
  - `Position`, `Rotation` and `Zoom`, zero meaning 1.
  - `Pivot`, the point of its viewport that `Position` places and that rotation and zoom turn about, as a fraction of the viewport from its centre, zero meaning the centre. A UI camera takes `{-0.5, -0.5}`, its top left, so world coordinates are UI coordinates.
  - `Layers [4]LayerRange`, each `LayerRange{From, To}` half-open. An empty range is unused, four empty ones mean every layer, less those another camera claims (below), and layer 0 alone is `{0, 1}`. `canvas.MakeLayer(layer)` answers the four holding one layer, and `canvas.MakeLayers(ranges...)` those holding up to four ranges, the rest empty. One layer may be drawn by several cameras.
  - Its target, `Window` (a `platform.Window`) or `Texture` (a texture the game made with render), both zero meaning the main window.
  - `Viewport`, a rectangle in fractions of the target, zero meaning all of it, so split screen is two cameras with a viewport each.
  - `Clear` and `ClearColor`, a linear colour, as a tint is.
  - `SampleCount`, 1 or 4, zero meaning 1. It smooths every entry's hard edges at once.
    - A camera of 4 draws into a temporary multisampled texture of its viewport's size, cleared to its `ClearColor` or to transparent, resolves it into a temporary texture of that size, and draws that over its viewport, replacing what the viewport holds when the camera clears and blended over it otherwise.
    - Both textures take the target's format, a window's its framebuffer's, and the camera's entries encode their output as the target would. Its composite, through the include's `canvas_viewport_vertex` with the clear material or a composite material blending normally, then draws what was resolved as it is, encoding nothing again. The multisampled texture is discarded once resolved.
    - Any other count panics in `SetCamera`.
    - Resolving into the target was weighed. A resolve writes its whole target, which would wipe the other half of a split screen, or a 3D scene under a UI camera that does not clear.
    - A material blending other than normally, in a 4-sample camera that does not clear, blends against transparent rather than against the target.
  - `Order`, a `render.Order`, the order cameras draw in.
  - `Size`, `Fit` and `PixelPerfect` (see *Logical size, fit and pixel-perfect*).
  - `KeepDefaultCamera` and `ClaimLayers` (below).
- **`CommandList.SetCamera(Camera)` sets a camera for that frame,** forgotten once it is drawn, as entries are. Nothing is made, stored or destroyed, and an ECS system sets the camera it computes.
- **The main window** is the first window platform opened of those still open, which canvas's drawing reads from platform's window state as it draws, through `WindowManager.FirstOpenWindow` ([canvas: drawing finds the main window as Camera.FindWindow does](https://github.com/dvoyni/cog/issues/1092)): the window platformnative opens at start, when its `Config` names one. When it closes, the next opened takes its place. canvas keeps no account of the windows of its own, which would differ from the window state in the frame between platform's pump and the job keeping it.
  - What a player sees changes only in the frame a window opens or closes. A camera naming no target draws into the next window as soon as the main one closes.
  - A camera aims at a window just opened before gfx has made its surface, and render skips that pass, as it skips any into a window with no framebuffer that frame.
- **A plugin that places what a camera shows reads canvas's rules from the camera** ([canvas: the rules for the main window, layer claims and sample counts](https://github.com/dvoyni/cog/issues/1070)), so a change to them reaches it, where ui first kept copies of its own:
  - `Camera.FindWindow(manager)` answers the window the camera draws into as platform's window state knows the windows now: its `Window` while open, the main window for one naming no target, and none for one into a texture or naming both. canvas's drawing finds each camera's window through it, so the window ui lays out for is the one drawn into. It allocates nothing however many windows are open.
  - `Camera.TakesLayer(layer, cameras)` answers whether it draws a layer beside a frame's cameras, among which it may be or not, as `Layers` and `ClaimLayers` say, the default camera aside. canvas's drawing finds the same as runs of the sorted entries, through the one private rule of what a claiming camera takes from one naming none, and a test holds the two to agree.
  - `Camera.CheckSampleCount()` answers an error for a sample count `SetCamera` panics at, as render's `Inventory.CheckLayout` answers one, so a plugin handed a camera to set later panics in its own caller's call. `SetCamera` panics with that error.
- **A frame that sets none is seen through the default camera:** the main window, every layer, the centre pivot and zoom 1, clearing to opaque black, so a frame with no camera never shows a stale framebuffer. It draws only a frame that recorded entries (see *The frame on the kernel*).
- **A camera may keep the default camera** ([canvas: what ui needs of it](https://github.com/dvoyni/cog/issues/992)). Where every camera a frame sets has `KeepDefaultCamera`, the default camera is used beside them and draws only the layers none of them take.
  - ui's default camera sets it and does not clear, so a game that sets no camera still sees its own drawing. A camera the game gives ui is used as written.
  - ui's layers are not to be listed in `Config.RegroupedLayers`, which would lose their drawing order.
  - It is the default camera as it stands: it draws only a frame that recorded entries, and clears the main window to opaque black at order 0, even where the layers left to it hold none, so a screen drawn by the keeping cameras alone does not lie over a stale framebuffer.
  - A camera takes its layers whatever its target, and whether or not it draws. One of four empty ranges takes every layer.
  - It draws before the other cameras of order 0 into a window, which it would otherwise clear over, and after those into a texture, as any camera into a window does. What a camera of a lower order draws into the main window is cleared over, which render reports as `ReportKindClearAfterDraw`.
  - What is left to it is found as runs of the sorted entries, between those the others take, by binary search: four ranges cannot hold what several cameras leave, and no half-open range holds layer `math.MaxInt32`. It is inspected as the default camera, its `Layers` zero.
- **A camera may claim its layers,** by `ClaimLayers`: a frame's cameras that name no layers then draw only those none of the claiming ones take, whatever their targets and whether or not they draw. A camera that names its layers draws them whoever claims them, and one claiming that names none claims every layer. ui's default camera claims its own, so a game's plain camera does not draw the interface again ([ui's design](../../ui/docs/design.md), *Cameras and screen*).
  - A camera claiming every layer still leaves those another claims by name, and several claiming every layer each draw them.
  - `KeepDefaultCamera` keeps its meaning beside it: the default camera draws the layers no camera takes, claimed or not.
  - What is left to a camera that names no layers is found as the default camera's is. It is inspected as set, its `Layers` zero, and an inspection's text says which cameras claim.
- **Cameras draw in `Order`,** equal ones by their command lists' order and then by call order. At equal `Order` texture targets draw before windows, so a minimap's texture is drawn before the window that shows it. Cameras of one order share one of render's command lists.
- **`Clear` clears the camera's viewport,** never the rest of its target: through the pass's load when the viewport covers the target, otherwise by drawing `ClearColor` over the viewport with canvas's clear material, the default shader replacing what the target holds, through the include's `canvas_viewport_vertex`, which covers clip space whatever the camera's projection and never snaps, as the multisampled camera's composite does. render's load clears a whole attachment, which would wipe the other half of a split screen.
  - A load clears to `ClearColor` premultiplied and encoded as sRGB where the target's format encodes nothing, as canvas's output is, so the two clears show alike.
  - A viewport's edges are rounded to the target's pixels, so viewports sharing an edge neither overlap nor leave a gap.
- **A camera naming both a window and a texture, or a texture render does not hold,** is skipped and reported once. A camera into a window not open or not sized, or of an empty viewport, is skipped silently, as render skips a pass into a minimized window.
- **A camera with no entries in its layers and no clear** draws nothing, and an order with no camera drawing begins no list.
- **Following, smoothing, limits and shake are the user's,** since a camera is a value set each frame. Parallax is several cameras into one target, each drawing a layer range from its own position.
- **An entry is drawn by every camera whose layers hold it.** A tilemap seen by two cameras records the union of their views once, which canvas's guide says: recording per view would draw the shared tiles twice.

### A camera's plan

([canvas: whether a camera's passes become a plan decided once, then recorded](https://github.com/dvoyni/cog/issues/929), [canvas: the camera plan, decided once then recorded](https://github.com/dvoyni/cog/issues/939))

- **How a camera draws is decided once, before any entry is found,** in three steps:
  1. `makeDrawnTarget` reads render's descriptor of a texture target, or the window manager's sizes of a window and render's `FramebufferFormat` of it, a window whose surface is not configured not measured. It reports a target refused.
  2. `makeCameraPlan`, which is pure, answers a `cameraPlan` from the camera and its measured target, or nothing for a camera of an empty viewport.
  3. A pixel-perfect camera's `FitStretch` is reported, since that is about the camera's settings, not its target.
- **The plan holds:**
  - the target, the camera's view and its camera block;
  - the entries' colour target with its load, and the multisampled texture's descriptor;
  - where that colour target's top left lies in the target;
  - how the camera clears: by the load, by a quad over the viewport, or not;
  - the quad drawn over the viewport: none, the clear, or what was resolved;
  - the composite, none, replacing or blending, and its target's load.
- **It is the row of this table:**

  | samples | clears | viewport | entries' pass loads | clear quad | composite | composite's target loads |
  |---|---|---|---|---|---|---|
  | 1 | yes | whole target | cleared to `ClearColor` | none | none | n/a |
  | 1 | yes | part | kept | over the viewport | none | n/a |
  | 1 | no | any | kept | none | none | n/a |
  | 4 | yes | whole target | a 4-sample texture, cleared to `ClearColor` | none | replace | cleared, colour unused |
  | 4 | yes | part | the same | none | replace | kept |
  | 4 | no | any | a 4-sample texture, cleared transparent | none | blend | kept |
- **The recorders only play the plan.** Drawing an order appends the viewport quad's instance as the plan says, the entries' pass draws the clear quad when the camera clears by one and moves the viewport and scissors by the colour target's origin, and the composite draws when there is one. None reads the camera's `Clear` or `SampleCount`, or a colour target's load. The rule was first spread over five functions, which multisampling had to edit in step, and two of its mistakes were caught only by pixel tests.
- **`makeCameraPlan` is tested as a table,** its six rows and a texture target of each kind of format, without a kernel. The kernel tests check what reaches render: the passes, their targets and loads, and the draws.

### Logical size, fit and pixel-perfect

([canvas: the 2D camera, its projection, viewport modes and several cameras](https://github.com/dvoyni/cog/issues/869))

- **`Size m.Vec2` is the logical size:** the area of the world the camera is meant to show.
  - Zero on both axes means the viewport's own size in points, one unit to a point, so each half of a split screen shows half the window's world.
  - A zero on one axis follows the viewport's aspect ratio. `Size{0, 1080}` is 1080 units tall at any width, which replaces v1's fixed-width and fixed-height modes.
- **`Fit` fits it into a viewport of another shape:**
  - `FitExpand`, zero: the smaller scale, the longer axis showing more of the world, Godot's default for projects created from 4.7.
  - `FitInscribe`: the smaller scale, the rest bars, which v1 could do neither of. The entries are scissored to the logical size between the bars, each bar rounded to pixels alike. The bars are the camera's viewport, so a camera that clears fills them with `ClearColor` as it clears the rest, and one that does not leaves them as the target holds them, so a UI inscribed over a 3D scene shows the scene in its bars.
  - `FitOverlap`: the larger scale, the edges cut off.
  - `FitStretch`: each axis its own scale.
- **`Zoom` applies on top of the fit,** and leaves `FitInscribe`'s bars where they are.
- **The projection is built from the camera and its measured target alone,** the target's size in pixels and its pixels to a point, by the drawing and the conversions alike, so a click converts through the projection drawn. The world turns against the camera's `Rotation` about `Position`, which is scaled along the view's axes and lands on the pivot.
  - `Rotation` is in radians from +X towards +Y, as `m.Rotation2x3` turns an entry, so the world shows turned the other way.
  - The pass parameters' `pixel_size` is a pixel in world units along the view's axis of the smaller scale: under `FitStretch` a hairline is one pixel along that axis and wider along the other, never thinner than a pixel.
- **`PixelPerfect` is a setting of any camera,** zero meaning off, for pixel art.
  - **The scale, fit and zoom together, is floored to a whole number of framebuffer pixels per world unit,** at least 1, so DPI counts: a 320×180 logical size draws 6 px a unit in a 1080p window, and 12 on a display of scale 2.
  - `FitExpand` and `FitInscribe` floor it, so the rest shows more of the world or becomes bars. `FitOverlap` rounds it up, so it still covers. `FitStretch`, whose pixels would not be square, draws as `FitInscribe`, reported once as `ReportKindPixelPerfectStretch`.
  - `FitInscribe`'s bars are those of the fit's scale floored, without the zoom, so zoom still leaves them where they are.
  - **Entries snap to the world-unit grid in canvas's vertex stage,** each quad moved whole so that its first corner lies on the grid, rounded half up. A 15-texel sprite with a centre pivot lands on the grid, where snapping its position would leave it half a unit off, and a rotated entry is moved, not distorted. A mesh snaps by its translation (see *Meshes and mesh files*).
    - Halves round alike, so a sprite of an odd size centred on a whole unit moves a unit as its centre does: WGSL's `round`, half to even, would hold it still every other unit.
  - **The view's placement snaps to the target's pixels,** the world's origin landing on a whole pixel, rounded half up, so the world stays on its art grid while the view scrolls a screen pixel at a time. The conversions go through the snapped view, as they go through the projection drawn.
  - **One art pixel is one world unit,** so a game gives its logical size in art pixels: 320×180, not 20×11.25 tiles. A bitmap font draws with square pixels here.
  - **A rotated or scaled entry still draws at the target's resolution.** Everything at the art's resolution is a recipe, not a setting: one camera draws into a render texture of the logical size, and a pixel-perfect camera draws it into the window as an image with nearest filtering.

### Blending in the target's space

([canvas: the 2D camera, its projection, viewport modes and several cameras](https://github.com/dvoyni/cog/issues/869))

- **canvas draws straight into the window,** with no intermediate texture and no final pass. Its output function encodes sRGB wherever the target's format does not.
  - A window or a plain Unorm texture blends encoded colour, as Aseprite and Photoshop do, and as Godot without HDR 2D and Unity's gamma colour space do.
  - An sRGB texture target blends in linear space.
  - A window's format is its framebuffer's, as render's `Inventory.FramebufferFormat` answers it: `BGRA8Unorm` where the surface offers it, else the first format it offers, such as `RGBA8Unorm`, both encoded, and an sRGB format a `SurfaceRequest` asks for not encoded again ([gfx, canvas and the gogpu plugin: a window's framebuffer format is the one its surface offers](https://github.com/dvoyni/cog/issues/1148)).
- **v1 blended in linear space** in an `RGBA8UnormSrgb` intermediate and encoded it in an implicit final pass, which cost a pass and 8 MB a window at 1080p.
- **An image made from a camera's texture takes its colour space as any image does.** A Unorm texture holding encoded colour is marked sRGB and decoded as it is sampled, so a minimap drawn as an image looks as the world drawn directly does.
  - `canvas_sample` decodes it after filtering, where the instance data's `decode` says, the inverse of `canvas_output`'s encoding of premultiplied colour. An sRGB texture is decoded by its format, however it is marked, and an atlas's format always decodes its own.
  - A view of an sRGB format over the Unorm texture was weighed: it needs the texture made with that view format, which render's descriptor does not carry, and a game making its own texture would have to know to ask.
- **A camera's texture target's size and format come from render's `Inventory.TextureDescriptor`,** for placing its viewport, for `Targets`, and for `encode`. A camera restating its texture's size and format, or canvas making texture targets of its own, would each keep a second account of what render already holds.

### Clips and culling

([canvas: the 2D camera, its projection, viewport modes and several cameras](https://github.com/dvoyni/cog/issues/869), which revises [canvas: sprites, their transforms, and how they are ordered and batched](https://github.com/dvoyni/cog/issues/867); mesh bounds from [canvas: custom 2D meshes](https://github.com/dvoyni/cog/issues/870))

- **A clip is a rectangle of the world,** an entry's `Clip`, zero meaning none, seen through each camera as its entry is, so it holds for split screen, minimaps, zoom and DPI alike. Under a UI camera at one unit to a point, world units are UI coordinates.
  - It becomes render's scissor rectangle, so a change of clip breaks a batch. Under a rotated camera the scissor is the clip's bounding box.
  - The scissor is the clip's bounding box in the target's pixels within the camera's drawn rectangle, `FitInscribe`'s bars left out, each edge rounded half up to a pixel's, so a pixel is drawn where its centre lies in the clip. A batch whose clip holds no pixel of the view is not drawn.
  - v1 clipped with a discard in the fragment shader, so a custom fragment stage that skipped the test drew outside its clip, with no error.
- **Culling is per camera, on the CPU:** each entry's bounds against the camera's visible world rectangle, its bounding box when the camera rotates.
  - A sprite's bounds are its transform, size and pivot, grown to a converter's output; a run of text's are its layout box; a shape's are its rectangle.
  - A mesh's bounds, a mesh file's or its triangles', are transformed by its transform into a bounding box.
  - Each grows by its material's `CullMargin`, and by half a pixel-perfect camera's grid, the most a snapped entry moves.
  - An entry no camera sees costs only its recording, and an entry whose bounds miss its clip's part of the view is culled too, as is one whose clip holds no area of it: one lying outside it, only touching its edge, or of no area itself. A turned camera's scissor of a clip of no width would be its bounding box, which holds pixels, so the cull is where it holds nothing.
  - A camera whose entries are all culled and that does not clear draws nothing, as one with no entries in its layers.
  - v1 culled nothing.

### Conversions and Targets

([canvas: the 2D camera, its projection, viewport modes and several cameras](https://github.com/dvoyni/cog/issues/869), [canvas prototype](https://github.com/dvoyni/cog/issues/871), [canvas on the kernel](https://github.com/dvoyni/cog/issues/873))

- **Conversions are `Camera`'s methods:**
  - `ScreenToWorld(point, targets)` and `WorldToScreen(point, targets)`, in target points, as platform's pointer events give them;
  - `VisibleRect(targets)`, the world rectangle the camera sees, its bounding box when it rotates, which canvas culls against and a game spawns just outside of.
- **Each takes `canvas.Targets`,** a resource of reads alone holding each target's size and scale as it was last drawn: `Window(window) (size, scale, drawn)` in points, and `Texture(texture) (size, drawn)` in pixels. canvas's Targets task writes it once a frame, after the drawing, so a click converts through what the player saw.
- **Each answers whether the point lies in the viewport of a target drawn,** but `FitInscribe`'s bars. A target not yet drawn has no entry, and a conversion through it answers false; a point outside the viewport converts all the same, for a drag that leaves it.
  - The zero window answers the main window of the frame last drawn, the target of a camera naming none.
  - A window's account keeps its framebuffer's pixels, and answers its size as those over its scale, so a conversion rebuilds the very pixels drawn.
- **A game keeps its own cameras to convert a click,** since canvas forgets them, which canvas's guide says. A conversion reads this frame's camera against its target as it was last drawn. A click is routed by trying a frame's cameras from the highest `Order` down.
- **A camera can be read before anything is drawn** ([canvas: what ui needs of it](https://github.com/dvoyni/cog/issues/992)). `MakeCameraView(camera, targetSize, pixelsPerPoint)` answers a `CameraView` with `VisibleRect()`, `ScreenToWorld`, `WorldToScreen` and `PixelsPerUnit()`, and `DrawnRect()` and `ScreenToWorldTransform()` to convert by later, for a caller laying out for the window's size now, as ui does on the update beat.
  - `targetSize` is the target's size in pixels, an `m.Vec2i`: a window's `FramebufferSize`, its `Scale` the `pixelsPerPoint`, or a texture's size, with 1. The drawing measures the same, so the view agrees with it exactly, where a size in points would have to be rounded back to pixels.
  - It answers false for a camera that would draw nothing there: one naming both a window and a texture, a size or scale not above zero, an empty viewport, or a projection that collapses.
  - It reads nothing of the camera's target, so a window resized between the call and the drawing is drawn at its new size, not the view's.
  - `PixelsPerUnit` answers both axes, which `FitStretch` scales apart.
  - A `CameraView` is the projection the drawing builds, and `Camera`'s conversions go through one made of the size `Targets` holds, so there is one projection.

### Batching and drawing

([canvas: sprites, their transforms, and how they are ordered and batched](https://github.com/dvoyni/cog/issues/867), [canvas: custom 2D meshes](https://github.com/dvoyni/cog/issues/870))

- **A batch is a run of sorted entries with the same material, atlas or render texture, filter and clip.** Sprites, shapes and glyphs are drawn as `DrawVertices(TriangleList, 6, DrawArgs{InstanceCount, FirstInstance})`, with no mesh, each instance reading its instance data at `instance_index`.
- **Nothing else breaks a batch:** not the image, the frame, the page, the draw mode, the crop, the tint or the argument. The white texel's entries, shapes and sprites of the zero `Image`, take no filter, which changes no pixel of it, so a zero-image sprite batches with shapes whatever its `Filter`, and they join a batch of any filter, which takes the filter of the first of its entries that names one. A texture change breaks every engine's batch; a 2D-array atlas with its page carried per instance avoids it.
- **Instance data** goes into temporary storage buffers, one per stride, so entries of every material share them. There is no cap beyond the binding's 128 MiB.
- **Every draw of canvas's is instanced,** a lone sprite or mesh among them: each instance reads its instance data at `instance_index` from the draw's `FirstInstance`. canvas keeps no other path.
- **Consecutive entries in sort order of one mesh file,** with one material, atlas, filter and clip, are one instanced draw, `Draw(mesh, DrawArgs{InstanceCount, FirstInstance})`. Different mesh files are different draws, and meshes never batch with sprites. A forest of one tree mesh, recorded in one bulk call, is one draw.
- **A per-frame mesh is a draw of its own,** never merged. v1 concatenated consecutive triangle lists because its vertices were in world space with nothing per entry; here each entry has its own transform, tint and argument, so merging would need an entry index on every vertex, a second stream every custom vertex stage would read. A user with many small pieces builds them into one mesh: a trail system writes every trail into one per-frame mesh.
- **Each camera is a pass** in its order's render command list, into its target, with its viewport and its pass parameters set once.
- v1's sorting, culling and layering together cost under 0.4% of a frame.

### Device loss

([canvas: auto-atlasing](https://github.com/dvoyni/cog/issues/866), [canvas on the kernel](https://github.com/dvoyni/cog/issues/873))

- **`render.RecoveredEvent` is a fresh start.** The atlases, the glyphs and the mesh files' buffers are dropped, and loaded again at their next draw. `Handlers.Recover` schedules it in a task of its own under the renderer's write lock, so no frame draws while it runs; a frame drawn between the recovery and it draws what render left empty, once.
- **canvas's table of images is on the CPU and survives.** Every page is emptied, the atlases keeping as many pages, and each image packs again at its next draw, converted ones derived from their files again. The white texel is put again at once, and copied by the next frame's list. An image's own texture is released, and made again at its next draw. A frame found to draw nothing, and an image of a render texture, which its maker fills again, are kept.
- **Glyphs rebuild as cache misses,** their fields kept on the CPU and copied again into the emptied glyph atlas.
- **Mesh files load again,** those that failed among them, their buffers and meshes released.
- **Bytes removed from a memory mount** since their load cannot come back, which render reports.

### Reports

([canvas: how canvas and the plugins on it are tested on rendertest, with pixel tests](https://github.com/dvoyni/cog/issues/874))

- **A report** is a mistake canvas finds at run time, carried past.
- **It is logged through the kernel's `LogErrOnce`,** keyed by the report's kind and its subject, such as a mesh file's path, or a material and the argument's type. canvas keeps no deduplication of its own.
- **`ForgetLogOnce` re-arms a key once its subject is repaired,** so a later failure reports again:
  - unloading a path forgets its files' keys;
  - registering a missing icon forgets that icon's key;
  - a font that loads as a set is made forgets its path's key, so a file repaired and broken again reports again.
- **The logged error is typed,** `canvas.Report{Kind canvas.ReportKind, Err error}`, as render's are, so a test can tell which report it is. `render.ReportKind` is render's enum, so canvas cannot log `render.Report`s.
- **It goes into the inspection** of the frame that raised it. canvas logs through a reporter of its own over the kernel's logger, and the kernel's once forms answer whether they logged, so a report goes into the inspection exactly when it is logged, with no deduplication of canvas's own.

### Inspection

([canvas: tooling, a frame inspection in canvas's terms and hot reload of images, fonts and mesh files](https://github.com/dvoyni/cog/issues/876))

- **`Assets.RequestInspection()` asks for the next frame canvas draws,** the first whose `FrameEvent` is published after the call, as render's request does, and asks render to inspect that same frame. A request while one is pending joins it.
  - While a request is pending, canvas writes down each frame it draws and asks render again, and delivers the one render's `InspectedEvent` names. Choosing one frame at the request was weighed: render joins a request to an inspection already pending, of a frame canvas may have drawn before it was asked, and a request landing while a frame begins can reach render for the next frame and canvas for this one.
  - `Assets` holds a `render.Frame` for it, so a request asks render at once and the next frame is inspected.
- **`canvas.InspectedEvent{Beat}`** is published after render's `InspectedEvent` for that frame, in a batch of its own, as render publishes its own. `Assets.ReadInspection(event)` answers a `canvas.Inspection` while the publication's jobs run, with render's `Inspection` beside it, `Inspection.Render`, so a tool reads both accounts of one frame.
- **Every other frame pays one check and allocates nothing,** so a tool may stay attached.
- **A `canvas.Inspection` holds:**
  - each camera, in drawing order: its fields and target, a texture target's label, the target's size, its viewport in pixels, its scale, the world rectangle it sees, and its layer ranges. A camera that culled every entry of its layers, or had none, and does not clear draws nothing, and is inspected all the same, with no batches, since why nothing is on screen is what an agent asks first;
  - each camera's batches, in order: the material and its label, the texture and the label render holds it under, the filter and clip, the instance count, and its entries. Each entry gives its kind, the entry as recorded, its sort key, and its command list's place;
  - what each camera culled, as entries in sort order: those of its layers that it does not draw, found after the drawing by walking its layer runs beside the entries it drew, so the cull itself pays nothing;
  - the frame's first uses, each in the order made: `PackedImages`, the frames of images packed into an atlas or a texture of their own, a frame sharing a cell packed before not among them; `LoadedMeshFiles`; `MadeLayouts`, the runs laid out on a miss of the layout cache, drawn or measured; and `MadeGlyphs`, each run whose glyphs' fields were made, drawn or preloaded, and how many;
  - its reports, and how long canvas's sort job and its drawing job took, `SortTime` and `DrawTime`, measured by stopwatches made from metronome's `Clock`, named `SortStopwatchName` and `DrawStopwatchName`, which a test's `ManualClock` lengthens.
- **First uses and reports are noted wherever they happen,** in the jobs recording text, in the drawing job, or in a job between, but only while a request is pending, at the one check a report or a first use then pays. Each frame written down takes what was noted since the frame before it was, and a delivery forgets the rest, so a frame drawn while the request is pending, and not written down, leaves its own to the next.
- **`String()`** writes it as the prototype printed its frames, for an agent to log: the beat, the first uses and reports one a line, the two jobs' times, then each camera in order with its target, viewport, scale and the world it sees, its clear, its batches under their layers, each with its material's and texture's labels, filter, clip, instance count and entries, equal entries in a row written once and counted, then what it drew and culled, the culled named.
- **canvastest reads frames through it** (see *Testing Decisions*): its `Step` asks for an inspection before each beat and returns once it is delivered, and `Frames` answers them. After `RecordNothing` it asks for none, so the allocation gate counts only canvas's and render's own.
- **An agent reads it** through canvas's own capability, `canvas_inspection` (see *Agent tool*).

### Agent tool

([mcp: canvas and ui snapshots on v2's beats](https://github.com/dvoyni/cog/issues/1088), on the contract of [mcp's socket: what a provider binds, where it lives, and a game that lists no mcp](https://github.com/dvoyni/cog/issues/1083), [mcp on the kernel: how a capability called from outside reaches resources and answers](https://github.com/dvoyni/cog/issues/1084) and [mcp's server: transport, Config, lifecycle and its own tool](https://github.com/dvoyni/cog/issues/1085))

- **`canvas_inspection`** answers canvas's inspection of the next frame, which holds render's of the same frame, as text, and replaces v1's `canvas_draws`. One call answers one moment, so nothing needs pairing.
  - The text is canvas's own layer followed by the one it holds, each under a heading: canvas's inspection's `String`, then render's inspection's `String`, render's own. Each `String` writes its own layer alone, for agents and tests to read. The layers are joined by `capability.JoinInspectionLayers`, each under `# <plugin> inspection`, so ui's `ui_inspection` nests canvas's two layers under its own in the same form, from the `canvas.Inspection` its own holds.
  - An agent asks the highest layer it cares about: ui's `ui_inspection` for ui's trees with canvas's inspection of their frame, `canvas_inspection` for canvas's, and render's `render_inspection` for render's alone.
- **It is a `capability.Func`,** of `plugins/mcp/capability`, named `inspection` and marked `capability.ReadOnly()`, bound in `Init` with `configurator.BindSocketIfDeclared`. A game that lists no mcp drops the binding, and one that does gets the tool, which the broker names `canvas_inspection` from the plugin that bound it. `capability` imports no protocol SDK, so canvas brings none in.
- **Its request** has one optional field, `Path`, absolute and of any name; a relative path answers `Unavailable` before the call arms, so no frame is spent on it. With a path the whole text is written to that file, its directories created and an existing file overwritten, and the inline answer keeps only the beat and the path; without one the whole text is inline. Its description tells the agent to pass a path for a busy frame and search the file. The path is checked and its directories made by `capability.PrepareTextFile` before the call arms, and the file written by `capability.WriteTextFile` on the broker's goroutine once the text has crossed, as render's and `mcp_architecture`'s are, a file that cannot be written answering `Unavailable`.
- **No filters and no size cap.** v1's layer range and kinds made up for JSON built in the tick and answered inline; canvas records the whole frame regardless, and v1 had no cap.
- **Its answer** is `capability.InspectionResponse`, in `plugins/mcp/capability`, which all three inspection capabilities share:

  ```go
  type InspectionResponse struct {
  	Tick, InterpolatedTick uint64 // the inspected frame's render beat
  	Path                   string // set when written to a file
  	Text                   string // the plugin's text, when no path
  }
  ```

  The ticks are those of the `Beat` of the `canvas.InspectedEvent` that delivered it. A capture's still shows the same moment when its `interpolatedTick` is this one.
- **It arms and waits,** as a `capability.Func` does: its body publishes an event of canvas's own, whose task asks with `Assets.RequestInspection` and keeps the call's slot in a private resource, and the slot is answered as canvas delivers the frame, from `Assets.ReadInspection` while `canvas.InspectedEvent`'s jobs run. The body touches no resource.
- **Joining, not busy.** A call while one is pending joins it, as `RequestInspection` joins a pending request, so two calls at once share one frame, and v1's `ErrDrawsBusy` goes.
- **Never a frame written down before the call.** The task arming a call keeps, beside its slot, the tick after the last frame canvas wrote down, for any request, and only a frame of that tick or later answers it: one canvas draws from then on, or is drawing as the call arms, as render's call is served by the frame recording when it joins. A call that joins a request an earlier frame then serves, written down before the call armed, is left waiting, and the task answering, scheduled beside `InspectedEvent`'s jobs for each inspection delivered, whoever asked for it, asks for another inspection while a call still waits. The text is written once for every call it answers. A call that gave up is dropped when another arms or an inspection is delivered; nothing is scheduled while no call waits and no inspection is delivered, so a game that lists mcp and calls nothing pays nothing per frame.
- **Under pause it needs no step:** an inspection rides the render beat, which keeps beating unless its track is paused. Only a paused render track holds one back, until it is stepped once.
- **The wait is bounded at v1's 2 s,** answering `Unavailable` with the likely causes: the window minimised, the render track paused with nothing stepping it, or nothing rendering. A kernel shutting down answers as decided for mcp's server: mcp's `Stop` cancels the call's `ctx`, and the agent gets `Unavailable`, the game shutting down.
- **Read-only, with no exception:** it steps nothing, unlike v1's snapshots under pause, and writes only the file it is told to.
- **A tool over canvas's inspection was left out of canvas** by [canvas: what v1 offered that v2's design lacks](https://github.com/dvoyni/cog/issues/878), as a later MCP plugin's, cog-wide. mcp's map made each plugin bind its own capabilities, as v1's providers did, so the broker knows none of them, and canvas offers this one.

### Hot reload

([canvas: tooling, a frame inspection in canvas's terms and hot reload of images, fonts and mesh files](https://github.com/dvoyni/cog/issues/876))

- **`Assets.ReloadChanged()`** works as render's `Inventory.ReloadChanged()` does: it compares each file's modification time and size, and reads no file that did not change. A 2D game binds one key to it, or a dev plugin calls it every second.
- **What changes, by kind:**
  - **Images:** render gives an image's source back once it is packed, so canvas stats the files itself. Each image file is stamped in the file table before canvas first reads it, measures its header or packs its texture, and the table's stamps are compared in the caller's job. A changed one's path is unloaded as `Unload` unloads it, so the next draw reads, converts and packs it again, each `Image` of it kept, and `ImageSize` reads its header again. A converted file preloaded and not yet drawn is dropped with it.
  - **Fonts:** a set's fonts are written under `FontLibrary`'s write lock, and `Assets` holds read locks alone, so the drawing job hands the reload to a task of canvas's own under that lock, through a private event, once the frame is drawn. Each set stamped its font files as it was made, keeping the stamps itself, since its lifetime is the font library's and `Unload("fonts/")` must not forget them, compared as the file table compares its own, and keeps its descriptor as given, so a caller changes none of its slices after; one naming a changed file is made again of that descriptor, as `MakeFontSet` makes it, under the same `FontSet`. Its runs are laid out anew, the layouts of the set before going idle, and the glyphs made of its old fonts are let go a frame later through the replace path, their fields emptied and their cells in the glyph atlas freed. An icon's size, read as it was registered, is not read again.
  - **Mesh files:** stamped in the file table before their first load, and unloaded as images are when changed, so the next draw loads the new file under the same `MeshFile`. The memory mount stamps every put strictly later, so a re-put is seen.
- **It also calls render's `ReloadChanged`** through the `Inventory` it holds, so the 2D materials' shaders and their includes reload in the same call.
- **It allocates only while it runs,** and the font task it asks for only while that runs; a steady frame pays one atomic load for it. Nothing reloads by itself each frame, since that would cost a stat per file every frame. At run time, a game still changes a mesh file by putting it again and unloading its path.

### Performance

([canvas: the per-frame bar, its allocation gate and benchmarks](https://github.com/dvoyni/cog/issues/875))

- **A steady frame allocates nothing once warm.** This is a rule in canvas's `AGENT-RULES.md`, as render's is in render's, enforced by an allocation gate (see *Testing Decisions*).
- **A steady frame holds only content already seen:**
  - sprites, shapes and mesh files, recorded singly and in bulk;
  - entries of every kind recorded through a narrowed list, and `NextEntry`;
  - text drawn from the layout cache;
  - per-frame triangles copied into the frame's buffers;
  - several cameras and camera orders, and every recording task's command list.
- **Outside the gate, by nature,** each allocating its own, timed by a benchmark and not counted:
  - first uses: an image loaded and packed, a mesh file loaded, a glyph made, a font set made;
  - a layout for a string the cache has not seen, since go-text's shaping allocates. A timer whose digits change every second allocates in the frames it changes;
  - a frame with refusals, whose once-key may allocate. A steady frame has none.
- **Time per entry** is benchmarked against the same frame drawn by hand on render, which gives canvas's overhead, as render's benchmarks give render's over gfx. Ten runs on one processor go into `plugins/canvas/docs/benchmarks-baseline.txt`, compared with `benchstat`.
- **A frame's new glyphs** are made in the frame, with no worker thread. If they measure too slow, the remedy is `FontLibrary.Preload`; spreading their generation across frames is an improvement, not built now.
  - **As the baseline measures,** in `BenchmarkMakeGlyphField` and `BenchmarkFrameOfNewHanzi`, a Han glyph at em 64 takes about three times a Latin one at em 48, and a frame of 200 new hanzi takes far past a frame's budget: a game showing new CJK text preloads it.

### Delta to render

([canvas: the changes canvas's design asks of render](https://github.com/dvoyni/cog/issues/877), from the gaps that [canvas: what a 2D material is](https://github.com/dvoyni/cog/issues/865), [canvas: auto-atlasing](https://github.com/dvoyni/cog/issues/866), [canvas: the 2D camera](https://github.com/dvoyni/cog/issues/869), [canvas: how canvas and the plugins on it are tested](https://github.com/dvoyni/cog/issues/874) and [canvas: the per-frame bar](https://github.com/dvoyni/cog/issues/875) found)

Each change was checked for a 3D renderer's needs too, drawbridge's forward+ or deferred path and scene's skinning, and widened where 3D asks more than canvas.

- **The layout check:** `Inventory.CheckLayout[T](shader, binding, path)` checks Go type `T` against the type at `path` within the binding, by the rules render checks uniform blocks by: the size, then each field's offset in order, names ignored, `_` fields as padding.
  - The path is relative to the binding and walks dotted members, `[]` stepping into an array's element: `[]` for an element of a binding `objects`, `lights[]` within a binding `scene`, `[].argument` within canvas's `canvas_instances`. An empty path names the binding's whole type.
  - canvas keeps material arguments, its instance data and its storage, and calls the check once per material and argument type. A 3D plugin checks its per-object and per-light data with the same call, and canvas reaches no gfx type, as render's rules ask.
  - render owning material arguments whole was weighed. canvas's instance data model would have moved into render before a second user showed what it needs.
- **Mips for a made texture:** `CommandList.GenerateMips(texture, firstLayer, layerCount)` records render's mip shader into the list where it is called, for every level of those layers. render generated mips only for textures it loads, in its own command list.
  - It covers 2D, 2D-array and cube textures, a cube's faces as layers, so probes and baked maps take it too. It filters sRGB in linear, as render's loaded textures' mips are.
  - canvas calls it after the passes that pack into an atlas page that frame, at the start of its lowest camera order's render command list. The atlas's gutters and atlas grid at 2^(levels−1) keep the box filter within each image.
  - Its doc says what it is not: a volume texture's mips, and a depth pyramid for occlusion culling, which takes a min or max reduction rather than an average. Those are their plugin's own compute passes.
- **A texture's descriptor:** `Inventory.TextureDescriptor(texture) (TextureDescriptor, bool)`, built on gfx's `Device.TextureDescriptor`. A made texture answers at once, and a loaded one as soon as its acquire returns, its file's header fixing its descriptor; a texture render does not hold answers false. render answered no made texture's descriptor. canvas's drawing declares `Inventory` beside `Frame`, both reads, for a camera's viewport and sRGB encoding in a texture target, for `Targets`, and for `Assets.ImageSize` of a render-texture image.
- **rendertest's harness:**
  - `h.ExpectError(match func(error) bool)` lets a test name logged errors that are not render's, so `canvastest.ExpectReport` expects a `canvas.Report`. Without it, the harness fails a test on any logged error that is not a `render.Report` of a kind the test named, so a canvas test deliberately triggering a canvas report would fail. Logging canvas's reports as warnings was weighed: the harness drops warnings, so no test could see them.
  - `h.RecordNothing()`, called before `Spawn`, puts gfx's recording adapter in its record-nothing mode, through its existing `DisableRecording`, for another plugin's allocation gate. `Frames` then answers nothing. Only rendertest's own tests could turn the mode on, and the recording otherwise keeps every call, which allocates.
  - The binding-declaration format gains the recursive member types (see *Delta to gfx and its backend*), and `cmd/declarebindings` writes them, so the recording adapter answers what the software adapter does.
  - `cmd/declarebindings -variantsonly` declares a shader's `-variant` define sets alone, leaving out its variant with no defines, for a shader that compiles only with defines, as a 2D material's reading its argument does; the declaration then holds `"variantsOnly": true`, and a test compiling it with any other defines fails on it. Found while building [canvas: material arguments](https://github.com/dvoyni/cog/issues/903).
  - `cmd/declarebindings -mount PREFIX=DIRECTORY` mounts another folder under a prefix, as a plugin's read mount does, so a user's 2D material, whose shader includes `cog.canvas/canvas.wgsl`, is declared with canvas's assets folder mounted under `cog.canvas`; `-directory` names the folder mounted at the root, the game's own read mount, so the shaders' paths and their includes read as the game reads them. The tool mounted only the folder it ran in, so the include was not found. Found while writing [canvas: README, guide and AGENTS.md](https://github.com/dvoyni/cog/issues/921).
- **A texture decoded in the background:** `Inventory.AcquireTextureInBackground(path, options)` acquires as `AcquireTexture` does, but leaves a texture it makes to a background decode job of render's own, written before the submit of the first frame after the decode, and `Inventory.TextureDecoded(texture)` answers whether that decode is done, for `Assets.Preload` and `Preloaded`. An `AcquireTexture` of the texture before then has it written in its frame, the texels decoded if the decode is done, so canvas's packing of an image preloaded never reads an empty texture. Found by [canvas/render: a preload's files are decoded serially inside the frame's and the caller's jobs](https://github.com/dvoyni/cog/issues/1143).
- **A window's framebuffer format:** `Inventory.FramebufferFormat(window) (TextureFormat, bool)`, built on gfx's `Device.SurfaceConfiguration`, answers the format the window's surface is configured with, and false for one not configured. canvas took every window as `BGRA8Unorm`, which Android's surfaces do not offer, and encoded a window of an sRGB format twice. Found by [gfx, canvas and the gogpu plugin: a window's framebuffer format is the one its surface offers](https://github.com/dvoyni/cog/issues/1148).
- **Meshes need no change:** mesh files are canvas's, through `MakeBuffer`, `MakeMesh` and `AcquireTemporaryMesh`.
- **Delivery:** each is a change to cog's own gfx, its backend or render, so no fork's `CHANGELOG.md` is touched. At handover each becomes an implementation ticket under the map, blocking the canvas tickets that need it, with render's design and guide updated with its change.

### Delta to gfx and its backend

([canvas: the changes canvas's design asks of render](https://github.com/dvoyni/cog/issues/877))

- **Every reflected member describes its type recursively.**
  - Each member gives its size, its `Members` if it is a struct, and its `ElementCount` and `ElementStride` if it is an array, with the element's own description. A count of 0 means runtime-sized.
  - The binding's top-level type uses the same description, so `array<ObjectData>`, a light list in `array<Light, 16>`, a skin's `array<mat4x4<f32>, 64>` and canvas's instance data are one case.
  - Today a binding lists only its top-level struct's members, so the material argument's check, a member of an element of a runtime array, could not be answered.
- **The backend fills it from naga's IR,** which already holds every struct and array type, so no fork changes.
- **gfx's recording adapter answers it** from the binding declarations, which carry it (see *Delta to render*).
- **What canvas needs of gfx otherwise exists:** `Device.TextureDescriptor`, under render's new call, and the recording adapter's `DisableRecording`, under rendertest's `RecordNothing`.

## Testing Decisions

([canvas: how canvas and the plugins on it are tested on rendertest, with pixel tests](https://github.com/dvoyni/cog/issues/874), [canvas: the per-frame bar, its allocation gate and benchmarks](https://github.com/dvoyni/cog/issues/875))

**Each rule is tested at the cheapest level that shows it.** A test drives canvas the way a plugin does, through the kernel and canvas's parameters, and never calls canvas's internals to stand in for a lifecycle step, as the kernel's test rules say.

- **Plain unit tests of canvas's internal packages,** with no kernel:
  - sorting and the sort key, `OrderOf`, regrouping, batch keys and culling;
  - the camera's fit and pixel-perfect scale, and the conversions;
  - layout, line breaking and markup;
  - the mesh file format and `CalculateBounds`.
- **Recording-adapter tests through rendertest,** in a real kernel, asserting what reached render in render's words:
  - render's command lists per camera order, the passes per camera, and the draws per batch with their instance counts;
  - the pass parameters, the viewport and scissor, and the instance data's bytes;
  - first-use loads, refusals and their reports, and device recovery's fresh start.
- **Pixel tests on wgpu's software adapter,** for what only pixels show:
  - slicing, tiling and crop, and sRGB encoding;
  - premultiplied blending, distance-field profiles and hairlines;
  - pixel-perfect snapping, viewport clears and `FitInscribe`'s bars;
  - a 12 px label, for the owner to judge small text on distance fields.

  A pixel test draws with pages of 256 texels unless its config names a side, since the software adapter draws a page's mips on the CPU, and every first frame draws those of the white texel's page: at the default 2048 they added about a second to each pixel test.

**`plugins/canvas/canvastest`,** exported beside rendertest, serves canvas's own tests and those of the plugins built on canvas, such as the ECS plugin and a UI:
- **A harness.** It wraps rendertest's harness, and spawns canvas after render with render's config and canvas's passed through, the test's plugins after canvas. It forwards `UseSoftwareAdapter` and `RunMain`.
  - It has rendertest's `AddTrack`, so a harness built on it, as ui's is, runs an update beat too ([canvas: what ui needs of it](https://github.com/dvoyni/cog/issues/992)).
- **Recording from the test.** `h.Record(func(list canvas.CommandList))` registers a recording task off `canvas.FrameEvent` for the next `Step`, so a test records a frame without writing a plugin. A body that hands entries to the test stays a closure, as rendertest's harness hands its test the window its open task opened.
- **A reader in canvas's terms.** It reads each camera, its batches and entries, and what it culled, through canvas's frame inspection, beside render's `Inspection`, which shows what reached the GPU. A UI test then asserts its button's sprite and label entries without reading draws.
- **Strict reports.** `canvastest.ExpectReport(kind)` is built on rendertest's `ExpectError`, so a test fails on any report it did not name.
- **One font everywhere.** Text in tests uses the embedded default font set, so shaping is the same on every machine.

**Pixel tests compare probes:** exact texels at chosen points where no filtering reaches, such as a cell's centre or a fill's middle, as render's pixel tests compare exact texels.
- A tolerance of ±2 per channel applies only where a probe must sit in a gradient, such as a distance-field band.
- **Probes hold at any display scale from 1.** A window's pixels per point come from the display it opens on: 1.5 on a Windows display at 150 %, 1 under Linux's X11 and Wayland. So a probe is never placed where one scale's pixel centres happen to fall. Each probe takes one of three forms:
  - a value expected at its pixel's actual centre;
  - a pixel compared with another of the same picture, such as a filtered edge with the middle of its column;
  - a sprite's distance field modelled as `DistanceField` stores it, rounded to a byte at each texel centre.

  A label read as large text stays under `text_minified_texels` field texels a pixel at scale 1.
- There are no golden image files. They would break whenever the software adapter's filtering or an antialiased edge moved by one, and each would need upkeep.

**Binding declarations:** canvas's shaders get theirs from render's `cmd/declarebindings` through `//go:generate`, with `-variant CANVAS_ARGUMENT` for the define set canvas compiles a material with an argument under. canvas's guide gives the line a user's 2D material needs to be tested on the recording adapter, the game's assets folder mounted at the root by `-directory` and canvas's under `cog.canvas` by `-mount`. A missing or stale declaration fails the test, as render's harness already does.

**The per-frame gate and benchmarks,** the method of render's, ecs's and mux's bars:
- **The gate:** zero allocations for a steady frame once warm, checked with `testing.AllocsPerRun(...) == 0` over a whole beat, canvastest's `Step`, after four warm frames, on gfx's recording adapter in its mode that records nothing, turned on with `h.RecordNothing()`. It covers canvas, render, gfx, the kernel and metronome. Its frame holds the steady content *Performance* lists.
  - **Its frame,** drawn by a test plugin's recording tasks, each a command list: sprites in bulk, half of them culled, a sliced one and a tiled one, some switching to a second material every 16 and spread over 16 layers; a sprite and a fill given a material argument; a mesh file's meshes in bulk and one alone; fills, strokes and lines, hairlines, a rounded corner and a clip; a plain and a marked-up run of text, a word of it in a language of its own; per-frame triangles. One camera draws it, or strips of a split window under a UI camera of another order.
  - **Its scenarios:** 16, 1,024 and 16,384 sprites, split among 1, 4 and 16 tasks, through 1, 2 and 4 cameras, with one material in one layer and with the switch over 16 layers.
- **Under `go test -race`** the gate steps its frames for the detector and checks no count, and leaves out its scenarios of 16,384 sprites.
- **With mcp listed,** the gate runs again with nothing called, and must still answer zero, so the agent tool costs a steady frame nothing while no agent calls, the inspection's pending check among what it covers ([mcp: how the broker and its providers are tested, and the check by hand](https://github.com/dvoyni/cog/issues/1090)).
- **Benchmarks** time each entry against the same frame drawn by hand on render: sprites alone, which a test plugin on render writes as canvas's instance data into one temporary buffer and draws through each camera with canvas's default shader, a draw for each run of one material, skipping what canvas does besides.
  - **Operations:** recording, single calls and bulk; the command lists' merge and the sort; culling, batching, the instance data written, and render's command lists recorded; text drawn from the cache; per-frame triangles copied.
  - **Counts:** 1,000, 10,000 and 100,000 sprites; 1, 4 and 16 recording tasks; 1, 2 and 4 cameras; one material against a switch every 16 entries; few layers against many, for the radix sort's passes.
  - **Timed, not gated:** glyph generation at first use, per glyph (Latin at em 48, Han at em 64), and for a frame of 200 new hanzi; an image's first use, its decode, converter and pack; the radix sort's passes as the layers spread.
  - **A first use is timed in a frame of its own,** after an untimed frame that undoes it: an image unloaded, or a font put again and reloaded, which drops its glyphs and layouts. The hanzi are the first 200 of Noto Sans SC's CJK block, from a subset of the font in `testdata/fonts`.
  - **Ten runs** go in the baseline, compared with `benchstat`.

**Concurrency under `go test -race`:** recording tasks run together, and `Assets` is called while canvas draws, so each piece of shared state is tested by breaking the code that guards it, as render's are, most in `concurrency_test.go` through a test plugin whose tasks record, read and write `FontLibrary`, and call `Assets` off render's frame event while canvas opens, sorts and draws:
- parallel command lists recording in one frame, two jobs of one task sharing its list under the list's mutex;
- one image's first draw from two tasks, its path interned once under the image table's mutex and packed once;
- one glyph made from two tasks, under the glyph table's mutex, each character's font found under its set's character mutex, and the jobs' first uses noted under the inspector's mutex;
- one layout cached from two tasks, under the layout cache's mutex, its drawn glyphs kept by compare-and-swap of a copy each job assigns, its last use an atomic;
- an icon registered while text is laid out, which `FontLibrary`'s write lock orders;
- `ImageSize`, `Preload` and `Unload`, `ReloadChanged`, and `MakeMaterial` and `ReleaseMaterial` called from tasks while canvas draws, under the file table's and the material table's mutexes, the font reload request an atomic;
- converted images preloaded, asked after with `Preloaded` and unloaded while canvas's decode and conversion jobs decode and convert them and the frame draws them, each file's decode and each frame's conversion under the file table's mutex, the count of the decodes not yet scheduled an atomic;
- malformed markup drawn from two tasks, each string noted once under its mutex;
- an entry recorded as canvas opens or sorts the frame, refused or recorded by the recording flag, an atomic;
- `RequestInspection` called while canvas draws, the pending request an atomic.

The whole suite runs under the detector, pixel tests included, canvastest waiting render's `rendertest.Timeout`, ten times as long under it.

**The agent tool is tested without the broker** ([mcp: how the broker and its providers are tested, and the check by hand](https://github.com/dvoyni/cog/issues/1090)): `plugins/mcp/capability`'s test helper finds the capability canvas bound in a canvastest kernel by its plugin and name and calls it with a request, headless, with no SDK or client in canvas's tests. mcp's broker and its end-to-end test, in `plugins/mcp/cmd/mcpcheck`, cover the rest.

**Prior art:**
- render's tests on rendertest's harness and the recording adapter, and its pixel tests on the software adapter;
- render's, ecs's and mux's allocation gates and baselines.

## Out of Scope

- **Plugins on canvas, with maps of their own:**
  - UI layout and widgets, as v1's ui sat on v1's canvas;
  - the ECS plugin of sprite and text components and the systems that record them, which canvas's API is shaped for.
- **Built on canvas by its users:** tilemaps, flipbook playback, a camera's following, smoothing, limits and shake, parallax, parenting, and drawing at the art's resolution through a render texture.
- **Ruled out by [canvas: the feature list, where 2D ends and its users begin, and its name](https://github.com/dvoyni/cog/issues/864):**
  - 2D lighting, which 2D materials leave room for a user to build;
  - bloom and post effects; a glow is a distance-field material;
  - particles;
  - sprites and text placed in a 3D world, though a camera taking any view-projection matrix keeps that door open;
  - non-rectangular masks.
- **Ruled out by [canvas: what a 2D material is, and how a distance-field outline is one](https://github.com/dvoyni/cog/issues/865):** blend modes that read the target (overlay, soft light, dodge, burn, hue and colour). Fixed blending cannot do them; a user builds them on render to texture.
- **Kept in [Improvement plans, by plugin](https://github.com/dvoyni/cog/issues/872),** each with the reasons of the design that left it out:
  - from [canvas: fonts and text, from glyph representation to layout](https://github.com/dvoyni/cog/issues/868): MTSDF glyphs, justification, truncation with an ellipsis, colour glyphs, a font set and a size per span, underline and strikethrough, vertical writing, and OpenType features per run, such as tabular figures for a timer;
  - from [canvas: the 2D camera, its projection, viewport modes and several cameras](https://github.com/dvoyni/cog/issues/869): snapping a non-pixel-art UI to framebuffer pixels at a fractional DPI;
  - from [canvas: the per-frame bar, its allocation gate and benchmarks](https://github.com/dvoyni/cog/issues/875): spreading glyph generation across frames;
  - from [canvas: what v1 offered that v2's design lacks](https://github.com/dvoyni/cog/issues/878): hinted bitmap glyphs for small text.
- **Designed for, built later:** the atlas's compaction; sidecar formats such as Aseprite's or TexturePacker's, with per-frame pivots; a one-pixel outline on a pixel font.
- **Another plugin's question:** whether render loads mesh files by path, with its loader's sharing and reload, is the 3D plugin's.
- **Not canvas's:** 3D, drawbridge's and scene's.

## Further Notes

- **Research behind the design**, in `docs/research`:
  - [glyphs as bitmaps, SDF, MSDF or MTSDF, and shaping in Go](research/glyphs.md);
  - [run-time atlas packing, and how engines auto-atlas](research/atlases.md);
  - [how Unity, Godot and Bevy shape 2D materials, sprites, cameras and batching](research/prior-art.md);
  - and v1's inventory and lessons in [render's v1 findings](../../render/docs/research/v1-renderers.md), §2.4 and §4.
- **The call shapes** were judged on a prototype whose game drew split screen, a minimap, a UI and a pixel-perfect camera, with a toy tilemap and a toy button on canvas alone. It was deleted once canvas was built; the resolution of [canvas prototype: the calls a user makes to draw one 2D frame](https://github.com/dvoyni/cog/issues/871) keeps its verdict and the spelling of every call.
- **Names avoid other contexts' terms:**
  - render owns *Draw*, *Order*, *Command list*, *Frame*, *Material*, *Mesh*, *Pass* and *Inventory*;
  - the kernel owns *Batch*;
  - ecs owns *Shadow* and *Transient*;
  - mux owns *View*, *Depth*, *Sample*, *Weight* and *Model*;
  - drawbridge will own a 3D *Camera*.

  canvas's glossary qualifies its terms where they would collide: what a frame records is an *entry*, not a draw; a *2D material* is not a render material; a *mesh* is canvas's entry, which draws a *mesh file*. Its *mark* was renamed *entry*, and its *canvas list* *draw list*, then *command list*; the closed tickets keep the words they were written in.
