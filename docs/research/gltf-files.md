# What Blender's exporter and the free packs write in their glTF files

Research for [#2129](https://github.com/dvoyni/cog/issues/2129), under the map [#2115](https://github.com/dvoyni/cog/issues/2115), on 2026-12-26. It gives facts and counts, and decides nothing.

Two sources. **The exporter**: the source of Blender's glTF add-on 5.3.43, the one in Blender 5.3.1, the current release. Blender is not installed on this machine, so nothing was exported here; what the source says was compared with files others exported. **The packs**: 3404 files from 45 packs and two model sites, read by a script. "Files" below are those, unless a line says otherwise.

## In short

1. **The packs use little of glTF.** Triangles with indices, float positions, normals and UVs, one scene, one base colour texture. No file has morph targets, sparse accessors, Draco, meshopt, cameras, lights, a node `matrix`, a negative scale, interleaved vertices, WebP, KTX2 or an occlusion texture.
2. **Blender's exporter lists `KHR_lights_punctual` and `KHR_texture_transform` as required** whenever it writes them. By the rule already settled, that a file requiring what cog lacks fails, cog reads these two or refuses every Blender file with an exported light or a texture moved by a Mapping node.
3. **An artist must tick lights, cameras, custom properties and modifiers.** All four are off by default. An unapplied Mirror or Array is then not in the file, and a light or a camera leaves no node behind. Hidden objects and every scene of the .blend are written by default.
4. **No mesh with a normal map has tangents**, in any of the 517 files with one (15 %). The exporter's Tangents option is off by default. The 967 files that do have tangents have no normal map.
5. **A fifth of the files break the spec**: Khronos' validator finds errors in 688 of 3384. 482 name a node in a scene that is not a root, 182 name a file that is not there, 24 have small errors in accessors.
6. **482 of Kenney's files are fully metallic**, the Nature Kit and the Space Kit. The spec's defaults, metallic 1 and roughness 1, are what they have. With no reflected environment they are near black.
7. **Vertex colours are not always colours.** In 95 files of three Quaternius packs they are not white, and in several of those they read as masks for the pack's own shaders. Multiplied into the base colour, as the spec says, they darken the model or turn it black.
8. **526 files have 8-bit indices**, 525 of them Kenney's. WebGPU has no such format, so they are widened when read.
9. **A .glb is often not whole**: 962 of 1682, all Kenney's, name their image by path, `Textures/colormap.png`.
10. **A light's number does not say its unit.** Blender's default lamp of 1000 W is written as 54 351, 79.58 or 1000 by one option, and the file does not record which.

## 1. Each feature, how often met, and what a loader without it shows

Six columns of files with the feature: all 3404; Kenney's 1444; KayKit's 1135; Quaternius' 698; Tiny Treats' 87; Poly Haven's 20 and Poly Pizza's 20 together, 40.

### Containers, buffers and images

| Feature | All | Kenney | KayKit | Quaternius | Tiny Treats | Sites | Without it |
|---|---|---|---|---|---|---|---|
| `.glb` | 1682, 49 % | 1444 | 214 | 4 | 0 | 20 | The file does not load |
| `.gltf` with a `.bin` | 1612, 47 % | 0 | 921 | 584 | 87 | 20 | The same |
| `.gltf` with its buffer as base64 | 110, 3 % | 0 | 0 | 110 | 0 | 0 | The same; all from one pack of 2021 |
| Image by path | 2558, 75 % | 962 | 917 | 572 | 87 | 20 | White, or the base colour factor alone |
| Image inside the file | 223, 7 % | 0 | 212 | 2 | 0 | 9 | The same |
| No image | 623, 18 % | 482 | 6 | 124 | 0 | 11 | |
| Names a file that is not there | 182, 5 % | 0 | 0 | 182 | 0 | 0 | See section 5 |

Images are PNG, 3763 references, or JPEG, 130. The 4501 paths name 353 files: one image is shared by up to 167 models. No path has `..`, `%`, a space or a backslash.

### Meshes

| Feature | Files | Primitives of 6076 | Without it |
|---|---|---|---|
| `NORMAL` | 3398, 99.8 % | all but 17 | Flat shading, as the spec asks. The six files are from Poly Pizza |
| `TEXCOORD_0` | 3290, 97 % | | No texture |
| `TEXCOORD_1` and up, to 4 | 95, 3 % | 201 carry sets no texture uses | Nothing lost in all but 2 files: only 2 use set 1 |
| `TANGENT` | 967, 28 % | none of them on a mesh with a normal map | Nothing lost here |
| A normal map and no `TANGENT` | 517, 15 % | 938, every one with a normal map | The normal map cannot be used until tangents are made; the spec asks for MikkTSpace |
| `COLOR_0` | 112, 3 % | 208 | White. In these packs often better so |
| `COLOR_1`, `COLOR_2` | 7, 3 | | Nothing: the spec gives them no meaning |
| `JOINTS_0`, `WEIGHTS_0` | 70, 2 % | 237 | The model stands in its bind pose |
| More than one primitive in a mesh | 749, 22 % | 893 of 4637 meshes, up to 17 | Parts are missing |
| Primitives that share vertices, each with its own indices | 452 meshes, all Kenney's | | None lost; the vertices are stored once for each primitive if they are not shared |
| 16-bit indices | 2455, 72 % | 3997 | |
| 8-bit indices | 526, 15 % | 820 | The mesh does not draw |
| 32-bit indices | 487, 14 % | 1259, of which 9 have over 65 535 vertices | The mesh does not draw |
| No indices | 0 | 0 | |
| Lines, points, strips, fans | 0 | 0 | |
| Morph targets, sparse accessors, custom `_NAME` attributes | 0 | 0 | |
| A primitive with no material | 4 | 4 | The spec's default: white, metallic 1 |

Component types: positions, normals, tangents and UVs are always `f32`. `COLOR_0` is `vec4` of normalized `u16` in 142 primitives, `f32` in 38, normalized `u8` in 28. `JOINTS_0` is `u8` in 185 and `u16` in 52. Weights are `f32`. Nothing is quantized or interleaved.

### Materials

| Feature | All | Kenney | KayKit | Quaternius | Tiny Treats | Sites | Without it |
|---|---|---|---|---|---|---|---|
| `baseColorTexture` | 2781, 82 % | 962 | 1129 | 574 | 87 | 29 | White |
| `baseColorFactor` other than white | 685, 20 % | 506 | 5 | 159 | 0 | 15 | White: models with no texture lose all colour |
| `metallicRoughnessTexture` | 484, 14 % | 0 | 0 | 463 | 0 | 21 | One roughness everywhere, and metal where the factor stays 1 |
| `normalTexture` | 517, 15 % | 0 | 0 | 497 | 0 | 20 | Less detail |
| Normal `scale` other than 1 | 1 | 0 | 0 | 0 | 0 | 1 | Bumps too strong; it is 0.4 there |
| `occlusionTexture` | **0** | 0 | 0 | 0 | 0 | 0 | See below |
| `emissiveTexture` | 2 | 0 | 0 | 2 | 0 | 0 | No glow |
| `emissiveFactor` | 13 | 3 | 4 | 6 | 0 | 0 | No glow |
| `alphaMode` `MASK` | 63, 2 % | 0 | 0 | 60 | 0 | 3 | Leaves are solid cards |
| `alphaMode` `BLEND` | 42, 1 % | 24 | 3 | 7 | 0 | 8 | Glass is solid |
| `doubleSided` | 1679, 49 % | 945 | 36 | 676 | 0 | 22 | Sheets such as leaves and cloth vanish from behind |
| `texCoord` other than 0 | 2 | 0 | 0 | 1 | 0 | 1 | The texture lies wrong |
| Fully metallic, no texture for it, lit | 493, 14 % | 482 | 4 | 7 | 0 | 0 | Read as the spec says, near black with no environment |

- `alphaCutoff` is 0.2 in 48 of the 82 materials with `MASK`, and 0.5 in 34.
- 523 of Quaternius' image references are named ORM, for occlusion, roughness and metal in one, but only `metallicRoughnessTexture` names them. The occlusion in the red channel is in the image and the file does not say so.
- Samplers, by textures: repeat with linear filters and mips 4291, nearest 333 (all Kenney's), none 203 (KayKit's dungeon). Clamp and mirror: none.

### Extensions

| Extension | Files | Required by | What it is there | Without it |
|---|---|---|---|---|
| `KHR_texture_transform` | 964, 28 % | 2 | 962 are UnityGLTF's empty `{"texCoord": 0}`. Two of Poly Haven's trees really move a texture, by the same amount for all of a material's textures | The 962 look right. The two fail to load by cog's rule; if loaded, their bark is stretched |
| `KHR_materials_unlit` | 499 declare it, 17 have such a material | 17 | Kenney's Blocky Characters | The 17 fail to load by cog's rule; if loaded, they are lit, where the author wanted flat colour |
| `KHR_materials_specular` and `KHR_materials_ior` | 193, 6 % | 0 | Blender 4's materials, 111 with `specularFactor` 0 | A highlight where the author turned it off |
| `KHR_materials_transmission` | 3 | 0 | Glass, Poly Haven's | Glass is solid |
| `KHR_materials_emissive_strength` | 2 | 0 | 2, Quaternius' Bestiary | Glow at half strength |
| Any other | 0 | 0 | | |

3385 of 3404 files require nothing.

### Nodes, skins, clips and names

| Feature | Files | Without it |
|---|---|---|
| More than one node | 792, 23 % | Parts are missing or at the wrong place |
| A mesh on several nodes | 7 | The mesh is stored again for each |
| A node with a mesh and children | 203 | Children are missing |
| Nodes with no mesh | 603, but in 1 file only is one of them without children, as a marker set by an artist would be | What hangs under them is at the wrong place |
| Scale not the same on each axis | 7 | Wrong shape |
| Negative scale, `matrix` | 0, 0 | |
| More than one scene; a file with no `scene` | 0, 0 | |
| Skins | 70, 2 %, up to 65 joints | The bind pose |
| Clips | 116, 3 %, up to 76 in a file; 62 of them move plain nodes and no skin | Nothing moves |
| A node or mesh with no name | 0 | |
| A name on two nodes of the file | 27, 18 of them between siblings: `wheel`, `door`, `corn` | A search by name finds one of them |
| `extras` | 12, all left by tools, none for a game | Nothing |

### Sizes

The middle file has 1 primitive, 328 vertices, 200 triangles, 13 KB of geometry and 2.4 KB of JSON. The largest JSON is 1.97 MB, a KayKit character with 76 clips. The largest of the packs' files is 9.4 MB; Poly Haven's trees are 95, 208 and 478 MB, up to 5.37 million vertices.

| | Images, MB | Geometry and clips, MB |
|---|---|---|
| Kenney | 0.5 | 38 |
| KayKit | 3.9 | 43 |
| Quaternius | 272 | 47 |
| Tiny Treats | 0.1 | 1.7 |
| Poly Haven, 1k images | 59 | 803 |
| Poly Pizza | 4.1 | 2.6 |

An image shared by several files is counted once. Most images are 512, 1024 or 2048 pixels square.

## 2. Blender's exporter: options and defaults

Names are those of the export window; the [manual](https://docs.blender.org/manual/en/5.3/addons/scene_gltf2.html) describes each. All are in [`__init__.py` L206-1100](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/__init__.py#L206-L1100).

| Option | Default | What it means for a file |
|---|---|---|
| Format | glTF Binary, `.glb` | The other is `.gltf`, `.bin` and images. Base64 only after a tick in the add-on's preferences |
| Selected, Visible, Renderable, Active Collection, Active Scene | All off | Hidden objects and all scenes are written |
| Custom Properties | **Off** | No `extras` from the artist |
| Cameras | **Off** | No camera and no node for it |
| Punctual Lights | **Off** | No light and no node for it |
| Full Collection Hierarchy | Off | Collections are not in the file, nor their names |
| +Y Up | On | |
| Apply Modifiers | **Off** | Array, Mirror, Bevel, Geometry Nodes are left out. On, it leaves out shape keys |
| UVs, Normals | On | All UV maps are written, used or not |
| Tangents | **Off** | |
| Attributes | Off | On, those whose names begin with `_` |
| Loose Edges, Loose Points | Off | On, primitives of lines and points |
| Shared Accessors | Off | |
| Vertex Color | Use: Material | Only a colour the material uses. Before 4.2 every colour attribute was written |
| Materials | Export | |
| Images | Automatic | JPEG stays JPEG, WebP stays WebP, the rest become PNG |
| Geometry Nodes Instances, GPU Instances | Off | |
| Draco, meshopt, gltfpack | Off | |
| Animation, Skinning, Shape Keys | On, 4 influences a vertex | |
| Lighting Mode | Standard | Units: section 4 |

The defaults of lights, cameras, custom properties, modifiers and tangents were the same in 3.4, in 4.0 to 4.5 and in 5.0.

### Extensions it writes

An extension is marked required unless the code says otherwise: `required: bool = True` in [`gltf2_io_extensions.py` L22](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/io/com/gltf2_io_extensions.py#L22), acted on in [`exporter.py` L647-651](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/exporter.py#L647-L651).

| Extension | When | Required |
|---|---|---|
| `KHR_lights_punctual` | Punctual Lights is on and there is a light | **Yes**, [`nodes.py` L242-247](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/nodes.py#L242-L247) |
| `KHR_texture_transform` | A Mapping node, with values that change something, before a texture | **Yes**, [`texture_info.py` L186](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/material/texture_info.py#L186) |
| `KHR_draco_mesh_compression`, `EXT_meshopt_compression` or `KHR_meshopt_compression` | By option | Yes, [`exporter.py` L195-204](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/exporter.py#L195-L204) |
| `EXT_texture_webp`, `KHR_texture_basisu` | By option, **or by default where the artist's own image is WebP or KTX2** | Yes, unless a PNG or JPEG is written beside it, [`texture.py` L95-240](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/material/texture.py#L95-L240) |
| `KHR_materials_unlit` | A colour goes to the output with no shader, or through a Background node. An Emission node is not unlit: it is black with an emissive colour | No, [`materials.py` L780](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/material/materials.py#L780) |
| `KHR_materials_emissive_strength` | Emission above 1 | No, [`materials.py` L356](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/material/materials.py#L356) |
| `KHR_materials_specular`, `_ior`, `_clearcoat`, `_transmission`, `_volume`, `_sheen`, `_anisotropy`, `_iridescence`, `_dispersion` | The Principled node's input differs from its default. An untouched one writes none of them | No |
| `EXT_mesh_gpu_instancing` | By option | No, [`exporter.py` L380](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/exporter.py#L380), **though the copies' own nodes are removed**: a loader without it draws one copy where there were many, and is not told |
| `KHR_animation_pointer`, `KHR_materials_variants` | By option | No |

It writes neither `KHR_node_visibility` nor, but through gltfpack, `KHR_mesh_quantization`.

**Is it so in real files?** Both Poly Haven files with a real texture transform, by add-on 4.4.56, require it. On GitHub, [code search](https://docs.github.com/en/search-github/github-code-search) finds 1054 `.gltf` files by this exporter with lights that mention `extensionsRequired`, and 52 that do not. 40 of the 52 were taken and 39 read: 36 are copies of three of Khronos' sample models, edited after export, one is [changed by its project's script](https://github.com/shaderjp/ShaderjpGraphicsSamples/blob/6fef7c40ff934aebb0878d6257cfe605c19a53e4/SourceArt/Blender/TraversalCourse/export.py), which removes the list, one has lights that look added by hand, and [one](https://github.com/JirkaDellOro/FUDGE/blob/4df68f55a86ad2254a48fb8b3823258b09214e5b/Test/Skeleton/GLTF/arm.gltf), by 1.6.16, is unexplained: that version's source marks lights required too.

### Materials it writes

- `doubleSided` is **true unless the artist ticks Backface Culling**, [`materials.py` L489-497](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/material/materials.py#L489-L497). Of the 2508 materials in the packs that came from Blender, 1293 are double-sided.
- `alphaMode`: `OPAQUE` where alpha is a constant 1, `MASK` where it goes through a Round or a compare in Math nodes, `BLEND` for any other, [`search_node_tree.py` L558](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/material/search_node_tree.py#L558). So a leaf's texture plugged straight into Alpha becomes `BLEND`.
- `occlusionTexture` only through a node group named "glTF Material Output", which the artist adds. The common Principled setup has no place for it.
- An untouched Principled node writes `metallicFactor` 0 and `roughnessFactor` 0.5.
- Normal `scale` is the Normal Map node's Strength. Occlusion `strength` comes from a Mix node.
- `texCoord` is the index of the UV map a texture uses. One Blender material used by meshes with different UV maps becomes several of the same name.
- Samplers: Closest is `NEAREST`, else linear with mips; Extend and Clip are `CLAMP_TO_EDGE`; Mirror is `MIRRORED_REPEAT`; Repeat is left out, as the default.

### Meshes it writes

- One primitive for each material slot in use. Triangles, with `mode` left out.
- Indices are `u16` or `u32`, never `u8`, [`primitives.py` L233](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/primitives.py#L233). The packs' 8-bit ones are from UnityGLTF, and one from Blender's old exporter.
- Vertices are not interleaved: a buffer view for each accessor.
- `COLOR_n` is `vec3` `f32`, or `vec4` normalized `u16` where the colour has alpha.
- Sparse accessors only for shape keys, where they are smaller, [`accessors.py` L191](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/accessors.py#L191).
- Shape keys' names go to the mesh's `extras.targetNames`, whatever Custom Properties says, [`obj_data.py` L136](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/obj_data.py#L136).

## 3. What a level made in Blender becomes

No pack holds a level laid out in Blender, so this is from the source, and from 60 files with lights from GitHub where it says so.

| In Blender | In the file |
|---|---|
| Object with a mesh | A node with its name, and a mesh with the mesh data's name |
| Name | Blender keeps object names unique, so a copy is `Cube.001` |
| Empty | A node with a name and a place, and nothing that says it is an Empty |
| Transform | Always translation, rotation and scale, never `matrix`. Shear is lost. A negative scale is kept |
| Linked duplicate, Alt+D | Two nodes with one mesh, unless Apply Modifiers is on and the objects have modifiers: then a mesh for each |
| Collection | Nothing; its objects are written, its name is lost |
| Instance of a collection | A node with copies of the collection's objects as children, on shared meshes. **The same names come again under each instance** |
| Geometry Nodes instances, by option | Nodes named "GN Instance" |
| Modifiers | Left out by default |
| Curve, text, surface | A mesh |
| Hidden object | Written like any other |
| Several scenes | All written; `scene` is the active one, [`gather.py` L41](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/gather.py#L41) |
| Custom properties, by option | `extras` of the scene, node, mesh, material, light, camera or bone: numbers, strings, arrays, nested tables. Names beginning with `gltf` or `cycles` are left out |
| Light or camera with its option off | No node; its children go to its parent, [`tree.py` L783-793](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/tree.py#L783-L793) |
| Area light, Punctual Lights on | A node with no light, and a warning in Blender, [`lights.py` L50](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/lights.py#L50) |
| The World's light | Not written |
| Frame | The transforms of frame 0, unless Use Current Frame is on |

In the 60 files, 32 have a camera, all perspective; all have one scene; one has a repeated node name; 6 put a mesh on several nodes; 1 has a negative scale and 9 an uneven one; none has a `matrix`. 14 have `extras`: 7 hold what somebody wrote for a program, such as `spawn_point_team` and `pickup`, `role`, `mouseEvent`, or `{"kind": "nice cube", "magic": 42}`, on nodes and meshes; 2 hold an editing tool's own keys, and 5 only what add-ons left on the scene.

## 4. Lights and cameras

[KHR_lights_punctual](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_lights_punctual) gives a point's and a spot's `intensity` in candela and a directional's in lux. With no `range` a light reaches without end. Lights point along their node's −Z.

What the exporter writes, by Lighting Mode, [`lights.py` L172-196](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/lights.py#L172-L196), with 683 lumens a watt from [`conversion.py` L20](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/com/conversion.py#L20):

| Mode | Sun | Point, spot | Default sun, strength 1 | Lamp of 1000 W |
|---|---|---|---|---|
| Standard, the default | strength × 683 | W ÷ 4π × 683 | 683 | 54 351 |
| Unitless | strength | W ÷ 4π | 1 | 79.58 |
| Raw, deprecated | strength | W | 1 | 1000 |

- Each is then multiplied by 2 to the light's exposure.
- The 60 GitHub files hold 119 lights: 87 points, 17 spots, 15 suns. All three units are among them: 1000 in files up to add-on 3.3, 54 351 from 3.4 on, 79.58 in some, and suns of 683 and 6830.
- **`range` is written only where Custom Distance is ticked**, [`lights.py` L206](https://github.com/KhronosGroup/glTF-Blender-IO/blob/726240f2320052a006d0f2b8736889855b920f8a/addons/io_scene_gltf2/blender/exp/lights.py#L206): 18 of the 119 lights have one.
- A spot's outer angle is half of Blender's Spot Size; the inner is `outer × (1 − blend)`.
- Radius, shadows and the World have no place in the file.
- `cog_light.intensity` is a plain multiplier with 1 as its default, and a range of 0 is 10 there. cog's falloff is the extension's own.

**Cameras.** Perspective: `yfov`, `aspectRatio` from the render size, `znear` and `zfar` from the clip distances. Orthographic: `xmag` and `ymag` from the scale. They too look along −Z.

## 5. Files that break the spec

[Khronos' validator](https://github.com/KhronosGroup/glTF-Validator), 2.0.0-dev.3.10, over every file but Poly Haven's:

| Error | Files | Whose | What a loader meets |
|---|---|---|---|
| `SCENE_NON_ROOT_NODE` | 482 | Kenney's Nature Kit and Space Kit, by UniGLTF 1.27 | The scene names a child of a node, `tmpParent`, that is in no scene. A loader that starts from parentless nodes gets `tmpParent` too; one that starts from the scene's list does not |
| `IO_ERROR`, a file that is not there | 182 | Quaternius' | 181 name images: in Modular Sci-Fi MegaKit they are in `Textures/`, not beside the model. One, `Decal_Line_90.gltf`, names a `.bin` by the wrong name |
| `ACCESSOR_NON_CLAMPED` | 22 | Quaternius' | A vertex colour of 1.00017 |
| `ACCESSOR_MIN_MISMATCH`, `MAX_MISMATCH` | 2 | Quaternius' Stylized Nature | The stated bounds are slightly off |

A loader that refuses whatever the validator calls an error refuses 688 files, 20 %. Every file is valid JSON with whole buffers, but for that one `.bin`.

## 6. What this says to the other tickets

- **[#2133](https://github.com/dvoyni/cog/issues/2133), materials.** Seen in the packs: `KHR_materials_unlit` in 17 files, required; `KHR_texture_transform` in 2, required, one for the whole material; `KHR_materials_emissive_strength` in 2; normal scale in 1; occlusion strength in none; a second UV set in 2. The exporter can write a transform and a UV set for each texture apart. Vertex colours: the spec multiplies, and three packs carry masks there.
- **[#2134](https://github.com/dvoyni/cog/issues/2134), meshes.** Normal maps come without tangents. Indices come in 8, 16 and 32 bits. A mesh has up to 17 primitives. 452 meshes share vertices between primitives. `COLOR_0` has three forms. Only 6 files lack normals.
- **[#2130](https://github.com/dvoyni/cog/issues/2130), [#2134](https://github.com/dvoyni/cog/issues/2134), tangents.** Making them is needed for 938 primitives in 517 files, or their normal maps are left out.
- **[#2135](https://github.com/dvoyni/cog/issues/2135), how much is read.** Two extensions are required by the exporter with ordinary options; WebP and KTX2 become so by the artist's image; Draco and meshopt only by a tick, and no pack has them. 688 files fail a strict check.
- **[#2136](https://github.com/dvoyni/cog/issues/2136), large files.** In the packs it is images that weigh, and in scanned models geometry. Images are mostly outside the file and shared, for `.glb` too.
- **[#2137](https://github.com/dvoyni/cog/issues/2137), nodes.** One scene in every pack file and every GitHub file, though the exporter writes all a .blend has. No shear. Negative scale is possible and rare. `scene` and "nodes with no parent" differ in 482 files.
- **[#2138](https://github.com/dvoyni/cog/issues/2138), names and extras.** No name is empty. Names repeat in 27 files, and will in any level with two instances of a collection. Custom properties need a tick on export.
- **[#2139](https://github.com/dvoyni/cog/issues/2139), lights and cameras.** Both need a tick. Three units, not told apart by the file. Most lights have no range.
- **For the example's models:** all of the packs are CC0 but Quaternius' Bestiary, whose own licence forbids giving the models out as assets, and Poly Pizza's, where it differs by model.

## 7. The sample

Versions are the packs' own; where a pack has none, the upload's date. Repositories are by commit. All were free, with no account.

**[Kenney](https://kenney.nl), CC0**, 1391 files, from the uploads to OpenGameArt under that name:

| Pack | Version | Files |
|---|---|---|
| [Nature Kit](https://opengameart.org/content/nature-kit) | 2.1, 2020-04-29 | 329 |
| [Space Kit](https://opengameart.org/content/space-kit-remade) | 2.0, 2020-08-27 | 153 |
| [Castle Kit](https://opengameart.org/content/castle-kit) | 2.0, 2024-03-27 | 76 |
| [Survival Kit](https://opengameart.org/content/survival-kit) | 2.0, 2024-04-03 | 80 |
| [Space Station Kit](https://opengameart.org/content/space-station-kit) | 1.0, 2024-04-10 | 97 |
| [Mini Arcade](https://opengameart.org/content/mini-arcade) | 1.2, 2024-07-22 | 20 |
| [City Kit Suburban](https://opengameart.org/content/city-kit-suburban) | 2.0, 2025-04-23 | 40 |
| [Blocky Characters](https://opengameart.org/content/blocky-characters) | 2.0, 2025-06-10 | 18 |
| [Fantasy Town Kit](https://opengameart.org/content/fantasy-town-kit) | 2.0, 2025-08-03 | 167 |
| [Graveyard Kit](https://opengameart.org/content/graveyard-kit) | 5.0, 2025-10-17 | 91 |
| [Modular Dungeon Kit](https://opengameart.org/content/modular-dungeon-kit) | 2.0, 2026-02-09 | 39 |
| [Cube Pets](https://opengameart.org/content/cube-pets) | 1.0, 2026-03-13 | 15 |
| [Car Kit](https://opengameart.org/content/car-kit) | 3.1, 2026-04-02 | 50 |
| [Factory Kit](https://opengameart.org/content/factory-kit) | 3.0, 2026-05-01 | 143 |
| [Mini Dungeon](https://opengameart.org/content/mini-dungeon) | 2.0, 2026-07-29 | 30 |
| [Mini Characters](https://opengameart.org/content/mini-characters) | 2.0, 2026-11-07 | 43 |

**Kenney's starter kits, MIT**, 53 files: [3D Platformer](https://github.com/KenneyNL/Starter-Kit-3D-Platformer) `3fa8a04`, 15; [City Builder](https://github.com/KenneyNL/Starter-Kit-City-Builder) `4535092`, 15; [FPS](https://github.com/KenneyNL/Starter-Kit-FPS) `185fd23`, 10; [Racing](https://github.com/KenneyNL/Starter-Kit-Racing) `2f2e5f2`, 13.

**KayKit, by Kay Lousberg, CC0**, 1135 files:

| Pack | Version | Files |
|---|---|---|
| [Adventurers](https://github.com/KayKit-Game-Assets/KayKit-Character-Pack-Adventures-1.0) | 1.0, `672074b` | 32 |
| [City Builder Bits](https://github.com/KayKit-Game-Assets/KayKit-City-Builder-Bits-1.0) | 1.0, `6397691` | 41 |
| [Dungeon Remastered](https://github.com/KayKit-Game-Assets/KayKit-Dungeon-Remastered-1.0) | 1.0, `b0ca9bd` | 203 |
| [Furniture Bits](https://github.com/KayKit-Game-Assets/KayKit-Furniture-Bits-1.0) | 1.0, `96d5930` | 53 |
| [Halloween Bits](https://github.com/KayKit-Game-Assets/KayKit-Halloween-Bits-1.0) | 1.0, `6dc69bf` | 63 |
| [Medieval Hexagon Pack](https://github.com/KayKit-Game-Assets/KayKit-Medieval-Hexagon-Pack-1.0) | 1.0, `84fa4e9` | 221 |
| [Prototype Bits](https://github.com/KayKit-Game-Assets/KayKit-Prototype-Bits-1.0) | 1.0, `bb15959` | 72 |
| [Restaurant Bits](https://github.com/KayKit-Game-Assets/KayKit-Restaurant-Bits-1.0) | 1.0, `153c8a7` | 144 |
| [Space Base Bits](https://github.com/KayKit-Game-Assets/KayKit-Space-Base-Bits-1.0) | 1.0, `6dfbcac` | 57 |
| [Forest Nature Pack](https://kaylousberg.itch.io/kaykit-forest), free edition | 1.0, 2025-04-29 | 105 |
| [Skeletons](https://kaylousberg.itch.io/kaykit-skeletons), free edition | 1.1, 2025-10-22 | 19 |
| [Resource Bits](https://kaylousberg.itch.io/resource-bits), free edition | 1.0, 2025-04-03 | 76 |
| [RPG Tools Bits](https://kaylousberg.itch.io/rpg-tools-bits), free edition | 1.0, 2025-11-26 | 49 |

**Tiny Treats, by Isa Lousberg, CC0**, 87 files: [Baked Goods](https://tinytreats.itch.io/baked-goods) 1.0, 2024-09-06, 32; [Homely House](https://tinytreats.itch.io/homely-house) 1.0, 2024-08-20, 27; [Pretty Park](https://tinytreats.itch.io/pretty-park) 1.0, 2024-08-23, 28.

**Quaternius**, 698 files, the free Standard editions, with no version numbers. CC0, but for the last:

| Pack | Files |
|---|---|
| [Ultimate Platformer Pack](https://quaternius.itch.io/ultimate-platformer-pack), December 2021 | 111 |
| [Stylized Nature MegaKit](https://quaternius.itch.io/stylized-nature-megakit), 2024-07-30 | 68 |
| [Medieval Village MegaKit](https://quaternius.itch.io/medieval-village-megakit) | 176 |
| [Sci-Fi Essentials Kit](https://quaternius.itch.io/sci-fi-essentials-kit) | 37 |
| [Modular Sci-Fi MegaKit](https://quaternius.itch.io/modular-sci-fi-megakit) | 190 |
| [Fantasy Props MegaKit](https://quaternius.itch.io/fantasy-props-megakit) | 94 |
| [Universal Base Characters](https://quaternius.itch.io/universal-base-characters) | 18 |
| [Universal Animation Library](https://quaternius.itch.io/universal-animation-library) | 2 |
| [Bestiary, Dungeon Monsters Kit](https://quaternius.itch.io/bestiary-dungeon-monsters-kit): **Quaternius Asset License 1.0**, updated 2026-08-28; free in games, not to be passed on as assets | 2 |

**[Poly Haven](https://polyhaven.com), CC0**, 20 popular models at 1k, by its public API; it gives no versions:

| Model | Author |
|---|---|
| [grass_medium_01](https://polyhaven.com/a/grass_medium_01) | Rob Tuytel, Rico Cilliers |
| [tree_small_02](https://polyhaven.com/a/tree_small_02) | Rico Cilliers |
| [jacaranda_tree](https://polyhaven.com/a/jacaranda_tree) | Rob Tuytel, Rico Cilliers |
| [Camera_01](https://polyhaven.com/a/Camera_01) | Rajil Jose Macatangay |
| [potted_plant_02](https://polyhaven.com/a/potted_plant_02) | Rico Cilliers |
| [marble_bust_01](https://polyhaven.com/a/marble_bust_01) | Rico Cilliers |
| [rock_moss_set_02](https://polyhaven.com/a/rock_moss_set_02) | Kless Gyzen |
| [Television_01](https://polyhaven.com/a/Television_01) | Gabriel Radić |
| [sofa_02](https://polyhaven.com/a/sofa_02) | Kirill Sannikov |
| [fir_tree_01](https://polyhaven.com/a/fir_tree_01) | Rob Tuytel, Rico Cilliers |
| [Lantern_01](https://polyhaven.com/a/Lantern_01) | Rajil Jose Macatangay |
| [wine_bottles_01](https://polyhaven.com/a/wine_bottles_01) | Rico Cilliers, Jurita Burger |
| [Barrel_01](https://polyhaven.com/a/Barrel_01) | Jorge Camacho |
| [food_apple_01](https://polyhaven.com/a/food_apple_01) | Oliver Harries |
| [ship_pinnace](https://polyhaven.com/a/ship_pinnace) | James Ray Cock, Rico Cilliers, Nicolò Zubbini, Yann Kervran |
| [chess_set](https://polyhaven.com/a/chess_set) | Riley Queen |
| [street_rat](https://polyhaven.com/a/street_rat) | Sean Buckley |
| [boulder_01](https://polyhaven.com/a/boulder_01) | Rico Cilliers |
| [modern_arm_chair_01](https://polyhaven.com/a/modern_arm_chair_01) | Vibrant Nordic |
| [rubber_duck_toy](https://polyhaven.com/a/rubber_duck_toy) | Plat251 |

**[Poly Pizza](https://poly.pizza)**, 20 models; it gives no versions:

| Model | Author | Licence |
|---|---|---|
| [Carl](https://poly.pizza/m/1BQyXYZ9LPz) | Matt Connors | CC-BY 3.0 |
| [Dingus the cat](https://poly.pizza/m/4dXgbKLHD9) | alwayshasbean | CC-BY 3.0 |
| [CAR Model](https://poly.pizza/m/5zUWP5UsLg-) | Ignition Labs | CC-BY 3.0 |
| [Cat](https://poly.pizza/m/6dM1J6f6pm9) | Poly by Google | CC-BY 3.0 |
| [Car](https://poly.pizza/m/75h3mi6uHuC) | Poly by Google | CC-BY 3.0 |
| [Standing lamp](https://poly.pizza/m/7AqWZQIaCQf) | jeremy | CC-BY 3.0 |
| [Airplane](https://poly.pizza/m/8VysVKMXN2J) | Poly by Google | CC-BY 3.0 |
| [Short Sword](https://poly.pizza/m/8euoHHy9Le) | joney_lol | CC-BY 3.0 |
| [Light Stand](https://poly.pizza/m/9L6lLUl9sD) | Quaternius | CC0 |
| [Sword](https://poly.pizza/m/9lLmH8Et4K) | Quaternius | CC0 |
| [House interior](https://poly.pizza/m/AQQ2g0YE2D) | Gabriele Romagnoli | CC-BY 3.0 |
| [Rocks](https://poly.pizza/m/OQvi8PIZ40) | Quaternius | CC0 |
| [Animated Robot](https://poly.pizza/m/QCm7qe9uNJ) | Quaternius | CC0 |
| [Rock](https://poly.pizza/m/RtLRqYjfMs) | Quaternius | CC0 |
| [Airplane](https://poly.pizza/m/a3XrQkLNna9) | Poly by Google | CC-BY 3.0 |
| [Farm house](https://poly.pizza/m/bHyQe5jzdiQ) | Poly by Google | CC-BY 3.0 |
| [Office Chair](https://poly.pizza/m/dCEsSsJJ1Md) | CMHT Oculus | CC-BY 3.0 |
| [Hamburger](https://poly.pizza/m/fNdEHvI86Hu) | jeremy | CC-BY 3.0 |
| [Hot dog](https://poly.pizza/m/fPOjUkuqPLw) | Poly by Google | CC-BY 3.0 |
| [Chair](https://poly.pizza/m/iMNqRzPwwe) | Quaternius | CC0 |

**Left out.** Sketchfab needs an account. kenney.nl refuses automated requests, so Kenney's own uploads elsewhere were used. Quaternius' older packs are on Google Drive, which answered that too many had downloaded them; the Ultimate Nature Pack, and Kenney's Furniture Kit from OpenGameArt, hold no glTF. Quaternius' Downtown City MegaKit and Modular Character Outfits were too large to take.

**Who wrote the files.** Blender's exporter 1940, from add-on 0.9.36 to 4.5.48, more than half of them 3.4.50; UnityGLTF 962 and UniGLTF 482, Kenney's; obj2gltf 13 and FBX2glTF 7, Poly Pizza's.

## 8. How it was gathered

- **The exporter:** [glTF-Blender-IO](https://github.com/KhronosGroup/glTF-Blender-IO/tree/726240f2320052a006d0f2b8736889855b920f8a), branch `blender-v5.3-release` at `726240f2`, add-on 5.3.43. The 39 files read are the same, but for licence comments, as in [Blender's own source at v5.3.1](https://github.com/blender/blender/tree/v5.3.1). Older defaults are from that repository's release branches.
- **The packs:** each archive in a directory of its own outside the repository. A Python script with no libraries read each `.gltf` and `.glb`: its JSON, its accessors' types, its images' headers, and the values of vertex colours. Its counts of errors are the validator's.
- **The GitHub files:** 60 `.gltf` by Blender's exporter with lights and `extensionsRequired`, by code search, from 42 repositories with at most three from each, add-ons 0.9.28 to 5.2.41. They are not packs and are in none of the counts of section 1. The search asked for `extensionsRequired`, so these 60 do not show how often it is written; the 52 without it, in section 2, do.
- **The spec:** [glTF 2.0](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html).

No model is in this repository.

## 9. Not verified

- Nothing was exported from Blender, so what section 3 says of collections, instances, shear and hidden objects is the source's word alone.
- What a loader without a feature shows is reasoned from the file and the spec. No picture was made.
- That vertex colours are masks is judged from their values and the models' names, not from the author.
- The packs are a sample chosen by hand, most of it stylized props by four authors. Percentages are of these files, not of all glTF.
- itch.io's packs are the free editions; the paid ones may differ.
