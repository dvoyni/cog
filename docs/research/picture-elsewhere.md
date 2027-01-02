# The camera's picture in other engines

Research for [the camera's picture: how other engines hold HDR, several samples, extra outputs, a game's own post effects, tone mapping and bloom](https://github.com/dvoyni/cog/issues/2549), part of [the map of HDR and multisampling](https://github.com/dvoyni/cog/issues/2120), read in January 2027. It decides nothing. The last column of [the table it ends in](#the-table) is a proposal, since the owner decides.

How to read it:

- Every claim has a link to an engine's own docs, source, tracker or forum. Source is linked at the commit listed under [Sources](#sources).
- **Inferred** marks what I concluded from what I read. **Second-hand** marks another's word about a source I could not read. **Not confirmed** and **not read** mark what I could not check.
- What users say in a tracker or on a forum is called so. It is not a fact about the engine.
- Unreal's source is not public, so Unreal comes from its docs, its list of console variables and its forum.
- The numbers about curves and edges are my own arithmetic over the formulas, and for Blender over the table of colours Blender ships. No engine was run.
- Words: the picture a camera draws into is the **camera picture**, what it holds beside colour and depth is an **extra output**, and a **post effect** is drawn over it. The engines call these render target, MRT or G-buffer, and pass or effect.
- Colours are written as 8-bit sRGB, 0 to 255. "Light of 1" is a white surface fully lit, as in the map.

## Short answers

1. **Who holds it.** Three schools. The camera: Bevy, PlayCanvas and partly Unity. A shared asset or volumes in the world: Unity, Unreal and Godot. The renderer or the scene: three.js and Babylon.js. Light beyond white is kept by default in URP, Unreal, Godot's 3D and three.js's new renderer, not in Bevy, PlayCanvas and three.js's old one. Several samples are off by default in all but Bevy, which takes 4. HDR, samples and scale are separate settings everywhere. Scale is 1 and leaves the UI sharp.
2. **Cameras that share a picture.** Only URP has a stack made for it: its cameras share one picture and one tone mapping, at the last camera. Bevy shares a picture between cameras whose settings match, and breaks when they do not. Godot and PlayCanvas give each camera its own. Unreal and URP can also draw a weapon **inside the world's own camera**, with another field of view, and no second one. An upper camera clears depth by default everywhere it can be chosen.
3. **A game's own post effect.** A material in Unity and Unreal, the two most used. A shader with numbers in Babylon.js, Bevy and PlayCanvas. Three different ways in Godot, none good, and its most wanted change here is a material (140 votes). It reads colour always, depth nearly always, normals where the engine was asked for them. Order is a few named places, before or after tone mapping, then a number or a list. Hard everywhere: an effect of several steps.
4. **Extra outputs.** Only three.js lets a game name its own and write them from any material. PlayCanvas allows it by hand. Babylon.js, Unity, Unreal and Bevy have fixed kinds. Godot has none, and 67 votes for them. Blended things: three.js does not blend extra outputs unless told, so a see-through surface overwrites them.
5. **Tone mapping.** On by default in Unreal (a film curve like ACES) and Bevy (TonyMcMapface), off in the other five. Exposure always goes before the curve. **Blender shows AgX by default.** Godot's version of AgX is the one to take: it follows Blender's greys within 8 levels of 255, is about 35 lines of WGSL, needs no table, and is MIT. Khronos PBR Neutral keeps colours of lit products, but darkens unlit ones. Any curve with a soft top shows white lit to 1 below 255: AgX at about 200.
6. **Bloom.** Newer defaults take a share of everything with no threshold: Unreal, Bevy, PlayCanvas and three.js. URP 0.9, Babylon.js 0.9 and Godot 1.0 keep a threshold. Only Unreal has it on by default.
7. **Smooth edges with HDR.** The fault is real and known, and **no engine cures it by default**. One bright sample of four turns the whole pixel white. The cure is to average samples weighted by 1 / (1 + brightness). Filament has it as an option that is off, PlayCanvas uses it in other places. Cut-out materials get smooth edges by themselves only in URP; Godot, Bevy, three.js and PlayCanvas make it a choice of the material.

## Across the engines

Defaults. "–" is where there is none.

| | URP | Unreal | Godot 4 | Bevy | three.js | Babylon.js | PlayCanvas |
|---|---|---|---|---|---|---|---|
| Who holds it | asset, camera may say no | project, volumes | viewport, environment | camera | renderer | scene, or a pipeline on cameras | camera |
| Keeps light beyond 1 | yes | yes | yes in 3D | no | new renderer yes, old no | in its pipeline | with `CameraFrame` |
| Format | RG11B10, or RGBA16F | RGBA16F | RGBA16F; Mobile RGB10A2 | RGBA16F | RGBA16F | half float | RG11B10 first |
| Samples | 1 | TSR, no MSAA | 1 | **4** | 1 | canvas's own; pipeline 1 | 1 |
| Scale | 1 | 1 or the upscaler's | 1 | 1 | pixel ratio | 1 | 1 |
| Tone mapping | none | **film curve** | linear | **TonyMcMapface** | none | off | linear |
| Exposure | stops | stops, **automatic on** | × | EV100 | × | × | × |
| AgX | trunk only | – | yes | older, with a table | yes | – | yes |
| PBR Neutral | – | – | – | yes | yes | yes | yes |
| Bloom | intensity 0 | **on** | off | not added | not added | off | intensity 0 |
| Bloom's threshold | 0.9 | −1, all | 1.0 | 0, all | 0, all | 0.9 | 0, all |
| Own post effect | material | material | quad, canvas or compute | shader and numbers | shader or nodes | shader | shader text |
| Own extra outputs | own pass | – | – | – | **by name** | – | by hand |
| Cut-outs smooth by themselves | **yes**, with MSAA | yes, in forward | material's choice | material's choice | material's choice | nothing found | material's choice |

The links are in the sections below.

## 1. Who holds it

### Unity URP

- The **pipeline asset**, one for the project or for each quality level, has [HDR on, MSAA off, scale 1, and no copies of depth or colour](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Runtime/Data/UniversalRenderPipelineAsset.cs#L465-L474).
- HDR is [11, 11 and 10 bits with no alpha, or 16-bit floats](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Runtime/UniversalRenderPipelineCore.cs#L1526-L1541) where more is asked.
- A camera may [turn HDR and MSAA off for itself](https://docs.unity3d.com/6000.3/Documentation/Manual/urp/camera-component-reference.html). Its post effects are [off by default](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Runtime/UniversalAdditionalCameraData.cs#L499), which the docs make a first step of every guide.
- The effects' numbers are in **volumes**, boxes in the world or global, which [blend as the camera moves](https://docs.unity3d.com/6000.3/Documentation/Manual/urp/volumes.html).
- Scale ["only scales the game rendering"](https://docs.unity3d.com/6000.3/Documentation/Manual/urp/universalrp-asset.html), and UI stays at the screen's size.

### Unreal

- The project, by its settings, and **post process volumes**. A volume may be [endless, or have a priority and a width over which it blends](https://dev.epicgames.com/documentation/en-us/unreal-engine/post-process-effects-in-unreal-engine). A camera has the same settings of its own.
- HDR is [16-bit floats by default](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-console-variables-reference) (`r.SceneColorFormat` 4), and on phones too (`r.MobileHDR` 1).
- Edges are smoothed over time by default. MSAA is [only in the forward renderer](https://dev.epicgames.com/documentation/en-us/unreal-engine/forward-shading-renderer-in-unreal-engine), which a project opts into, since [a deferred one would need too much space](https://dev.epicgames.com/documentation/en-us/unreal-engine/mobile-rendering-and-shading-modes-for-unreal-engine).

### Godot

- Samples and scale are the [viewport's](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/Viewport.xml#L381): MSAA off, scale 1. Tone mapping and glow are in an [`Environment`](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/resources/environment.h#L116-L120), one for the world or one on a camera.
- 3D always keeps light beyond 1, and no setting says otherwise: [16-bit floats in Forward+](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/servers/rendering/renderer_rd/renderer_scene_render_rd.cpp#L1166). The Mobile renderer packs into [10 bits](https://github.com/godotengine/godot-docs/blob/4b5219c85ad279a3d6a86a7ba95b308c9f686c93/tutorials/rendering/renderers.rst#L356-L359), which hold [light to 2 and no more](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/Environment.xml#L148). **This differs from the map**, the same on every device.

### Bevy

- All on the **camera**, a component each: [`Hdr`, a mark, absent by default](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_camera/src/components.rs#L83-L91), [`Msaa`, 4 by default](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_render/src/view/mod.rs#L234-L262), [`Tonemapping`](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_render/src/view/mod.rs#L291-L344) and `Bloom`.
- Without `Hdr` each material's shader does the tone mapping as it draws, and no second picture is needed. Code of a game's own that draws without calling it is left unmapped, so a recent change lets a camera [ask for tone mapping as a pass of its own](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_camera/src/components.rs#L93-L102).

### three.js and Babylon.js

- three.js: the **renderer**. [No tone mapping, exposure 1](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/src/renderers/common/Renderer.js#L272-L280). The WebGPU renderer [draws into half floats by default](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/src/renderers/common/Renderer.js#L149), with [4 samples where smoothing is asked, and smoothing is off](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/src/renderers/common/Renderer.js#L145-L147). The old WebGL one tone maps in each material.
- Babylon.js: the **scene** holds [exposure, contrast and a curve, off by default](https://github.com/BabylonJS/Babylon.js/blob/5ea8ffcd4f4dedbffd2ddadb8a4717a171aba718/packages/dev/core/src/Materials/imageProcessingConfiguration.pure.ts#L150-L190). Materials apply it, until a [`DefaultRenderingPipeline`](https://github.com/BabylonJS/Documentation/blob/a1ad1bebf1fca6659d6b55cc35cd285c649d727f/content/features/featuresDeepDive/postProcesses/defaultRenderingPipeline.md) is attached to cameras; then it is done once, at the end. That pipeline has [1 sample](https://github.com/BabylonJS/Babylon.js/blob/5ea8ffcd4f4dedbffd2ddadb8a4717a171aba718/packages/dev/core/src/PostProcesses/RenderPipeline/Pipelines/defaultRenderingPipeline.pure.ts#L332), so turning it on loses the smoothing the canvas had.

### PlayCanvas

The nearest to what the map settled. A camera draws straight to the screen until it is given a [`CameraFrame`](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/extras/render-passes/camera-frame.js#L38-L60): a list of formats to try in order, scale 1, samples 1, a curve, bloom and more. All are set each on its own. Its authors want to make it [the only way to draw](https://github.com/playcanvas/engine/issues/10113), and give two reasons that fit cog: tone mapping in two places behaves in two ways, and "adding a single effect switches a camera to a different pipeline". What stops them is the cost on cheap phones of drawing into a texture first.

## 2. Cameras that share a picture

- **URP** has base cameras and overlay cameras. Overlays [draw into the base's picture](https://docs.unity3d.com/6000.3/Documentation/Manual/urp/cameras/camera-stacking-concepts.html), one after another. An overlay [clears depth by default](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Runtime/UniversalAdditionalCameraData.cs#L504), so a weapon never sinks into a wall. The docs advise post effects [only on the last camera of the stack](https://docs.unity3d.com/6000.3/Documentation/Manual/urp/cameras/camera-stacking-concepts.html), so they run once over everything, weapon and UI alike. An effect on a camera below would be seen by the ones above, and run again. Every camera costs [a whole round of culling and passes](https://docs.unity3d.com/6000.3/Documentation/Manual/urp/cameras-multiple.html).
- **URP, without a second camera**: a renderer feature draws some layers again with [another field of view](https://docs.unity3d.com/6000.3/Documentation/Manual/urp/renderer-features/renderer-feature-render-objects.html), into the same picture and depth.
- **Unreal** has [first-person rendering](https://dev.epicgames.com/documentation/en-us/unreal-engine/first-person-rendering): a part is marked as first person, and the one camera squeezes it towards itself and gives it a field of view of its own. So it shares the picture, the light, the bloom and the tone mapping. It cannot throw a shadow on the world as it is drawn, so a second copy does.
- **Bevy** keeps one picture for cameras with [the same target, format and samples](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_render/src/view/mod.rs#L1402-L1540). Depth is [cleared by default, or kept](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_camera/src/components.rs#L55-L72). Where several samples are asked, the colour drawn before is [drawn back into the sampled picture](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_camera/src/clear_color.rs#L25-L39) first. How a camera's picture reaches the target is [a setting: blended, cleared first, or not at all](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_camera/src/camera.rs#L863-L893). Its [weapon example](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/examples/camera/first_person_view_model.rs) uses two cameras.
- **Godot** has one 3D camera for each viewport. Split screen, a minimap or a picture of another camera is [a viewport of its own](https://github.com/godotengine/godot-docs/blob/4b5219c85ad279a3d6a86a7ba95b308c9f686c93/tutorials/rendering/viewports.rst), with its own picture, samples and effects, shown as a texture. Nothing of depth is shared (**inferred**).
- **PlayCanvas**: cameras draw in order of priority into parts of the screen, each [running its effects on its own](https://github.com/playcanvas/developer-site/blob/ea518d9b7a61afc5292c17b805fcea5ca8892c5e/docs/user-manual/graphics/cameras/multiple-cameras.md#L102), "so effects on split-screen views multiply their GPU cost". It plans that a camera stacked on another [draws into the same target with no picture of its own](https://github.com/playcanvas/engine/issues/10113).
- **three.js**: the game calls the renderer for [each part of the screen](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/examples/webgl_multiple_views.html#L268), and nothing is shared unless it says so.
- **Split screen** is a part of the target for each camera in all of them. Effects then work per part, so bloom must be sized by the part and must not read beyond its edge.

## 3. A game's own post effect

| | Written as | Reads | Where it runs | Numbers in play | Several steps |
|---|---|---|---|---|---|
| URP | material, by shader or graph, in a Full Screen Pass feature | `_BlitTexture`, `_CameraDepthTexture`, `_CameraNormalsTexture`, `_CameraOpaqueTexture` | before transparents, before post effects, after them (default) | the material, or a volume of one's own in C# | C# over the render graph |
| Unreal | material, domain Post Process | SceneTexture: PostProcessInput0, depth, normals | before translucency, before or after tone mapping, in place of it | material instances, blended by volumes | further textures by name |
| Godot, canvas | shader on a full rectangle | `hint_screen_texture` | after tone mapping | shader parameters | stacked nodes |
| Godot, quad | shader on a mesh before the camera | also `hint_depth_texture`, `hint_normal_roughness_texture` | among transparent things | shader parameters | no |
| Godot, compositor | compute code | `render_buffers` by name | five places, all before glow and tone mapping | own code | own code |
| Bevy | fragment shader and a struct on the camera | the picture alone | by order of systems, before tone mapping | fields of the struct | own render code |
| three.js, old | shader and numbers in a pass | `tDiffuse` | order of the list | uniforms | a pass class |
| three.js, new | nodes | any output by name | place in the expression | uniforms | nodes |
| Babylon.js | fragment shader | `textureSampler` | order attached | `onApply` callback | several in a pipeline |
| PlayCanvas | `apply<Id>` in WGSL and GLSL | colour; asks for depth, half-size colour | four slots: scene, HDR, LDR, output | fields, then `update()` | passes at named stages |

### What is good

- **A material is the friendliest.** Unity's guide for an effect [needs no code](https://docs.unity3d.com/6000.3/Documentation/Manual/urp/post-processing/post-processing-custom-effect-low-code.html). Unreal's [needs none either](https://dev.epicgames.com/documentation/en-us/unreal-engine/post-process-materials-in-unreal-engine), and a fade between two looks is a blend of two instances of one material. In Godot the wish for [a post effect that is a material](https://github.com/godotengine/godot-proposals/issues/7849) has 140 votes, the most of all I found here.
- **Asking for what it reads.** A Unity feature [names its needs](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Runtime/RendererFeatures/FullScreenPassRendererFeature.cs#L52), depth, normals, colour or motion, and the engine makes only those. PlayCanvas effects [do the same](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/extras/render-passes/camera-frame-effect.js#L132-L148).
- **One pass for several.** PlayCanvas puts all effects that touch one pixel at a time [into one shader](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/extras/render-passes/camera-frame-effect.js#L117-L132), at [four slots](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/extras/render-passes/constants.js#L27-L63). Unity and Godot fuse their own bloom, grading, tone mapping and dither the same way, but not a game's.

### What is hard

- **Steps.** Nobody lets a material say "down the chain, then up". Every engine falls back to code for it, or to hand-named textures: Unreal's [user scene textures](https://dev.epicgames.com/documentation/en-us/unreal-engine/post-process-materials-in-unreal-engine), written by one material and read by the next. So the map's declared steps are new, not copied.
- **Unity's feature costs two passes**: it [copies colour first, then draws](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Runtime/RendererFeatures/FullScreenPassRendererFeature.cs). cog's two swapped textures avoid that. It also sits on the renderer, shared by cameras, and not on one camera.
- **Order left unsaid.** In Bevy 0.19 and later an effect placed beside tone mapping with no order [races it](https://github.com/bevyengine/bevy/issues/24839), and [its own simple way does too](https://github.com/bevyengine/bevy/issues/27196): grey or flickering frames with no error. A list, as the map has, cannot do that.
- **Godot's three ways** differ in what they can see. The easy one [has no depth or normals](https://github.com/godotengine/godot-docs/blob/4b5219c85ad279a3d6a86a7ba95b308c9f686c93/tutorials/shaders/custom_postprocessing.rst#L45-L51). The quad one needs [a trick so that it is not culled](https://github.com/godotengine/godot-docs/blob/4b5219c85ad279a3d6a86a7ba95b308c9f686c93/tutorials/shaders/advanced_postprocessing.rst). Normals exist [in Forward+ alone](https://github.com/godotengine/godot-docs/blob/4b5219c85ad279a3d6a86a7ba95b308c9f686c93/tutorials/shaders/screen-reading_shaders.rst#L174). A game cannot put a curve of its own [between glow and tone mapping](https://github.com/godotengine/godot-proposals/issues/13115).
- **Colours after tone mapping.** A Unreal material placed before the curve has its own colours changed by it. Epic's page says there is ["no easy solution"](https://dev.epicgames.com/documentation/en-us/unreal-engine/post-process-materials-in-unreal-engine). So an outline of an exact colour belongs after the curve.

## 4. Extra outputs

- **three.js, the new renderer**, is the one to learn from. A pass is told [`mrt({ output, normal: normalView })`](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/examples/webgpu_postprocessing_bloom_selective.html): names, and what every material writes there unless it says otherwise. A material [says otherwise by name](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/examples/webgpu_postprocessing_bloom_selective.html), for instance to glow. Each name has [its own clear colour](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/src/nodes/core/MRTNode.js#L105-L116) and [its own blending, which is none unless set](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/src/nodes/core/MRTNode.js#L84-L100).
- **PlayCanvas**: a game makes a target of several textures, and [replaces the piece of shader that writes outputs](https://github.com/playcanvas/developer-site/blob/ea518d9b7a61afc5292c17b805fcea5ca8892c5e/docs/user-manual/graphics/advanced-rendering/multiple-render-targets.md#L82-L113) in a material for a named pass, writing `output.color1`. All share [one blending and one write mask](https://github.com/playcanvas/developer-site/blob/ea518d9b7a61afc5292c17b805fcea5ca8892c5e/docs/user-manual/graphics/advanced-rendering/multiple-render-targets.md#L14) unless the device can do more.
- **Babylon.js**: [fixed kinds](https://github.com/BabylonJS/Babylon.js/blob/5ea8ffcd4f4dedbffd2ddadb8a4717a171aba718/packages/dev/core/src/Rendering/geometryBufferRenderer.pure.ts#L154-L203): depth, normal, position, velocity, reflectivity, object id and a few more.
- **URP**: only its own. With rendering layers on, its shaders [write a second output](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Shaders/LitForwardPass.hlsl#L265). Normals come from **another drawing of the scene**, a [pass before it](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/ShaderLibrary/DeclareNormalsTexture.hlsl#L7). A game's own output needs its own pass in C#.
- **Bevy**: [depth, normals and motion](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_core_pipeline/src/prepass/mod.rs#L65-L97), by a pass before the main one. No way found to add another (**inferred**).
- **Unreal**: fixed G-buffer, and one spare that games use for everything: [custom depth with a stencil number](https://dev.epicgames.com/documentation/en-us/unreal-engine/post-process-materials-in-unreal-engine) for each object, which is how outlines are made.
- **Godot**: none. [67 votes](https://github.com/godotengine/godot-proposals/issues/495), and [a proposal of December 2026](https://github.com/godotengine/godot-proposals/issues/15852) with fixed names from `CUSTOM_COLOR0` to `3`: a shader that does not write one leaves it alone by a write mask, each has its own blending, and writing one that is not there does nothing.

### Blended things

With no blending a see-through surface **overwrites** the output where it stands, even where it is nearly clear. That is three.js's default (**inferred** from its code). With the picture's own blending the output is mixed by alpha, which spoils an object's number and bends a normal. With a write mask the output keeps what lies behind. Godot's proposal lets a shader choose. The map has one sure rule, that a shader which does not know the name leaves it alone; **a mask is how that is done**, and it serves blended things too, if they do not write.

Averaging samples is the same trap. A normal averaged over four samples is shorter and still useful. An object's number averaged is another object's number. An output that holds numbers must take one sample, not the mean.

## 5. Tone mapping

### Who offers what

- **URP**: [none by default, Neutral, ACES](https://docs.unity3d.com/6000.3/Documentation/Manual/urp/post-processing-tonemapping.html), and in the newest source AgX.
- **Unreal**: [one film curve, like ACES](https://dev.epicgames.com/documentation/en-us/unreal-engine/color-grading-and-the-filmic-tonemapper-in-unreal-engine), shaped by slope, toe and shoulder, with ["Tone Curve Amount"](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/PostProcessSettings) to turn it down to nothing.
- **Godot**: [linear by default](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/resources/environment.h#L116-L120), Reinhard, Filmic, ACES, AgX.
- **Bevy**: [TonyMcMapface by default](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_render/src/view/mod.rs#L291-L344), none, two of Reinhard, ACES, AgX, Somewhat Boring, Blender's Filmic, PBR Neutral. Each has a line saying what it does to bright colours, which is the best help of this kind I read.
- **three.js**: [none by default](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/src/renderers/common/Renderer.js#L272-L280), linear, Reinhard, Cineon, ACES, AgX, Neutral, custom.
- **Babylon.js**: [off by default](https://github.com/BabylonJS/Babylon.js/blob/5ea8ffcd4f4dedbffd2ddadb8a4717a171aba718/packages/dev/core/src/Materials/imageProcessingConfiguration.pure.ts#L28-L40), its standard, ACES, Neutral.
- **PlayCanvas**: [linear by default](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/scene/constants.js#L650-L716), filmic, Hejl, two of ACES, Neutral, AgX, AgX punchy.

### Exposure

It always multiplies the light before the curve. Unity gives it [in stops, after bloom is mixed in](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Shaders/PostProcessing/Common.hlsl#L123-L126), so that it does not change what blooms. Unreal gives [a compensation in stops](https://dev.epicgames.com/documentation/en-us/unreal-engine/auto-exposure-in-unreal-engine) over an automatic exposure that is [on by default](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-console-variables-reference). Blender's is [in stops](https://docs.blender.org/manual/en/latest/render/color_management/displays_views.html). Godot, three.js, Babylon.js and PlayCanvas multiply by a number, 1 by default. Bevy counts [like a camera, in EV100](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_camera/src/camera.rs#L236-L256), with one constant made to match Blender.

Godot [applies exposure before bloom's threshold](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/servers/rendering/renderer_rd/shaders/effects/copy.glsl#L196-L200), so brightening the picture makes more things glow. PlayCanvas [applies it after](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/extras/effects/bloom/bloom-effect.js#L53-L55), so a threshold must follow how the level is lit. With no threshold the order does not matter, since a share of everything is a multiple too.

### What Blender shows by default

**AgX**, in every [new scene](https://github.com/blender/blender/blob/c35d17966fd05539ba55575f70ab0ab8902bbff1/source/blender/blenkernel/intern/scene.cc#L275). Its manual offers [Standard, AgX, Filmic, which it calls superseded, and Khronos PBR Neutral](https://docs.blender.org/manual/en/latest/render/color_management/displays_views.html). "Standard" changes nothing but cuts at 1.

So a level lit in Blender looks alike only if the game uses AgX too, or its artist sets Blender to Standard and the game uses no curve. Blender does not compute it: it reads [a table](https://github.com/blender/blender/blob/c35d17966fd05539ba55575f70ab0ab8902bbff1/release/datafiles/colormanagement/config.ocio) of 57 × 57 × 57 colours, made by [a script](https://github.com/EaryChow/AgX_LUT_Gen/blob/8485072ffe81d67be10b87dd7e2dc2e73e1d9d3a/AgXBasesRGB.py) with two matrices, a curve and some mending of hues. There is no formula to copy that gives the same colours exactly.

### What each curve does

All at exposure 0. "White" is light of 1. "Grey 0.18" comes in as 118. "Fire" is light of (8, 2, 0.2). The brand red, `#E4002B`, is 228, 0, 43, and the green, `#2E8B57`, is 46, 139, 87. Both are unlit, as a picture or a UI would be.

| Curve | Grey 0.18 | White | 4 × white | Brand red | Green | Red of 8 | Blue of 8 | Fire |
|---|---|---|---|---|---|---|---|---|
| None, cut at 1 | 118 | 255 | 255 | 228, 0, 43 | 46, 139, 87 | 255, 0, 0 | 0, 0, 255 | 255, 255, 124 |
| Reinhard | 109 | 188 | 231 | 176, 0, 42 | 45, 125, 83 | 242, 0, 0 | 0, 0, 242 | 242, 213, 113 |
| Babylon.js standard | 118 | 213 | 254 | 200, 0, 45 | 48, 136, 89 | 255, 0, 0 | 0, 0, 255 | 255, 242, 123 |
| Unity Neutral | 118 | 208 | 255 | 196, 0, 45 | 48, 137, 89 | 255, 0, 0 | 0, 0, 255 | 255, 236, 123 |
| PBR Neutral | 105 | 240 | 253 | **228, 0, 43** | 15, 133, 76 | 254, 189, 189 | 189, 189, 254 | 254, 207, 190 |
| ACES, Hill | 91 | 206 | 245 | 196, 0, 24 | 0, 114, 60 | 255, 169, 98 | 161, 50, 255 | 255, 235, 178 |
| ACES, Hill ÷ 0.6 | 127 | 226 | 250 | 235, 0, 40 | 32, 152, 90 | 255, 202, 138 | 204, 85, 255 | 255, 244, 208 |
| ACES, Narkowicz | 141 | 232 | 252 | 224, 0, 31 | 35, 167, 96 | 255, 0, 0 | 0, 0, 255 | 255, 245, 149 |
| AgX, polynomial | 128 | 202 | 239 | 209, 80, 77 | 78, 142, 101 | 255, 195, 176 | 168, 197, 255 | 255, 228, 197 |
| AgX, Godot's | 118 | 203 | 239 | 208, 48, 45 | 54, 134, 86 | 255, 196, 173 | 166, 198, 255 | 255, 229, 198 |
| AgX, Unity's | 118 | 201 | 239 | 206, 52, 50 | 58, 133, 87 | 255, 194, 171 | 164, 196, 255 | 255, 228, 196 |
| **Blender's AgX** | 118 | **197** | 233 | 206, 45, 46 | 43, 134, 86 | 255, 181, 171 | 169, 187, 254 | 254, 214, 192 |

Read it so:

- **Bright colours.** Curves applied to red, green and blue apart keep a red light of 8 pure red: no curve, Reinhard, Hejl, Narkowicz, Unity Neutral, Babylon.js. It reads as paint and not as light. AgX and PBR Neutral go to white through the same hue. ACES by Hill goes to white but **bends the hue**: red to orange, blue to violet.
- **White.** Light of 1 comes out near 200 in AgX and 240 in PBR Neutral. So a white page lit to 1 is grey beside a white UI. It is the price of showing what is brighter.
- **Exact colours.** None of the soft curves keeps them all. UI must be drawn after the curve.

How far each is from Blender's, over 1000 colours from 0 to 8, in levels of 255 of the worst channel:

| Curve | Mean | 95 % are within | Worst |
|---|---|---|---|
| AgX, Unity's numbers | 8.9 | 16 | 21 |
| AgX, Godot's | 9.7 | 17 | 20 |
| AgX, polynomial, ended at power 2.4 | 8.9 | 19 | 47 |
| AgX, polynomial, as published | 13.7 | 30 | 56 |
| PBR Neutral | 31.9 | 79 | 118 |
| ACES, Hill ÷ 0.6 | 35.6 | 82 | 129 |
| None | 83.4 | 186 | 219 |

The common small AgX, in three.js, PlayCanvas and Filament, is **lighter in the darks** than Blender: light of 0.05 is 70 and in Blender 58, where Godot's is 58. The reason is one number (**inferred**): Blender's table is stored at power 2.4 and the small version opens it at 2.2.

### The formulas

**AgX, Godot's.** The [shader](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/servers/rendering/renderer_rd/shaders/effects/tonemap.glsl#L146-L228) and [its four numbers](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/servers/rendering/storage/environment_storage.cpp#L314-L341), which the CPU makes. MIT; the curve is [by Allen Pestaluky](https://allenwp.com/blog/2025/05/29/allenwp-tonemapping-curve/), also MIT, both with attribution. About 35 lines of WGSL with its two matrices. For a contrast `c` of 1.25 and a white `h` of 16.29:

```text
m = 0.18
a = (1/m - 1) * m^c                         toe
k = c * m^(c-1) * a / (m^c + a)^2           slope at m
w = (h - m)^2 / (1 - m) * k

colour = inset * max(colour, 0)
below m:  y = x^c / (x^c + a)
above m:  s = x - m;  y = m + k*s * (1 + s/w) / (1 + k*s / (1 - m))
colour = outset * min(y, 1)
```

`inset` and `outset` are constants in the shader. The result may fall a little below 0 and is cut. Unity's [is the same](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.core/ShaderLibrary/Color.hlsl#L789-L864) with a contrast of 1.193, a hair nearer Blender, but its licence does not let code be copied. The one number is no code.

**AgX, polynomial.** [three.js](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/src/renderers/shaders/ShaderChunk/tonemapping_pars_fragment.glsl.js#L93-L165), MIT, and in WGSL [PlayCanvas](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/scene/shader-lib/wgsl/chunks/common/frag/tonemapping/tonemappingAgx.js), MIT, about 45 lines. A matrix, the base-2 logarithm from −12.47 to 4.03 brought to 0 to 1, a curve of the 6th order, a matrix, power 2.2. It is [from iolite's article](https://github.com/mrdoob/three.js/issues/27362), which I could not reach, so its own licence is **not confirmed**. Filament has [the 7th order](https://github.com/google/filament/blob/5c17d0061eff010ee986c20237ee2d9d57363766/filament/src/ToneMapper.cpp#L763). Looks such as "punchy" are a power and a saturation more.

**Khronos PBR Neutral.** [Code](https://github.com/KhronosGroup/ToneMapping/blob/180b1a7bddec33f73fe41712a2963cc3ad8e5547/PBR_Neutral/pbrNeutral.glsl) and [specification](https://github.com/KhronosGroup/ToneMapping/blob/180b1a7bddec33f73fe41712a2963cc3ad8e5547/PBR_Neutral/README.md), Apache 2.0. In WGSL in [Babylon.js](https://github.com/BabylonJS/Babylon.js/blob/5ea8ffcd4f4dedbffd2ddadb8a4717a171aba718/packages/dev/core/src/ShadersWGSL/ShadersInclude/imageProcessingFunctions.fx) and [PlayCanvas](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/scene/shader-lib/wgsl/chunks/common/frag/tonemapping/tonemappingNeutral.js), about 20 lines:

```text
x = min(r, g, b);  f = x < 0.08 ? x - 6.25*x*x : 0.04
colour = colour - f;  p = max(r, g, b)
if p < 0.76: return colour
n = 1 - 0.0576 / (p + 0.24 - 0.76)
g = 1 - 1 / (0.15 * (p - n) + 1)
return mix(colour * n / p, n, g)
```

It is made to show a product in its own colours. The 0.04 it takes away is the white shine a plastic surface adds to its paint. So paint **lit** by white light comes out exact, up to sRGB 231, and a colour that was never lit comes out darker: the green above goes from 46, 139, 87 to 15, 133, 76. It keeps hues and can be undone. Bevy's own note calls it [not really neutral](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_render/src/view/mod.rs#L291-L344), since dark greys are crushed.

**ACES.**
- Hill's fit: two matrices and a fraction, about 25 lines, [MIT](https://github.com/TheRealMJP/BakingLab/blob/c3868af50d72afc13cdfe513a1e0c6a4fafdac8c/BakingLab/ACES.hlsl). Everybody feeds it another multiple: Babylon.js 1, [three.js 1/0.6](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/src/renderers/shaders/ShaderChunk/tonemapping_pars_fragment.glsl.js#L44-L46), which its comment calls subjective, and Godot 1.8. So "ACES" does not look alike between engines.
- [Narkowicz's](https://knarkowicz.wordpress.com/2016/01/06/aces-filmic-tone-mapping-curve/), 4 lines, CC0 or MIT: `x(2.51x + 0.03) / (x(2.43x + 0.59) + 0.14)`. Its author says it over-saturates bright colours.

**Reinhard**: `x / (1 + x)`, one line, dull whites. **Hable, Hejl, Unity Neutral**: 5 to 20 lines, each channel apart.

**Curves kept as a table**: Bevy's TonyMcMapface is [354 KB](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_core_pipeline/src/tonemapping/luts/tony_mc_mapface.ktx2), its AgX [18 KB](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_core_pipeline/src/tonemapping/luts/AgX-default_contrast.ktx2), Blender's own over 2 MB as text. Not for the web.

**Licences to avoid**: Unity's shaders, and the repositories of AgX by [Troy Sobotka](https://github.com/sobotka/AgX) and [EaryChow](https://github.com/EaryChow/AgX_LUT_Gen), where I found no licence at all.

### Banding

A smooth dark sky in 8 bits shows steps. The cure is a little noise after the curve. Godot, Bevy, Unity, Babylon.js and Filament have it, [off by default in Bevy](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_render/src/view/mod.rs#L359-L363) and [in Godot](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/Viewport.xml#L470). It is 3 lines in the last step.

## 6. Bloom

| | On | How it is mixed | Threshold | Strength | Spread | Steps |
|---|---|---|---|---|---|---|
| [URP](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Runtime/Overrides/Bloom.cs#L176-L226) | intensity 0 | added | 0.9 | 0 | scatter 0.7 | from half, 6 |
| Unreal | **yes** | added | −1, everything | 0.675, **second-hand** | a size for each step | 5 |
| [Godot](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/Environment.xml) | no | screen; also add, soft light, replace, mix | 1.0 | 0.3 | a weight for each of 7 levels | 7 |
| [Bevy, natural](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_post_process/src/bloom/settings.rs#L132) | not added | **shares light, adds none** | 0 | 0.15 | low frequencies 0.7 | by height, 512 |
| [Bevy, old school](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_post_process/src/bloom/settings.rs#L155) | – | added | 0.6, soft 0.2 | 0.05 | 0.7 | as above |
| [three.js](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/examples/jsm/postprocessing/UnrealBloomPass.js#L46-L101) | not added | added | 0 | 1 | radius 0 | 5 |
| [Babylon.js](https://github.com/BabylonJS/Babylon.js/blob/5ea8ffcd4f4dedbffd2ddadb8a4717a171aba718/packages/dev/core/src/PostProcesses/RenderPipeline/Pipelines/defaultRenderingPipeline.pure.ts#L115-L185) | no | added | 0.9, [a hard step](https://github.com/BabylonJS/Babylon.js/blob/5ea8ffcd4f4dedbffd2ddadb8a4717a171aba718/packages/dev/core/src/ShadersWGSL/extractHighlights.fragment.fx#L17) | 0.15 | kernel 64 | one blur |
| [PlayCanvas](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/extras/effects/bloom/bloom-effect.js#L38-L68) | intensity 0 | [added](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/extras/effects/bloom/wgsl/compose-ps.js#L9-L11) | 0 | 0, useful to 0.1 | blur level 16 | to the smallest |
| [Filament](https://github.com/google/filament/blob/5c17d0061eff010ee986c20237ee2d9d57363766/filament/include/filament/Options.h#L142-L199) | no | added, or mixed | yes, at 1 | 0.1 | 384 lines high | 6 |

- **Threshold or everything.** A threshold came from pictures that could not hold light beyond 1. Unreal calls none of it ["physically correct"](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/FGaussianSumBloomSettings), and [faster](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/FGaussianSumBloomSettings). Bevy says [the same](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_post_process/src/bloom/settings.rs). Yet users want it for style: PlayCanvas had none, and [added one](https://github.com/playcanvas/engine/issues/9455), off at 0, so that only a neon sign glows.
- **Mixed, not added.** Bevy's default takes light from the sharp picture and gives it to the soft one, so a white wall gets no whiter. Added, it brightens all.
- **The filter** is the same nearly everywhere: [13 samples going down, a 3 × 3 tent going up](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_post_process/src/bloom/bloom.wesl). That is the map's shared chain and its walk back up.
- **Fireflies.** One very bright pixel makes a blinking blob. Bevy weights the first step down [by brightness](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_post_process/src/bloom/bloom.wesl#L127-L131). Godot [does too](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/servers/rendering/renderer_rd/shaders/effects/copy.glsl#L185-L205). Filament cuts light [at 1000](https://github.com/google/filament/blob/5c17d0061eff010ee986c20237ee2d9d57363766/filament/include/filament/Options.h#L165-L166), Unity [at 65472](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Runtime/Overrides/Bloom.cs#L176-L226).
- **That weighting, and a threshold, do not belong in a shared chain.** PlayCanvas puts its threshold [at the end of the first step that bloom alone reads](https://github.com/playcanvas/engine/issues/9455), since depth of field shares the half-size picture.
- **Bad numbers.** One pixel that is no number, from a division by zero in some shader, is spread by the chain over a large black square. It hit [PlayCanvas](https://github.com/playcanvas/engine/issues/7492), [and again](https://github.com/playcanvas/engine/issues/7105), and [three.js](https://github.com/mrdoob/three.js/issues/35923) a month ago. PlayCanvas now [removes them on the first step down](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/extras/render-passes/wgsl/downsample-ps.js#L57).
- **Size on another screen.** Godot's glow [looks smaller on a larger picture](https://github.com/godotengine/godot/issues/54518), open since 2021. Babylon.js [had to mend the same](https://github.com/BabylonJS/Babylon.js/issues/13286). Bevy and Filament count steps from a fixed height, which is the cure.

## 7. Smooth edges with HDR

### Why bright edges stay jagged

The four samples are averaged as light, then the curve is applied. Here is an edge between a dark wall, 0.05, and something bright, by how many of four samples are bright. Godot's AgX, my arithmetic:

| The bright side | How | 0 | 1 | 2 | 3 | 4 |
|---|---|---|---|---|---|---|
| 1, a lit wall | mean | 58 | 144 | 175 | 192 | 203 |
| 4 | mean | 58 | 204 | 225 | 234 | 239 |
| 16, a lamp | mean | 58 | **239** | 248 | 252 | 255 |
| 16, a lamp | weighted | 58 | **157** | 202 | 231 | 255 |
| 64 | mean | 58 | **255** | 255 | 255 | 255 |
| 64 | weighted | 58 | **160** | 205 | 234 | 255 |

At 16 the first sample makes nearly the whole jump, so four samples look like one. Up to about 1 the plain mean is good.

### What engines do

- **Nobody does it by default.** I found no weighting in the code I read of Unity, Godot, Bevy, three.js or Babylon.js. Unreal's list of variables has [wider filters for it](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-console-variables-reference) (`r.WideCustomResolve`, off), but says nothing of weights.
- **three.js** met it in [an issue](https://github.com/mrdoob/three.js/issues/26954): one cube smooth on screen and jagged through the composer. A maintainer found that it goes away with 8-bit textures, and why: "One very bright sample can dominate the result."
- **Filament** has [`customResolve`](https://github.com/google/filament/blob/5c17d0061eff010ee986c20237ee2d9d57363766/filament/include/filament/Options.h#L552-L555), "improves quality for HDR scenes", off. Each sample is [divided by 1 + its largest channel](https://github.com/google/filament/blob/5c17d0061eff010ee986c20237ee2d9d57363766/filament/src/materials/colorGrading/customResolveAsSubpass.mat), averaged, and multiplied back. It works [only where a shader can read the samples in place](https://github.com/google/filament/blob/5c17d0061eff010ee986c20237ee2d9d57363766/filament/src/details/Renderer.cpp#L911-L916), so on phones, and not in WebGPU.
- **PlayCanvas** has [the same two functions](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/scene/shader-lib/wgsl/chunks/common/frag/reversibleTonemap.js), on light after exposure, for its other ways of smoothing, but its samples are averaged plainly.
- The idea is [Brian Karis's](https://graphicrants.blogspot.com/2013/12/tone-mapping.html), 2013: a weight of 1 / (1 + brightness), the sum divided by the sum of weights.

### What it costs and what it harms

- In WebGPU the plain mean is done by the end of a pass, free on many phones. A weighted one is **a pass of our own** that reads the four samples, and the sampled picture must be kept until then. **Inferred**; what it costs is the sibling ticket's to measure.
- A small lamp loses strength: one sample of 16 among four now gives a pixel of 0.37, not 4, so a far lamp blooms less. Bloom after it sees the weaker light.
- It makes dark things [look a little thicker against a bright sky](https://mynameismjp.wordpress.com/2012/10/28/msaa-resolve-filters/). That author did not find the change worth it once he used a wider filter.
- The weight depends on exposure, so exposure should be known before the samples are averaged, though it is a number of tone mapping at the end of the stack.

### An effect that reads depth

A PlayCanvas user who wrote an atmosphere found [the edge against the sky wrong by 35 to 58 levels](https://github.com/playcanvas/engine/issues/10113) where fog was added after the averaging, with one depth for a pixel, and within half a level where it was done for each sample. That is a user's word. cog mixes fog in each colour shader, so it is free of this. An outline or a depth-fog effect in the stack is not.

### Cut-out materials

- **URP** does it [by itself](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Shaders/Lit.shader#L118) where the camera has samples and the material is cut out. The shader [sharpens alpha](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/ShaderLibrary/ShaderVariablesFunctions.hlsl#L186-L230) so that the edge is one pixel wide whatever the distance: `(alpha − cutoff) / fwidth(alpha) + 0.5`, and that becomes coverage. A cutoff of 0 is a case of its own.
- **Bevy** has [the same line](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_pbr/src/render/pbr_fragment.wesl#L216-L229), but as [a mode apart from `Mask`](https://github.com/bevyengine/bevy/blob/2ff3ec1f611bb623080508fa840fd5dfab6f60b0/crates/bevy_material/src/alpha.rs#L21-L47), which stays hard. Its comment credits Ben Golus's article, which I could not read (403).
- **Godot** has [two modes, off by default](https://github.com/godotengine/godot-docs/blob/4b5219c85ad279a3d6a86a7ba95b308c9f686c93/tutorials/3d/standard_material_3d.rst#L132-L181), and a number that the artist must keep below the cutoff.
- **three.js** and **PlayCanvas**: [a flag](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/src/materials/Material.js#L418), [off](https://github.com/playcanvas/engine/blob/c76b6ff5c608484d46be0047803697ef97634b68/src/scene/materials/material.js#L184). **Unreal's** forward renderer [has it for masked materials](https://dev.epicgames.com/documentation/en-us/unreal-engine/forward-shading-renderer-in-unreal-engine).
- Samples do nothing for [bright glints inside a surface](https://github.com/godotengine/godot-docs/blob/4b5219c85ad279a3d6a86a7ba95b308c9f686c93/tutorials/3d/3d_antialiasing.rst#L68), and every engine's docs say so.

## What users of these engines trip over

By how often I met it:

1. **"My white is grey."** A curve changes colours the artist chose. On Unreal's forum [a white unlit material is grey](https://forums.unrealengine.com/t/white-unlit-not-white/294919), 2014, and [a long thread of washed-out colours](https://forums.unrealengine.com/t/washed-out-colors-from-tone-mapping-how-bad-it-really-is-and-how-to-fix-it/14929). The engines that turn a curve on by default get this, and those that do not get "why do my lights look like paint".
2. **Cameras that share a screen, with HDR on one.** In Bevy, tone mapping is done [twice over a weapon](https://github.com/bevyengine/bevy/issues/18902), was done [twice in split screen](https://github.com/bevyengine/bevy/issues/14389), and [the world vanishes](https://github.com/bevyengine/bevy/issues/22000) when one of three cameras gets bloom. All are silent.
3. **The curve applied twice, or never.** Babylon.js: a game's own tone mapping [met the material's](https://github.com/BabylonJS/Babylon.js/issues/19027), 155 where 117 was right. three.js: without [`OutputPass`](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/examples/jsm/postprocessing/OutputPass.js) at the end there is no curve and no sRGB. It comes of two places that may do it.
4. **Turning effects on loses smooth edges.** three.js's composer makes [textures of one sample](https://github.com/mrdoob/three.js/blob/268da9e4e4475f5cdb3cf61e204933e5d1b5111d/examples/jsm/postprocessing/EffectComposer.js#L72), and Babylon.js's pipeline too.
5. **Order.** Bevy's [race](https://github.com/bevyengine/bevy/issues/24839); Godot's glow [after the curve](https://github.com/godotengine/godot/issues/101497), now put before it.
6. **Clear background.** Godot's glow [does not work with one](https://github.com/godotengine/godot/issues/28141), 21 votes, open since 2019. Bevy's [the same](https://github.com/bevyengine/bevy/issues/8286). Bloom needs an alpha to go with its light.
7. **The background is another colour.** Babylon.js's docs warn that the clear colour [must be made linear by hand](https://github.com/BabylonJS/Documentation/blob/a1ad1bebf1fca6659d6b55cc35cd285c649d727f/content/features/featuresDeepDive/postProcesses/defaultRenderingPipeline.md) once its pipeline is on.
8. **Effects that catch what they should not**: UI, and the editor's marks in Godot, [46 votes](https://github.com/godotengine/godot-proposals/issues/2138).
9. **Black squares** from one bad pixel, and **bloom of another size** on another screen: [section 6](#6-bloom).
10. **Too many outputs.** A three.js user hit WebGPU's most, [32 bytes for a pixel's outputs together](https://github.com/mrdoob/three.js/issues/32252), with five.

## The table

| | Common | Only some | What cog should take, and why: a proposal |
|---|---|---|---|
| Who holds it | off until asked | volumes that blend by place | The camera, as settled; Bevy and PlayCanvas show it works. A game can blend numbers itself |
| Format | RGBA16F | RG11B10 first, half the size, no alpha | RGBA16F by default. RG11B10 as a choice for opaque pictures |
| Samples | 1 unless asked | 4 in Bevy | As settled, 1 or 4. Say in the docs that a stack never lowers them |
| Settings that cannot work | silence | – | **An error that says so**: bloom or a curve over a picture with no HDR still runs, but warn once; a depth read from a camera with no picture is refused |
| Weapon over the world | a field of view of its own inside one camera | a second camera | **A question for the owner.** A second camera has its own picture, so no bloom or curve is shared. Either let a camera **join the picture of the one below**, clearing only depth, with the stack run once after the last, as URP; or a field of view for each thing, as Unreal. I lean to the first: split parts of code stay small, and it serves UI in the world too |
| Post effects with several cameras | once, at the last of a stack | per camera | With a shared picture, only the last has a stack, and a stack on a lower one is an error said aloud. Bevy's double curve then cannot happen |
| Own effect | a material | steps in code | As settled: a material with steps. No engine has it, so the prototype should try it on three unlike effects |
| Order | before or after the curve | a number | The list. An effect that needs exact colours stands after the curve. Document that, with an outline as the example |
| What it reads | asks by need | – | Make a copy of depth or the chain only if a material in the stack names it, found in the shader |
| Names | fixed | `textureSampler`, `_BlitTexture` | One word each: the picture so far, the picture as the camera left it, depth, and each extra output by its own name |
| Extra outputs | fixed kinds | by name, three.js | By name, as settled. Each with its own clear value, and a **choice of mean or one sample** when samples are averaged, since numbers cannot be averaged |
| Blended things and extra outputs | overwrite or shared blending | a choice | **Do not write**, by a mask, unless the material asks. Glass must not change the normal behind it. To settle with glass, #2258 |
| Curve, default | none | a film curve in Unreal, a table in Bevy | In the effect, **AgX**: it is what Blender shows. Without the effect, nothing, as today |
| Curves to ship | 4 to 9 | tables | **Three: AgX in Godot's form, PBR Neutral, and none**, about 60 lines. ACES bends hues, is fed differently by everybody and matches nothing. A game can write its own as an effect |
| AgX's contrast | fixed | Godot's setting | A setting. 1.25 as Godot, or 1.193, nearer to Blender by a hair |
| Exposure | × | stops | Stops, as settled. Before the curve |
| White | – | – | Say plainly in the docs: under AgX a white wall lit to 1 shows at about 200. With PBR Neutral 240. UI goes after |
| Banding | noise | off by default | Noise in tone mapping, a setting, **on**, since 8-bit dark skies and fog band |
| Bloom | share of everything | threshold | Mixed, adds no light, threshold 0, strength about 0.1, and a soft threshold for style. 13 and 9 samples |
| Bloom's size | by pixels | by height | By the picture's height, so that it looks alike on any screen and scale |
| Bad pixels | nothing | PlayCanvas removes them | Remove them on the first step of the chain. It is one line, and saves days |
| Bloom's own weights | in the first step | – | Not in the shared chain, or others read a wrong picture. In bloom's first step up, or a first level of its own if it asks |
| Averaging samples | plain mean | Filament's option | **Weighted by 1 / (1 + largest channel), a setting**, on where the picture is HDR and sampled, if the sibling ticket finds its cost fair. Else off, and said in the docs |
| Cut-outs | material's choice | URP's by itself | By themselves, as settled, with URP's formula and no second number |
| Several effects in one pass | the engine's own | PlayCanvas, a game's too | Not now: a step each is simpler. But let **bloom's last mix and tone mapping** be joined later without a change to the api, for phones' sake |
| Alpha | lost | kept | Keep it in RGBA16F. Bloom over a clear background needs a rule: the glow adds to alpha too |

Where the proposals leave the map: the weapon's shared picture is not in it, nor the choice of mean or one sample for an extra output. The rest fits.

Questions for the owner:

1. May two cameras share one camera picture, or does a weapon get a field of view of its own inside one camera?
2. Is AgX the default curve of the effect?
3. Is a weighted average on by default where a picture is HDR and sampled, if it is cheap enough?
4. Is noise against banding on by default?

## Sources

Code, each at the commit I read:

- Unity Graphics, trunk, `09e812d2cbd497aa507fe67c07319cd9e384388c`; Unity Companion Licence. It is newer than the docs I read, 6000.3, which have no AgX.
- Godot, master after 4.8, `b729a56c899680fdc5093270d727c5c8f31479a9`, MIT; its docs, `4b5219c85ad279a3d6a86a7ba95b308c9f686c93`.
- Bevy, main after 0.20.1, `2ff3ec1f611bb623080508fa840fd5dfab6f60b0`, MIT or Apache 2.0.
- three.js, before r189, `268da9e4e4475f5cdb3cf61e204933e5d1b5111d`, MIT.
- Babylon.js 9.40.0, `5ea8ffcd4f4dedbffd2ddadb8a4717a171aba718`, Apache 2.0; its docs, `a1ad1bebf1fca6659d6b55cc35cd285c649d727f`.
- PlayCanvas 2.25.0, `c76b6ff5c608484d46be0047803697ef97634b68`, MIT; its docs, `ea518d9b7a61afc5292c17b805fcea5ca8892c5e`.
- Filament 1.82.0, `5c17d0061eff010ee986c20237ee2d9d57363766`, Apache 2.0. Not among the engines asked about; read for its curves and its averaging.
- Khronos ToneMapping, `180b1a7bddec33f73fe41712a2963cc3ad8e5547`, Apache 2.0, its text CC-BY 4.0.
- Blender, `c35d17966fd05539ba55575f70ab0ab8902bbff1`, and its manual.
- Unreal 5.9's docs.

Articles: [Karis on tone mapping and weights](https://graphicrants.blogspot.com/2013/12/tone-mapping.html), [MJP on averaging samples](https://mynameismjp.wordpress.com/2012/10/28/msaa-resolve-filters/), [Narkowicz on ACES](https://knarkowicz.wordpress.com/2016/01/06/aces-filmic-tone-mapping-curve/), [Pestaluky on his curve](https://allenwp.com/blog/2025/05/29/allenwp-tonemapping-curve/).

## Not confirmed

- **Unreal's bloom strength**, 0.675, and its threshold of −1 as the default are from [a third party's excerpt of the source](https://indxzero.github.io/ue544cvarwiki/articles/r.defaultfeature.bloom), 5.4. Epic's own pages contradict each other: one calls 1 the default threshold.
- **Unreal's averaging of samples**: whether it weights them is not in its docs. Its split screen and scene captures: pages not found, not read.
- **The small AgX's licence**: iolite's page did not answer. three.js and PlayCanvas ship it under MIT.
- **Golus's article** on cut-outs: refused. Its formula is taken from URP's and Bevy's code.
- **Extra outputs in Bevy and Babylon.js**: that a game cannot add its own is from reading the lists, not from trying.
- **Blended things in three.js's extra outputs**: from code, not run.
- **Godot's editor** may start a new scene with settings other than the class's defaults. Not read.
- **No picture was made.** The numbers are over formulas. How AgX looks beside Blender on a real level is for the prototype.
