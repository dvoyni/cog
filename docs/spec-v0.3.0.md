# cog v0.3.0 spec

What v0.3.0 builds, framed for implementation: 3D, so that a small 3D game can ship on cog, and what it stands on.
- Behaviour is in [architecture.md](architecture.md). For prefabs and JSON that is [Described components](architecture.md#described-components), [Prefabs](architecture.md#prefabs) and [A prefab's file](architecture.md#a-prefabs-file) in its ECS, [JSON](architecture.md#json), and what [Resources](architecture.md#resources), [Scene](architecture.md#scene), [UI](architecture.md#ui) and [The binding](architecture.md#the-binding) say of them. For glTF it is [Models](architecture.md#models), and what [Composition](architecture.md#composition), [Jobs](architecture.md#jobs), [Graphics](architecture.md#graphics-gfx), [Scene](architecture.md#scene) and [Resources](architecture.md#resources) say of it. For a world's save it is [A world's save](architecture.md#a-worlds-save) and, for what a module derived, the next sibling and the spawn time, [Described components](architecture.md#described-components). For an agent's tools over a world it is [cog's tools](architecture.md#cogs-tools), under A world, [Offering a tool](architecture.md#offering-a-tool) and, for one component read or written by itself, [A prefab's file](architecture.md#a-prefabs-file). For skeletal animation it is [Skeletal animation](architecture.md#skeletal-animation), and what [Hooks](architecture.md#hooks), [Scene](architecture.md#scene) and [Skeletons, skins and clips](architecture.md#skeletons-skins-and-clips), under Models, say of it. For terrain it is [Terrain](architecture.md#terrain), and what [Composition](architecture.md#composition), [Files](architecture.md#files), [Decoders](architecture.md#decoders), [Graphics](architecture.md#graphics-gfx), [Scene](architecture.md#scene), [A shader of the game's own](architecture.md#a-shader-of-the-games-own) and [Resources](architecture.md#resources) say of it and of what it brought. For morph targets it is [Morph targets](architecture.md#morph-targets), and what [Scene](architecture.md#scene), under Morphing, and [Models](architecture.md#models) say of them. For levels of detail it is [Levels of detail](architecture.md#levels-of-detail) and the rest of [Scene](architecture.md#scene), and [Levels in a file, and those cog makes](architecture.md#levels-in-a-file-and-those-cog-makes), under Models. For shadows it is [Shadows](architecture.md#shadows) and the rest of [Scene](architecture.md#scene). For settings it is [Settings a game changes](architecture.md#settings-a-game-changes), and what [Scene](architecture.md#scene), [Models](architecture.md#models), [Skeletal animation](architecture.md#skeletal-animation), [Morph targets](architecture.md#morph-targets), [Terrain](architecture.md#terrain) and [Resources](architecture.md#resources) say of each. For fog it is [Fog](architecture.md#fog) and the rest of [Scene](architecture.md#scene), and what [Terrain](architecture.md#terrain) and [What an artist ticks in Blender](architecture.md#what-an-artist-ticks-in-blender) say of it.
- The public contract is [api.md](api.md). It changes with the headers, ticket by ticket, as the build lands. The [API surface](#the-api-surface) below is what each map adds to it, and until a map's tickets land, what api.md will hold. That of prefabs and JSON, that of glTF, that of saves, that of an agent's tools over a world and that of skeletal animation are built, and api.md has them, as it has those of terrain, of morph targets, of levels of detail, of shadows and of settings. That of fog is being built.
- v0.3.0 is made of maps, one a feature, as the [Roadmap](architecture.md#roadmap) lists them. Each map's docs ticket adds its part under every heading below, beside those there, and its stories go on from the last number. Here so far:
  - **prefabs and JSON,** every decision of the map [cog: prefabs, a set of entities kept as a value and put into a world as often as a game asks](https://github.com/dvoyni/cog/issues/2116) and of [json: one reader for glTF, prefabs, localization and MCP, vendored or cog's own, and where it lives](https://github.com/dvoyni/cog/issues/2131).
  - **glTF models,** every decision of the map [cog: glTF models, a file's meshes, materials and nodes loaded and put into a world](https://github.com/dvoyni/cog/issues/2115).
  - **a world's save,** every decision of [ecs: a world saved and loaded](https://github.com/dvoyni/cog/issues/2150), which stands alone, under no map.
  - **an agent's tools over a world,** every decision of [mcp: an agent's tools over a world, its entities and components read and changed](https://github.com/dvoyni/cog/issues/2151), which stands alone too.
  - **skeletal animation,** every decision of the map [cog: skeletal animation, a model's skins and clips played, blended and asked for a joint's place](https://github.com/dvoyni/cog/issues/2117).
  - **terrain,** every decision of the map [cog: terrain, a large landscape in seamless chunks, simpler with distance and painted with blended materials](https://github.com/dvoyni/cog/issues/2332), and what it brought for any game: materials' files and variants for every shader, texture arrays and cubemaps from files, scene's measure of detail, and an entity drawn several times.
  - **morph targets,** every decision of the map [cog: morph targets, a mesh's shape moved between the ones its model holds](https://github.com/dvoyni/cog/issues/2118).
  - **levels of detail,** every decision of the map [cog: levels of detail, a mesh drawn simpler the smaller it stands on the screen](https://github.com/dvoyni/cog/issues/2123).
  - **shadows,** every decision of the map [cog: shadows in the forward pipeline, from the sun and from spot lights](https://github.com/dvoyni/cog/issues/2119).
  - **settings,** every decision of [cog: what v0.3.0's 3D decides by a number, as settings a game can change](https://github.com/dvoyni/cog/issues/2525), which stands alone, under no map: what the parts above decided by a fixed number, and a card that faces the camera fully.
  - **fog,** every decision of the map [cog: fog, a scene fading into a colour with distance](https://github.com/dvoyni/cog/issues/2122).
- This spec restates none of the behaviour. It adds:
  - the user stories;
  - the API surface api.md is built to;
  - the build order and the seams the tests use;
  - what proves each part.

  For everything else it points into architecture.md.
- If this spec and the docs disagree, the docs win, and this spec is corrected.

[spec-v0.2.0.md](spec-v0.2.0.md) frames what is there before it.

## Problem Statement

**Prefabs.** A game makes each thing it has many of, a turret, a bullet, a menu's row, by its own code, one entity at a time.
- What a turret is lives in that code. An artist, an agent or a tool cannot make one or change one without a build.
- A thing of several entities names its own, a turret its barrel, and each copy must name its own again. Every game writes that by hand, and gets it wrong once.
- Putting many in at once is slow where it matters: 1000 of 50 entities take 4.2 ms by a creation an entity, and scene's first update after them 13.3, and 28.2 on the web.
- A 3D model is a tree of entities with meshes and materials. A loader that reads one off the game's thread has nowhere to put it, since there is no world there.
- A label, a text field and an animation each hold something of one entity's own, so a plain copy of their values shares what must not be shared, or plays from the wrong moment.

cog cannot see inside a component: it is bytes. So nothing of cog's can write a game's entities to a file, read them back, or show them to an agent.

**A world's save.** A player quits in the middle of a level and wants it back as it was.
- A game walks its own components, writes each out by code of its own and puts it together again, with every reference between entities led to the new ones by hand.
- Some of what is on an entity scene and ui put there. Written out with the rest it comes back as the game's own, and ui never takes it away again.
- An update of the game adds a component and drops another, and the save of last week must still load.

**An agent's tools over a world.** An agent attached to a running game sees its picture, its ui and its voices, and nothing of the state behind them.
- Why a turret does not fire is in its components, which no tool shows. Each game would write a tool of its own for each thing it has.
- To try another range, or to set up the moment a bug needs, the agent changes the code, builds the game and plays it there again.

**JSON.** A game's levels, its settings and its server's answers are JSON, and so are glTF, prefabs' files, localization's strings and MCP's messages.
- cog has two parsers of its own, in localization and in MCP, neither for a game to call, and a game brings a third.
- A third-party reader is 32 KB on the web and holds a level's file several times over in memory.

**glTF.** A 3D game's models come from Blender and from packs, as glTF, and cog cannot read one.
- A game would write its own loader: find a library, turn its nodes into entities, its vertices into cog's layout and its materials into cog's shaders, and do it again for every case a real file holds. A fifth of the free packs' files break the specification somewhere.
- `lit` lacks what those materials say: a texture that glows, one that darkens corners, a leaf cut out of its square. And metal in a scene with one flat ambient light looks like black plastic.
- An artist has no way to say in Blender that this object is where the enemies come from.
- A level of 54 MB holds the web's one thread for 82 to 98 ms at a time as it loads, so a loading screen stands still, and its images all stand decoded in memory at once.

**Skeletal animation.** A character walks, turns its head and holds a sword, and a chest opens. cog loads the model and shows it standing still.
- Its skin stands in the pose it was bound in, arms out, and its clips are not read. Its 40 bones are 40 entities that move nothing.
- To play one clip a game would write it all: the keys read, the joints' poses, the skinning, in the shader too, and the fade from a walk to a jump. Mixed carelessly, limbs shrink and feet slide.
- A game must know where the hand is as it updates, to strike with it, and the sword must not trail the hand by a frame.
- A thousand characters, or a hundred on the web, must leave the frame to the game.
- What a character plays belongs in a save and in a prefab's file, as the rest of it does.

**Terrain.** A 3D game wants land: hills a player walks over and sees to the horizon, with grass that turns to rock.
- As one mesh, 4 × 4 km with a height every metre is 33 million triangles. Cut into meshes by the game it needs levels, and where two levels meet the land cracks open, or jumps as the camera moves.
- One texture stretched over it is a blur, and one repeated has no paths, no shores and no cliffs. No shader of cog's blends several.
- The ground must be asked for: where a foot stands, which way a slope leans, what a shell hits, on a server without a GPU too. And it must change, where the shell went off.
- The tools that make land write one large picture of heights, in 16 bits, which cog reads in 8, with no range in metres. Cut by hand into pieces, the edges differ.

**What a material can say.** Each thing drawn in a way of its own needs code.
- A material is made in code alone. A look an artist tries out, another shader, another roughness, is a build.
- `lit` drops what a mesh and a material lack, by a table of its own. A game's own shader cannot: it pays for each texture, or is copied for each case.
- One number of a shader's own is set by handing over its whole struct again.

**Many images as one.** A shader that picks one of twelve grounds needs them in one texture array, and a sky needs a cube. gfx makes both from pixels, so a game decodes the images itself, all at once.

**Simpler with distance.** Each thing that has a simpler form would choose it by a rule of its own, and a player's one setting for a weak machine would have to reach them all.

**A plugin that draws.** What a plugin gives an entity as it is drawn is joints' matrices alone. One that has a thing drawn in many places, or with textures of its own, must leave scene and lose what scene does: culling, layers, tint, a second camera.

**Morph targets.** A face smiles, blinks and speaks, a body is fat or thin, a flag waves. Artists make such shapes in Blender, as shape keys, and a model's file holds them, each as how far it moves every vertex. cog leaves them out.
- A model with a face stands with the one it was exported with, and a clip that talks moves nothing.
- A face is several meshes, a head, teeth, brows, each with a list of its own, tied together by names alone. A game would set one smile on each of them, by a number that changes with every export.
- A face has 43 to 175 shapes, with 25 to 40 on at once as it speaks. Each vertex added up in the shader, in every pass, is what a weak GPU has no time for, and 17 faces take 166 MB as their files hold them.
- A shape grows past its mesh's box, and is cut off at the picture's edge.

**Levels of detail.** A thing far away is drawn with every triangle it has close by.
- 10,000 props, a fifth of them dense, seen by one camera and three shadows are 47 million triangles, most of them in things far away. They take a small desktop GPU 48 ms, and 2000 of them a phone 170.
- A model is drawn a pixel large, and smaller still, where nobody can see it.
- An artist who makes a simpler tree for far away, or a picture of one on a card, has no way to say so, and a file that holds both is drawn with both on top of each other.
- A game that swaps meshes by its own distances does so for one camera alone, pops at every change, and draws a shadow of another shape than the thing.
- Making simpler meshes by hand for each model is work that small games leave undone.

**Shadows.** Nothing in a scene darkens anything else.
- A box stands on the ground as if it floated over it, and the sun lights a room through its walls.
- `cog_light` has `cast_shadows`, and nothing reads it.
- A game that draws shadows itself fits a map to what the camera sees, keeps its edges from crawling, keeps stripes off every surface and picks which lamps get a map, and then writes `lit` and terrain's shader anew to read it.
- A shader of the game's own that moves its vertices or cuts holes would need a second one that casts.
- Shadows drawn with no care are the dearest thing in a frame: over 10,000 props they take a small desktop GPU from 8 ms to 21.

**Settings.** What is above decides by numbers that suit one game and not another.
- Where a level of detail takes over, how cog makes one, how fine land is drawn and where its colour picture begins are constants in cog's code.
- A few have a setter each, and none of those can be read back for a page of options.
- How sharply a terrain's grounds meet compiles a shader for each value, so a game cannot try values as it runs.
- A card turns about the upright axis alone, so smoke seen from above is a line.

**Fog.** A world ends where its camera stops looking.
- Land has an edge, and what lies past the far plane is cut off in a straight line.
- A far hill is as strong in colour as a near one, so a wide place looks small.
- A valley in the morning, smoke over a marsh and the green under water cannot be had.
- A game that writes fog itself writes `lit`, terrain's and the sprites' shaders anew, turns sparks into grey squares as it mixes them, and has a line where the land meets the background.

## Solution

**Prefabs.** A game describes its components' fields once, in a table, as cog's own are. It then keeps any set of entities as a prefab, made by the commands that make living ones, in code, by a loader, or in a JSON file, and one command puts any number of copies into a world, each pointing at its own parts.
- A prefab is a resource like any other: got by an id, loaded ahead, shared and unloaded.
- One prefab goes inside another, and a file changes parts of a model by their names, so a model exported again keeps the game's own components.
- Copies share every resource. An entity's own string and the moment it appeared are the two things cog gives each for itself, and an input's text and an animation's start come from them.
- Every new entity is cheaper to scene, a prefab's or not.
- The same descriptions serve a world's save and an agent's tools, both below.

**A world's save.** One call writes a world, or the entities a game lists with all below them, as one JSON value among data of the game's own, and another reads it from the middle of the game's file into a command buffer.
- It is the form of a prefab's file, written and read by the same code, so the descriptions a game has serve it, and an older save loads as an older prefab's file does.
- What the game marks with a tag is left out, and so is what scene and ui derived, which they tell ecs themselves.
- A damaged save changes nothing, and a running animation goes on from where it was.
- cog touches no file: where the text goes is the game's.

**An agent's tools over a world.** Six tools of ecs's own, three that look and three that change, over the components a game has described already. A game with MCP and its tools registered gets them with no new line, and one without carries none of them.
- An agent lists the worlds, walks the tree a level at a time or searches it by components, and reads an entity's values, with what a module derived and what is not described told apart.
- It changes the fields it names and no other, adds and removes components, puts in entities from components or from a prefab, and destroys them. What is wrong changes nothing and is told whole.
- A game's own tool takes an object of any keys and a list of strings too, and writes a component as JSON by one call.

**JSON.** One reader and one writer, plain functions in `cog/json.h`, small, strict, with no memory of their own to free but the text written. cog's own files go through them, and a game may use them for its own.

**glTF.** A game makes one more call as it starts, and `ecs_api->prefab_get("hero.glb")` gives the model as a prefab: its nodes entities, with their names, meshes, materials and lights as the artist made them.
- It is put into a world, changed by its parts' names and shared as any prefab, and a prefab's file wraps it with the game's own components.
- What the artist writes on an object becomes the component it names.
- `lit` gains what glTF's materials need, and a mesh without it pays nothing. A pack's materials can be given a shader of the game's own by a file beside the model.
- A copy has a colour of its own, in the same draw as the others.
- A file loads in pieces within a frame's budget, and any loader of a game's own may do the same. The game sets that budget, and how much memory images decode in.
- A 2D game carries none of it.

**Skeletal animation.** A game copies `hero.glb`, gets a motion by the name the artist gave it, and plays it on the id the copy gave. The same calls play a chest's lid.
- Up to 8 motions at once: a walk mixed into a run in step, a shot from the spine up over it, each faded in and out, one cut short with no jump. A shot gives the body back by itself.
- A joint's place is asked by name and answered at once, in view or not. A sword hangs on a hand by one component and never lags. A game turns a head or a spine over what plays.
- A walk of another file plays on any character whose joints have its names, which keeps its own proportions. Armour of another file is worn by it.
- All follows from the scene's clock, so a paused scene stands, a save goes on in mid-stride, and a character nobody sees costs nothing.
- A game's own shader bends a mesh by one more matrix in one line, and one shader serves the body and the sword.
- It is a module of its own, which scene knows nothing of: a plugin may have hooks, moments in its work at which it calls whoever asked to be called. A 2D game carries none of it.

**Terrain.** A game loads `island.prefab.json`, and a landscape stands there, lit and painted, to the horizon.
- An author writes heights and splat maps with the tool they have, says in a small file how wide and how high the land is, and `cogtool` cuts it into terrains whose edges are the same to the bit.
- Terrains stand side by side with no crack, no seam in the light and nothing for the game to call. Far away they are drawn simpler, and nothing jumps.
- Each is painted with up to 8 grounds of a set as large as the author likes; stones stand above sand where they meet, and rock on a cliff is not stretched. Another material turns summer into winter.
- A game asks for a thousand points of the ground at once, casts a ray, digs a crater across the edge of two terrains and paints a path, by calls that know no edge. All of it works with no GPU.
- A game draws land by a shader of its own with two includes.
- It is a module a game registers by itself. One without it carries none of it.

**What a material can say.** `gold.material.json` names a shader, its features, its textures and its values, and `scene_api->material_get` gives it, as any other resource.
- Every shader, a game's own too, is compiled for what it is used with, by the flags it tests itself.
- One value is set by its name in the shader, from a file or from code.
- A model's traits take the same keys, or name such a file.
- A 2D game carries no reader of them.

**Many images as one.** One call makes a texture array of several image files, and one a cube of six, decoded one by one within the limit all images share. An image that does not match the others is named by its number.

**Simpler with distance.** scene tells how many pixels a metre covers at a place in a view, and one number scales that for the whole game.

**A plugin that draws.** As a view is drawn a plugin may have an entity drawn any number of times, each with a number of its own, and give it textures, buffers and flags. All else is scene's, as for a mesh.

**Morph targets.** `mesh_anim_api->morph_set_weight(scene, hero, "Smile", 0.7f)`, once, and the head, the teeth and the brows smile.
- A target is had by the name the artist gave it, on every mesh of the character that has one of that name, clothes put on later among them. One mesh may differ from the rest.
- A clip moves targets as it moves joints, by the same calls, with the same fades and mixes, and a face talks over a body that walks. The game's own weight stands in place of a clip's, target by target, until it is let go.
- The GPU moves the vertices once a frame, only those of what is seen, and any number of targets at once. A mesh keeps only what each target moves.
- A shape bends with its joints after, stays within its box, and draws in `lit`, in `unlit` and in a game's own shader, by one line.
- A mesh made in code has targets by the call the loader of models makes.
- A game that does not make the 3D call pays next to nothing for it.

**Levels of detail.** A model loaded is drawn simpler far away, with nothing done by the game or the artist: cog makes up to five simpler levels of each mesh as the file loads.
- Each view picks by how many pixels large the thing stands in it, so a second camera, a zoom and a small window each get what fits. The game's `detail` moves it all.
- One level fades into the next, each keeping the pixels the other drops, so the change is not noticed. A shadow shows the level its camera does.
- An artist who wants other levels names the objects `Tree_LOD0`, `Tree_LOD1` and lays them over each other. The last may be a card, a picture that turns to face the camera.
- In code a game gives a list of meshes in place of one, or has cog make it from one mesh.
- What stands under a pixel large is not drawn, and a game says otherwise for all things or for one.
- Characters and faces get simpler too, and still bend and smile.
- A game's own pipeline gets all of it from `scene_api->draw`, and a game's own shader fades by one line.

**Shadows.** A light with `cast_shadows` casts, and the game writes nothing more.
- The sun's shadows reach 500 m, sharp near the camera and coarser far off, in up to four cascades. Spot lights cast too, the 8 largest on the screen of any number.
- Everything solid casts, by the same placing of vertices it is drawn with: leaves with their holes, characters in their pose, land, and what a game's own shader moves. One component takes a thing out.
- `lit`, terrain and every shader that calls `cog_lighting` receive with no change. A shader that wants a shadow by itself asks `cog_shadow`.
- A lamp in a still room costs next to nothing, since its map is kept until something in it changes.
- Every number is a setting with a default, for the game by one call and for a camera by a component. A phone's game sets a few.
- A pipeline of the game's own has the same shadows by one call before its picture.
- A game with no light that asks pays nothing it could measure, and a 2D game carries next to none of it.

**Settings.** Each feature has one struct of its numbers, which a game reads, changes and sets whole, with what was fixed as its defaults.
- Levels of detail, the levels cog makes, the loading of models, terrain and `mesh_anim` have one each, in the shape of shadows'.
- A model's traits set what is the loader's for that model alone, key by key.
- How grounds meet and are laid is set by the material's vars, which compile nothing.
- `FACE_CAMERA_FULLY` has a card face the camera from above and below too.
- A game that sets nothing looks as it did.

**Fog.** A camera's entity is given `cog_fog`, and what it sees fades with distance.
- It is set by the distance at which half is hidden, so its three forms can be tried one after another.
- It may lie low, in a valley or on the ground, with the hills standing out of it.
- Meshes, land, sprites and texts take it, each blending in its own way, and the background with them, so nothing has an edge.
- A beacon takes less by its material, and a name over a head none.
- A sky, a shader and a pipeline of the game's own have it by a line each.
- Every number changes while the game runs. A camera without it pays nothing.

## User Stories

Components described:

1. As a game developer, I want to describe a component's fields once, in a table beside its struct, so that files, saves and an agent's tools can hold it with no code of mine for each.
2. As a game developer, I want the macro that fills a row to refuse a field of another type as it compiles, so that a changed struct does not quietly write wrong data.
3. As a game developer, I want only what I declare to be kept, so that a scratch value, a pointer or a voice never lands in a file.
4. As a game developer, I want a default value for the whole component, so that a file says only what differs and an older one still loads.
5. As a game developer, I want fields that tools may read and no file holds, so that an agent sees what my update works out.
6. As a game developer, I want enums and flags written by name, so that a file can be read and survives a reordered enum.
7. As a game developer, I want to be told why a description is refused, so that a wrong table is found as the game starts.
8. As a plugin author, I want to describe a resource by what it is made from, so that files can hold it in place.
9. As a binding author, I want a description to be plain data and to read any component's back, so that my language makes its table from its own types.
10. As a developer who composes a game, I want cog's components to have their ids as soon as their plugins are registered, so that a loader finds them before there is a scene.

Prefabs made:

11. As a game developer, I want the function that puts a turret into a world to make a prefab of it unchanged, so that I write it once.
12. As a loader author, I want to make a prefab on a loader's thread into an id's handle, so that a model or a level loads as any resource does.
13. As a game developer, I want to name a prefab's entities, so that I can find a barrel in a model I did not write.
14. As a game developer, I want a prefab that is put together wrongly to fail with the entity and the component named, so that I fix it without a debugger.
15. As a game developer, I want to read a prefab's values with no copy made, so that a shop shows a turret's price before one is built.
16. As a game developer, I want one prefab inside another, so that a tower holds two turrets.
17. As a game developer, I want a component to name another prefab, so that a turret knows its bullet, and holding it loads nothing.

Copies:

18. As a game developer, I want one command to put a thousand copies in, each at its own place, so that a wave costs a call.
19. As a game developer, I want each copy's entity fields to name its own entities, in my components as in cog's, so that a turret turns its own barrel.
20. As a game developer, I want the ids of each copy's root and of the parts I name at once, so that I can change them in the same buffer.
21. As a game developer, I want a component I give to replace the root's own, so that a copy stands where I say and under the parent I say.
22. As a game developer, I want to copy one part with all below it, so that one prop comes out of a kit.
23. As a game developer, I want a copy to be ordinary entities, so that I change, animate and destroy it as any other.
24. As a game developer, I want a copy of a prefab not loaded to make nothing, say so and start loading it, so that a late bullet is no crash.
25. As a game developer, I want a level's prefab loaded with every prefab it names, and to know when all are there, so that a loading screen is one call and one question.
26. As a game developer, I want to unload exactly what that load reached, so that a level's end leaves nothing and takes nothing of another's.

What a copy has of its own:

27. As a game developer, I want a component's string to be the entity's own, copied and freed by cog, so that each player has a name with no allocator of mine.
28. As a game developer, I want a string kept once for the process, so that a thousand entities share a name for a pointer each.
29. As a game developer, I want a copy's animation to start as it appears, so that a hundred explosions do not all show their last frame.
30. As a game developer, I want a component to know when it came onto its entity, so that a bullet's age needs no code.
31. As a player, I want two fields of one menu, made from one prefab, to take what I type apart.
32. As a game developer, I want an input to hold its string and ui to make its text, so that a form is prefabs and no texts to destroy.

A prefab's file:

33. As a game developer, I want to write a prefab in a JSON file by hand, so that a turret changes with no build.
34. As a game developer, I want a label's words, font and style in that file, so that a dialog is one file.
35. As a game developer, I want to copy a model into a prefab's file and add my components to it and to its parts by name, so that the artist and I each have a file of our own.
36. As an artist, I want to export a model again without breaking the files around it, a part I removed being told of and skipped.
37. As a game developer, I want an older file to load in a changed game, each thing that no longer fits told with its file and line.
38. As a game developer, I want a file whose form is broken to fail with its line, so that half a level never loads.
39. As a tool author, or an agent, I want a prefab recorded by commands written out as its file's JSON, so that a script makes levels.
40. As a loader author, I want to read one component from JSON of my own, so that an artist's custom property on a node becomes a component.
41. As a game developer whose game has no such files, I want to carry neither their loader nor their writer.

JSON:

42. As a game developer, I want to read my levels and my server's answers with cog, so that I bring no library.
43. As a game developer, I want one check at the end to tell me a file was wrong and at which line, so that reading is not half error handling.
44. As a game developer, I want a `double` and a 64-bit number to come back exactly as they were written, so that a save is not a little wrong each time.
45. As a game developer, I want to write JSON with the commas and escapes done for me.
46. As a web developer, I want to pay for the reader, the exact `double` and the writer only where I call each.

Speed, and other languages:

47. As a game developer, I want scene's first update of many new entities to cost about a third of what it did, so that a wave or a level drops no frame.
48. As a game developer, I want to add several components to entities in one move, so that dressing them does not cost a move for each.
49. As a loader author, I want to be called again once the resources I need are made or have failed, so that I build on what is inside them with no thread waiting.
50. As a game developer in Zig, I want a component described from its struct alone, and a copy made as an entity is.

Models:

51. As a game developer, I want a `.glb` or a `.gltf` loaded by its path as any resource, so that a model an artist gave me is on the screen in a few lines.
52. As a game developer, I want a model to be a prefab, so that I put it in, copy it by the hundred, wrap it in a file and search it by what I know already.
53. As a game developer of a 2D game, I want to carry no reader of models, so that my web build stays small.
54. As a game developer who forgot the call, I want the error to name it.
55. As a game developer, I want the parts of a model found by the names the artist gave them, so that a new export breaks nothing.
56. As a game developer, I want a model of several materials to give me each part by its material's name, so that I change the glass and not the car.
57. As a game developer, I want the vertices exactly as they are in the file, so that a shader or a tool of mine may rely on them.
58. As a game developer, I want a free pack's files to load though they break the specification somewhere, with a warning where something is lost.
59. As a game developer, I want a damaged file to fail with the place named, and never to crash the game.
60. As a game developer, I want files packed by meshopt read with no call of mine, so that a level is smaller to download.

Materials and images:

61. As an artist, I want my materials to look in the game as in Blender: a normal map, occlusion, a glow, a leaf cut out, two sides or one.
62. As a game developer, I want a texture I do not set to cost nothing.
63. As a game developer, I want metal to look like metal before a scene has an environment.
64. As a game developer, I want models that name one image to share its texture.
65. As a game developer, I want to be told which image is a normal map loaded as colour and what to write beside it, or to have a tool write it for a whole folder.
66. As a game developer, I want a wall whose picture is missing still to stand there.
67. As a game developer, I want a pack's water on my own shader, named in a file beside the model, so that nobody edits the pack.
68. As a shader author, I want the material's values and textures under `lit`'s names, so that one shader serves every model.
69. As a game developer, I want one copy darkened or flashed white with no material of its own, so that a hundred units stay one draw.

What an artist says:

70. As an artist, I want to write a component on an object in Blender, so that a spawn point, a team or a door is placed where I see it.
71. As an artist, I want a button to name its door by the door's name.
72. As an artist, I want my lights in the game as bright as in Blender.
73. As a game developer, I want a camera in a file to do nothing unless it is marked, so that a prop does not take the screen.
74. As an artist, I want one table of what to tick in Blender's export.

Large files:

75. As a player, I want the loading screen to move while a level loads, on the web too.
76. As a game developer, I want one budget for all that loading takes of a frame, uploads included, high behind a loading screen and low in play.
77. As a game developer, I want a limit on the memory images decode in, so that a level does not run a phone out of it.
78. As a player, I want a progress bar that moves within one large file.
79. As a loader author, I want to split my loader's work over workers and frames by one call, so that a format of mine loads as smoothly as cog's.

Worlds saved:

80. As a player, I want to save in the middle of a level and find it as I left it, every enemy, its aim and its half-played animation.
81. As a player, I want my save to load after the game was updated.
82. As a player, I want a save that is damaged to be refused and my running game left as it was.
83. As a game developer, I want my components saved with cog's by the descriptions they have, with no code of mine for each.
84. As a game developer, I want the world to be one value in a file of my own, so that the score, the settings and a version number stand beside it.
85. As a game developer, I want to put the text where I like, a file, a server or a store's cloud.
86. As a game developer, I want to save a room, or the player alone, with all below it, so that a level is kept as the player leaves it.
87. As a game developer, I want one tag to leave out the HUD and all inside it.
88. As a game developer, I want what scene and ui worked out left out, so that a loaded interface is ui's to change, as before.
89. As a game developer, I want a label's words, the order of siblings and every reference between entities to come back.
90. As a game developer, I want what no longer fits told with its line and skipped, and to turn an old component into a new one by a query of mine.
91. As a game developer, I want a load to add to the world I give it and to give me its roots, so that I decide what is emptied, and when.
92. As a game developer, I want to read a level's file straight into a world, with no prefab kept in memory.
93. As a game developer, I want a save read on a job's thread, so that a large one drops no frame.
94. As a plugin author, I want to say which components my plugin put on an entity, so that saves and tools take none of them for the game's.
95. As a web developer, I want to pay for the writing and the reading only where I call each.

An agent in a world:

96. As an agent, I want to list a game's worlds and what each is full of, so that I know which is the game's and which the ui's.
97. As an agent, I want to walk a world's tree a level at a time, so that thousands of entities do not flood my answer.
98. As an agent, I want to find entities by the components they have and lack, with the values I name beside them, so that I compare every turret in one call.
99. As an agent, I want to see all of one entity, what a module derived and what cog knows only by name among it, so that I know what I may change.
100. As an agent, I want to look into the element I found by its text, by the id I have of it.
101. As an agent, I want a number that is none, or a resource with no id, shown as it is, since it is often the bug.
102. As an agent, I want to change one field and leave the rest, so that I try a value with no build.
103. As an agent, I want a change that is wrong refused whole, with every problem named, so that I mend it in one go.
104. As an agent, I want to put in an entity from components, from a prefab or from both, under a parent I name, so that I set up the moment a bug needs.
105. As an agent, I want to destroy an entity with all below it, and to hear how many went.
106. As a game developer, I want an agent to see my components by the descriptions they have for prefabs and saves, with no code of mine for each.
107. As a game developer, I want what an agent changes seen by my queries as my own changes are, so that my game goes on as if it had made them.
108. As a game developer, I want a tool of my own to take an object of any keys or a list of strings, and to write a component as JSON.
109. As a game developer, I want what players get to carry none of it.

Skeletal animation:

110. As a game developer, I want to play a clip on a model's copy by the name the artist gave it, so that a character walks in one call.
111. As a game developer, I want one motion to fade into the next over a time I give, and a fade cut short not to jump, so that a player may change their mind at any moment.
112. As a game developer, I want a walk and a run mixed by weights, their feet in step, so that a character moves right at any speed.
113. As a game developer, I want a motion on a part of the body, so that a character shoots while its legs run on.
114. As a game developer, I want a shot to give the body back by itself, so that I need not watch for its end.
115. As a game developer, I want to ask where a joint is, in my update and out of view, so that a blow lands where the hand is.
116. As a game developer, I want a sword to stay in a hand with no work of mine each frame.
117. As a game developer, I want to turn a head or a spine over what plays, and to let go of it exactly.
118. As a game developer, I want one library of clips to serve many characters, each keeping its own proportions.
119. As a game developer, I want to load a file of clips without the body it brings along.
120. As a game developer, I want to put armour on a character and take it off, from another file too.
121. As a game developer, I want a chest, a windmill and a figure of rigid parts played by the calls a character is.
122. As a game developer, I want a character's place to stay mine, whatever its clips move.
123. As a player, I want a save to bring back a character in mid-stride and mid-fade, its head still turned.
124. As a player, I want a character that lies down or leaps not to vanish at the screen's edge.
125. As an artist, I want what I hang on a bone in Blender, a sword, a light or an empty, to hang on it in the game.
126. As a game developer, I want my own shader to bend a mesh by one line, and to draw the parts of the model that do not bend too.
127. As a game developer, I want to give an entity a box of its own, so that my waving flag does not vanish early.
128. As a game developer, I want to make skeletons, skins and motions in code, by the calls the loader makes.
129. As a game developer, I want a thousand characters on a desktop, or a hundred on the web, to take a small part of a frame, and those out of view nothing.
130. As a developer, I want the profiler to tell how many characters were posed and how long it took.
131. As a plugin author, I want to call others at a moment of my plugin's work, and to be called at another's, without either knowing the other.
132. As a game developer of a 2D game, I want to carry none of it.

Terrain:

133. As a game developer, I want a landscape loaded by one call, so that a level's land is a file as its models are.
134. As a game developer, I want to make a terrain from an array of my own code, so that my game generates its land.
135. As a player, I want land to the horizon with no crack in it and nothing that jumps as I move.
136. As a player, I want no line in the light or in the grass where two terrains meet.
137. As a game developer, I want to make and destroy each terrain as any object, so that my game keeps only the land around the player.
138. As a game developer, I want to ask for the ground at a thousand points at once, so that my trees stand on it.
139. As a game developer, I want to know which ground a foot stands on, so that a step sounds right.
140. As a game developer, I want to know where a ray meets the ground, so that a click and a shell land where they should.
141. As a game developer, I want a server to answer the same as a player's machine, with no GPU.
142. As a game developer, I want to dig a crater and to paint a path across the edge of two terrains by one call, and to see it in the same frame.
143. As a game developer, I want to open a hole in the ground and put a cave's mesh in it.
144. As a game developer, I want to keep a player's changes to the land in my own save.
145. As an artist, I want to paint with grass, rock and sand that blend, with stones that stand above the sand.
146. As an artist, I want rock on a cliff not stretched, with nothing to turn on.
147. As an artist, I want a ground's pattern not to be seen to repeat, and one picture of my land for far away.
148. As an artist, I want to give one large land to a tool, and have it cut into terrains that match, each with only the grounds it uses.
149. As an artist, I want to change a whole landscape from summer to winter by one material.
150. As a game developer, I want to draw land by a shader of my own, with levels, holes and grounds by an include.
151. As a game developer, I want land of 4 × 4 km drawn on a weak GPU and in a browser with time left for the game.
152. As a developer, I want the profiler to tell how many patches were drawn, and how long choosing them and following changes took.
153. As a game developer of a game without terrain, I want to carry none of it.

Materials' files, vars and variants:

154. As an artist, I want a material in a file, its shader, its textures, its colours and its numbers, so that I try a look with no build.
155. As a game developer, I want to change one value of a material by its name, so that a lamp glows brighter in one line.
156. As a game developer, I want my own shader compiled without what a mesh or a material does not have, as cog's is, so that one source serves all.
157. As a game developer, I want a shader's extras turned on by a material, so that those without them pay nothing.
158. As a game developer, I want a cutoff to work in my own shader.
159. As an artist, I want to say the same things of a model's materials in the file beside it, or to give the model a material of its own file.
160. As a game developer, I want a mistake in such a file told with its line.

Texture arrays and cubemaps from files:

161. As a game developer, I want one texture array made of several image files, so that a shader picks one by its number.
162. As a game developer, I want a cube made of six image files.
163. As a game developer, I want to hear which image does not fit the others, by its number.

Scene's measure of detail:

164. As a player, I want one setting that has everything drawn simpler, so that my old machine keeps up.
165. As a player, I want what I look at through a scope to be as fine as if I stood there.
166. As a plugin author, I want scene to tell how large a thing stands on the screen in a view, so that my plugin chooses its form as cog's do.

An entity drawn several times, and lights:

167. As a plugin author, I want an entity drawn in many places in one draw, each told apart by a number, with all that scene does for it.
168. As a plugin author, I want to give an entity textures of my own as it is drawn, and to choose its shader's variant.
169. As a game developer, I want a lamp that does not reach a point to cost nothing there.
170. As a game developer, I want numbers kept in a PNG read exactly, on the web too.

Morph targets:

171. As a game developer, I want to set a smile once, by its name, on the character, so that its head, its teeth and its brows follow.
172. As a game developer, I want clothes put on later to take the body's shape, so that a fat hero does not show through a coat.
173. As a game developer, I want one mesh to differ from its character, so that one piece of clothing is wide and the rest is not.
174. As a game developer, I want to let a target go, and not only set it to 0, so that the clip that moves it shows again.
175. As a game developer, I want a list of the targets that a character's meshes have, so that my character creator makes its sliders from it.
176. As a game developer, I want weights below 0 and above 1 kept, so that one target serves a pair of opposites.
177. As an artist, I want the speech I animated in Blender played by its name, on another file's character too.
178. As a game developer, I want a face played over a body that walks, with a fade of its own, so that a character talks as it goes.
179. As a game developer, I want a blink to leave the mouth talking.
180. As a game developer, I want my own weight to win over a clip's, so that a character smiles whatever it plays.
181. As a game developer, I want a flag or a lone head to play its clip by the calls a character does.
182. As a player, I want a face not to vanish at the screen's edge, and a click on it not to miss.
183. As a player, I want a save to bring back the face I made and the expression it had.
184. As a shader author, I want my own shader to take a mesh's shape by one line, and to draw the parts of the model that have no targets too.
185. As a game developer, I want to make a mesh with targets in code, so that what my game generates changes its shape as well.
186. As an artist, I want to be told what in Blender's shape keys does not reach the game.
187. As a player, I want ten faces that speak at once, or a crowd each of a build of its own, on a weak GPU and in a browser.
188. As a developer, I want the profiler to tell how many meshes and vertices were moved.
189. As a plugin author, I want to give a mesh a flag for its shader and data of my own that goes with it, and to move the vertices of what a view shows, without scene knowing what they are.
190. As a game developer of a 2D game, I want to carry none of it.

Levels of detail:

191. As a game developer, I want the models I load drawn simpler far away without asking for it, so that a full field runs on a weak GPU.
192. As an artist, I want to name my simpler meshes and lay them over the full one, so that the game shows each where I meant it.
193. As an artist, I want to say at how many pixels a level takes over, and a good guess where I say nothing.
194. As an artist, I want a tree's trunk and leaves to give way to one card together, so that no trunk stands in its own picture.
195. As an artist, I want a card that turns to face whoever looks at it, and crossed cards that stand still.
196. As an artist, I want to be told by the object's name what is wrong with a level, and the model to load all the same.
197. As a game developer, I want to give an entity a list of meshes in code, each with the size under which it is drawn.
198. As a game developer, I want cog to make the simpler meshes of what my game generates, by one call.
199. As a game developer, I want a level to have a material of its own.
200. As a game developer, I want a list named by its id in a prefab's file, a save and an agent's tools, as a mesh is.
201. As a player, I want no thing to pop or flicker as I walk past it.
202. As a player with two cameras on the screen, I want each to show what fits it.
203. As a player, I want a thing's shadow to fit the thing.
204. As a player, I want what I click on to be hit the same near and far.
205. As a game developer, I want what is too small to see left out, and my beacon drawn however far away it is.
206. As a game developer, I want shorter fades, or none, on a phone, by one call.
207. As an author of a render pipeline, I want levels from scene's draw with nothing to do, and a shadow's pass to take the simplest where I ask.
208. As a shader author, I want my shader to fade by one line, and to lose nothing but the fade where I leave it out.
209. As a plugin author, I want to know which mesh each row of a view draws, and what I draw for an entity to fade with it.
210. As a player, I want a crowd far away to still walk, with elbows that bend, and a fat hero to stay fat.
211. As a player, I want no time spent on a smile too far away to see.
212. As a game developer, I want to turn the making of levels off, for one model or for all.
213. As a developer, I want the profiler to tell how many triangles a frame drew.
214. As a game developer of a 2D game, I want to carry next to none of it.

Shadows:

215. As a game developer, I want a light to cast once I say so on it, with nothing else to write.
216. As a player, I want shadows sharp at my feet and still there on the far hill.
217. As a player, I want no edge to crawl as I move or look around, no stripes on a wall, and no light through it.
218. As a player, I want a thing behind me, or outside the picture, to cast into it.
219. As a game developer, I want street lamps, torches and headlights to cast, and as many of them as I like to ask, the ones that matter casting.
220. As a player, I want no lamp's shadow to flicker as I walk down a street.
221. As an artist, I want leaves to cast with their holes, a figure in its pose, and a face in its shape.
222. As an artist, I want to say in Blender which lamp casts and which thing does not.
223. As a game developer, I want to take one thing out of casting, such as a lamp's shade or the sky.
224. As a game developer, I want a thing to show its shadow alone, such as the player's own body.
225. As a game developer, I want the land to cast and to receive.
226. As a game developer, I want to change how far shadows reach, how soft, how fine and how many they are while the game runs, and to read what they are for a page of options.
227. As a game developer, I want a camera to have shadows of its own, or none, for a minimap, a split screen or a weapon in the hand.
228. As a game developer, I want a game seen from above, by an orthographic camera, to have shadows as good as any.
229. As a game developer, I want a game with two suns to have both cast.
230. As a game developer, I want a still scene to pay for its shadows once.
231. As a shader author, I want my shader to receive by the lighting it calls already, to cast with nothing written, and to ask for a shadow by itself.
232. As an author of a render pipeline, I want cog's shadows by one call, with my own bindings beside them.
233. As a plugin author, I want what I draw for an entity culled and kept in a light's map as meshes are.
234. As a game developer, I want to be told which call is missing where a light asks and nothing casts.
235. As a game developer of a phone's game, I want to know what to set and what each setting saves.
236. As a developer, I want the profiler to tell how many maps were drawn and how many were kept.
237. As a game developer of a 2D game, I want to carry next to none of it, and to wait for none of it.

Settings:

238. As a game developer, I want to change how levels of detail are picked and how they change while the game runs, and to read what they are for a page of options.
239. As a game developer, I want to say how far off each level cog makes may be and how many there are, for all models, for one and for a mesh made in code.
240. As an artist, I want one model's levels, lamps, glass and curves set in a file beside it, and the rest left to the game.
241. As a game developer, I want land drawn finer or coarser with everything else as it was, and its colour picture to begin where my game needs it, with no crack for it.
242. As an artist, I want to try how sharply grounds meet on the running game.
243. As a game developer, I want the boxes of characters that swing wide to be larger, and small smiles kept in a close game.
244. As an artist, I want smoke, a glow or a marker to face the camera from wherever it is seen.
245. As a game developer, I want a wrong number refused with its name, and nothing changed by it.
246. As a game developer who sets nothing, I want my game to look as it did.

Fog:

247. As a game developer, I want a camera to have fog by one component with good numbers in it, and nothing else to write.
248. As a player, I want the land's edge and the far plane's cut hidden, and far hills paler than near ones.
249. As a game developer, I want to say how thick fog is by the distance at which half of a thing is hidden, whatever its form.
250. As a game developer, I want fog in a valley or on the ground, with hills and towers out of it, and no jump as the camera goes through it.
251. As a player, I want the land to go over into the background with no line.
252. As a player, I want glass, sparks, stains, sprites and words to fade as they should, and no spark to turn into a grey square.
253. As a game developer, I want a beacon to shine through the fog, and a name over a head to stay readable.
254. As an artist, I want to say so for a thing made in Blender, by its material.
255. As a game developer, I want another fog as the camera goes under water, and to change any number while the game runs with no stop.
256. As a game developer, I want fog that comes on in the middle of a game to hide no thing for a moment, and a way to have no frame stop for it.
257. As a game developer, I want a minimap or a second camera over the same world with no fog, or another.
258. As a game developer, I want a game seen from above, by an orthographic camera, to have fog too.
259. As a shader author, I want my shader to take fog by one line, a cheap way for what lies in many layers, and a line for a sky.
260. As an author of a render pipeline, I want my passes to have their camera's fog with nothing to do, and to say which of them is the picture.
261. As a game developer, I want fog's numbers in a prefab's file, a save and an agent's tools, and to read the real ones for a page of options.
262. As a game developer of a 2D game, I want to pay nothing for it.

## Implementation Decisions

architecture.md holds every decision. The list below frames the build and says where to read.

- **The contract:**
  - [api.md](api.md) is the headers under `include/cog/`, a section each. Each ticket changes api.md, the headers and the stubs together, for the functions it adds, as AGENTS.md requires and `zig build check-headers` checks.
  - [architecture.md](architecture.md) is the behaviour each function's tests check.
- **Modules:** two are added, `mesh_anim`, with skeletal animation, and `terrain`, with terrain (both below); prefabs, saves, an agent's tools, glTF, morph targets, levels of detail, shadows, settings and fog add none. Descriptions and prefabs are ecs's, and part of every game with ecs. The code of prefabs' files is ecs's too, each of its three functions in an object file of its own, and so is that of a world's save, with its two, and `cog_component_write_json`. An agent's tools over a world are in `src/ecs/mcp.c`, as each module's are in its own. JSON stays plain functions, `src/json/`.
- **ecs stays generic.** It names no scene, no tree, no component of another module's and no type of gfx's. The parent is a field a description marks, a resource any handle of core's, and a text in a file a form its field's row points at.
- **Described components** are [Described components](architecture.md#described-components), from [ecs: a component's fields described, so an agent's tools can read and write a world and a game can save one](https://github.com/dvoyni/cog/issues/1995), on the research [ecs: how a component's fields can be described, from C, Zig and Go, and what each way costs](https://github.com/dvoyni/cog/issues/2143).
- **Prefabs** are [Prefabs](architecture.md#prefabs), from:
  - what one is and how it is made: [prefab: what one is, how code and a loader make one, and how an entity in it is named](https://github.com/dvoyni/cog/issues/2146);
  - copies: [prefab: copies, the call that makes them, many at once, and what it gives back](https://github.com/dvoyni/cog/issues/2147), on the research [prefab: what copies cost, by the hundred, through command buffers as they are and by a path of ecs' own](https://github.com/dvoyni/cog/issues/2144) and [prefab: how other engines make, copy, change and file theirs](https://github.com/dvoyni/cog/issues/2145);
  - what copies share: [prefab: what copies share, and what each has of its own](https://github.com/dvoyni/cog/issues/2148).
- **A prefab's file** is [A prefab's file](architecture.md#a-prefabs-file), and a loader's wait is in [Resources](architecture.md#resources), from [prefab: a file of its own, in JSON, what it holds and how it is read](https://github.com/dvoyni/cog/issues/2149).
- **scene's first update** is in [Scene](architecture.md#scene), under Transforms and visibility, from [scene: a new entity's first update made cheaper, moved once and sorted faster](https://github.com/dvoyni/cog/issues/2152), whose research branch has the three changes working.
- **What proves it, a changed file and Zig** are from [prefab: what proves it and its web weight, its file changed while the game runs, and what Zig adds](https://github.com/dvoyni/cog/issues/2155).
- **A world's save** is [A world's save](architecture.md#a-worlds-save), from [ecs: a world saved and loaded](https://github.com/dvoyni/cog/issues/2150). It shares the code that writes a prefab's entity and the reader of a prefab's file, and adds to ecs what it lacks: which components a module derived, and which field is the next sibling.
- **An agent's tools over a world** are in [cog's tools](architecture.md#cogs-tools), from [mcp: an agent's tools over a world, its entities and components read and changed](https://github.com/dvoyni/cog/issues/2151). They stand on ecs's api and its plain exports alone, share the code that writes a prefab's entity and reads its file, and add to MCP two kinds of parameter, which a game's own tools take too.
- **JSON** is [JSON](architecture.md#json), from [json: one reader for glTF, prefabs, localization and MCP, vendored or cog's own, and where it lives](https://github.com/dvoyni/cog/issues/2131). It is built, reader and writer.

- **glTF adds no module,** no api and no plugin: a loader, `src/gltf/`, laid out as the decoders are, with one header of one function, and one call that registers what 3D games need. What it needs of the others is added to them: `lit`'s textures and cutoff, the tint, mirrored samplers and failed images to scene; a loader's pieces to core; the budget of uploads and the limit of images to gfx.
- **Models** are [Models](architecture.md#models), from:
  - the loader and its calls: [gltf: the 3D plugins and their register call, and what glTF's is made of](https://github.com/dvoyni/cog/issues/2140);
  - the reader: [gltf: how much of glTF is read, by which reader, and what a file that asks for more gets](https://github.com/dvoyni/cog/issues/2135), on the research [gltf: what Blender's exporter and the free packs write in their files](https://github.com/dvoyni/cog/issues/2129) and [json: the readers there are, and cog's own two, by speed and by what they add to a build](https://github.com/dvoyni/cog/issues/2128);
  - meshes: [gltf: a file's meshes in cog's one interleaved layout, and what a file leaves out](https://github.com/dvoyni/cog/issues/2134);
  - the tree: [gltf: a model as a prefab, what it holds and what its file's nodes become](https://github.com/dvoyni/cog/issues/2137);
  - images: [gltf: a model's images, shared by path between models, colour or data, and their samplers](https://github.com/dvoyni/cog/issues/2132);
  - names and custom properties: [gltf: a node found by its name, and what an artist writes on it for the game](https://github.com/dvoyni/cog/issues/2138);
  - lights and cameras: [gltf: the lights and cameras in a file, taken or left, and their units](https://github.com/dvoyni/cog/issues/2139);
  - a shader of the game's own, and the tint: [gltf: a model's materials on a shader of the game's own, and a copy's own colour](https://github.com/dvoyni/cog/issues/2195).
- **What `lit` gains** is in [Scene](architecture.md#scene), under Materials, from [scene: what lit gains for glTF's materials, and what a mesh without them pays](https://github.com/dvoyni/cog/issues/2133).
- **A large file** is in [Resources](architecture.md#resources), under Loaders, in [Jobs](architecture.md#jobs) and in [Graphics](architecture.md#graphics-gfx), from [gltf: a large file loaded without a hitch, on the web above all](https://github.com/dvoyni/cog/issues/2136), on the research [gltf: what loading a large file costs, and what cgltf, meshopt and Draco change](https://github.com/dvoyni/cog/issues/2130).
- **What proves glTF** is from [gltf: what proves it, an example and its models, the tests' files, and what it weighs and takes to load](https://github.com/dvoyni/cog/issues/2198). It also changed the reader's decision twice: a file that requires a material extension cog has not loads with a warning, and `KHR_node_visibility` is read.

- **Skeletal animation is a module,** `mesh_anim`, with an api of its own, registered by the 3D call. scene names nothing of it: it is called through two hooks of scene's, and gives scene matrices and boxes in scene's own terms. The mechanism of hooks is the registry's, for any plugin.
- **[Skeletal animation](architecture.md#skeletal-animation)** is from:
  - poses on the CPU, of those in view, and hooks: [skeletal: poses worked out on the GPU or on the CPU](https://github.com/dvoyni/cog/issues/2286), on the research [skeletal: what poses cost, worked out on the GPU or on the CPU, for a hundred characters on the web and a thousand on a desktop](https://github.com/dvoyni/cog/issues/2283);
  - the character, its skeleton and its skins: [skeletal: what a character is in a world, whether its bones are entities, and how its meshes share one pose](https://github.com/dvoyni/cog/issues/2287), on the research [skeletal: what skins and clips hold in the free packs and from Blender, and how small and how exact each form of a clip is](https://github.com/dvoyni/cog/issues/2284);
  - motions, and one on another skeleton: [skeletal: a clip as a resource, its form, its name, and clips from another file and from code](https://github.com/dvoyni/cog/issues/2288);
  - what plays, fades, mixes and body parts: [skeletal: what a character plays, a fade, clips mixed by weight and a clip on part of its body, and the calls for it](https://github.com/dvoyni/cog/issues/2289), on the research [skeletal: how other engines hold a skeleton, play a clip on part of a body, move a joint and hang a thing on one](https://github.com/dvoyni/cog/issues/2285);
  - joints asked for, hung on and turned: [skeletal: a joint's place asked, a thing hung on a joint, and a joint moved by the game](https://github.com/dvoyni/cog/issues/2290);
  - plain nodes, and the root that no motion moves, which changes what two before it said of the root and of where a `cog_joint_bind` stands: [skeletal: clips that move plain nodes, a chest's lid or a windmill, with no skin](https://github.com/dvoyni/cog/issues/2291);
  - boxes: [skeletal: the bounds of a skinned mesh, for culling and for picking](https://github.com/dvoyni/cog/issues/2293).
- **Skinning** is in [Scene](architecture.md#scene), from [skeletal: skinning in lit, in unlit and in a game's own shader, and for a pass of depth alone](https://github.com/dvoyni/cog/issues/2292).
- **What proves it** is from [skeletal: what proves it, an example and its models, the tests, its weight on the web, and Zig](https://github.com/dvoyni/cog/issues/2294).

- **Terrain is a module,** `terrain`, with an api of its own, registered by a call of its own and by neither call that registers builtins. scene and gfx name nothing of it: what it needs of them is there for any plugin. It has no headless implementation and needs none.
- **[Terrain](architecture.md#terrain)** is from:
  - the entity, the resource and the module: [terrain: what a terrain is in a world, its entity, its resource, and which module draws it](https://github.com/dvoyni/cog/issues/2336), on the researches [terrain: what the terrain of other engines does, how each cuts, joins and paints it, and what level with them means](https://github.com/dvoyni/cog/issues/2333) and [terrain: what drawing and painting it costs in each way, on a weak GPU and in the browser](https://github.com/dvoyni/cog/issues/2335);
  - heights, holes and files: [terrain: its heights, how exact and how large, its holes, and the files and code they come from](https://github.com/dvoyni/cog/issues/2337), on the research [terrain: what files hold heights, weights and ground materials, how exact each is, and what cog can read of them](https://github.com/dvoyni/cog/issues/2334);
  - patches, levels and culling: [terrain: levels of detail, what chooses one, how two meet, and how a terrain is culled](https://github.com/dvoyni/cog/issues/2338);
  - neighbours, and one size and one step for a scene, which narrows what the first said: [terrain: neighbours, terrains side by side with no crack and no seam in the light or the paint](https://github.com/dvoyni/cog/issues/2339);
  - grounds and splat maps: [terrain: painting it, how many materials, how they are kept and how they blend](https://github.com/dvoyni/cog/issues/2340), whose ground's file became an ordinary material's;
  - steep ground: [terrain: steep slopes, triplanar mapping, one projection or neither](https://github.com/dvoyni/cog/issues/2341);
  - its shader: [terrain: its shader, cog's own and a game's, with lights, shadows, fog and decals](https://github.com/dvoyni/cog/issues/2342);
  - changes: [terrain: changed while the game runs, its heights, holes and paint](https://github.com/dvoyni/cog/issues/2343), in metres and over a world's area, which takes the place of what the heights' ticket said of the form;
  - points and rays: [terrain: what a game asks of it, a height, a normal, the ground's material and a ray's hit](https://github.com/dvoyni/cog/issues/2344).
- **A landscape cut** is in [For artists](architecture.md#for-artists) and [Files](architecture.md#files), from [terrain: what cogtool does for a landscape, cutting a large one into terrains](https://github.com/dvoyni/cog/issues/2346).
- **Materials' files, vars, features and variants for every shader** are in [Scene](architecture.md#scene), under Materials, and in [A shader of the game's own](architecture.md#a-shader-of-the-games-own), from [scene: a material's file, and variants for every shader](https://github.com/dvoyni/cog/issues/2348) and [terrain: its shader, cog's own and a game's, with lights, shadows, fog and decals](https://github.com/dvoyni/cog/issues/2342). The loader is no part of scene's plugin: a plain export, which the 3D call makes.
- **Texture arrays and cubemaps from files** are in [Graphics](architecture.md#graphics-gfx), from [terrain: what gfx gains, a texture array made from several image files](https://github.com/dvoyni/cog/issues/2347).
- **Scene's measure of detail, an entity drawn several times, and what a plugin gives it** are in [Scene](architecture.md#scene), under Detail and scene's hooks, from [terrain: levels of detail, what chooses one, how two meet, and how a terrain is culled](https://github.com/dvoyni/cog/issues/2338) and [terrain: its shader, cog's own and a game's, with lights, shadows, fog and decals](https://github.com/dvoyni/cog/issues/2342).
- **A light out of range** is in [Scene](architecture.md#scene), under Lights, from [terrain: its shader, cog's own and a game's, with lights, shadows, fog and decals](https://github.com/dvoyni/cog/issues/2342).
- **What proves it** is from [terrain: what proves it, an example, a benchmark, the tests, its weight on the web, and Zig](https://github.com/dvoyni/cog/issues/2345).

- **Morph targets add no module.** `mesh_anim`, which was `skeletal_anim` until [mesh_anim: `skeletal_anim` renamed](https://github.com/dvoyni/cog/issues/2398), moves a mesh by them as it does by joints: what packs them, plays them, weighs them and makes the dispatch is there. scene learns three things, each for any plugin: a mesh's flag and another module's data on it, room for vertices that a compute pass moves, with the moment to move them, and an include that reads them.
- **[Morph targets](architecture.md#morph-targets)** is from:
  - where the targets are, their form and their limits: [morph: where the targets' data lives, its form, and how many a mesh may have and show at once](https://github.com/dvoyni/cog/issues/2389), on the researches [morph: what each way of moving vertices costs, on a weak GPU and in the browser](https://github.com/dvoyni/cog/issues/2386), [morph: what targets files hold, what Blender writes, and how small and how exact each form of them is](https://github.com/dvoyni/cog/issues/2387) and [morph: how other engines store, weigh and name targets, and what their users complain of](https://github.com/dvoyni/cog/issues/2388);
  - the game's weights, and the module's name: [morph: a target's weight set by the game, by name, for all of a character's meshes](https://github.com/dvoyni/cog/issues/2390);
  - weights moved by a motion: [morph: weights moved by a clip, with a skeleton or without, and what the game's own do over them](https://github.com/dvoyni/cog/issues/2391);
  - boxes: [morph: the box of a mesh whose shape moves, for culling and for picking](https://github.com/dvoyni/cog/issues/2394).
- **The shaders' part** is in [Scene](architecture.md#scene), under Morphing, from [morph: in lit, in unlit and in a game's own shader, before the skin, and in a pass of depth alone](https://github.com/dvoyni/cog/issues/2392).
- **A mesh made in code, and a file's targets,** are in [A mesh with targets made in code](architecture.md#a-mesh-with-targets-made-in-code) and in Models' [Morph targets of a file](architecture.md#morph-targets-of-a-file), from [morph: a mesh with targets made in code, and what the glTF loader makes of a file's](https://github.com/dvoyni/cog/issues/2393).
- **What proves it** is from [morph: what proves it, an example, the tests, its weight on the web and its time](https://github.com/dvoyni/cog/issues/2395).
- **Levels of detail** are [Levels of detail](architecture.md#levels-of-detail), a section of Scene, and under Models [Levels in a file, and those cog makes](architecture.md#levels-in-a-file-and-those-cog-makes), from:
  - what holds them: [lod: what holds a thing's levels, and how a game gives them in code](https://github.com/dvoyni/cog/issues/2429);
  - what picks one: [lod: what chooses a level in each view, and what keeps it from flickering](https://github.com/dvoyni/cog/issues/2430);
  - the fade: [lod: the fade from one level to the next, judged by eye](https://github.com/dvoyni/cog/issues/2431);
  - what is too small: [lod: what is too small to be drawn, and how a game says otherwise](https://github.com/dvoyni/cog/issues/2432);
  - characters and faces: [lod: skinned and morphed meshes drawn simpler](https://github.com/dvoyni/cog/issues/2435);
  - those cog makes: [lod: the levels cog makes, where and when, how many, and what an artist or a game says of them](https://github.com/dvoyni/cog/issues/2433);
  - an artist's: [lod: an artist's own levels in a model's file, what they are called and what Blender writes](https://github.com/dvoyni/cog/issues/2434);
  - cards: [lod: a card far away, turned to the camera by cog or by a shader of the game's own](https://github.com/dvoyni/cog/issues/2444);
  - culling, batches, hooks and pipelines: [lod: levels in scene's culling, batches and hooks, and in a pipeline of the game's own](https://github.com/dvoyni/cog/issues/2436);
  - what proves it: [lod: what proves it, an example, the tests, its weight and its time](https://github.com/dvoyni/cog/issues/2437);
  - on the researches [lod: how other engines hold, choose, fade and make levels, and what their users complain of](https://github.com/dvoyni/cog/issues/2426), [lod: what simplifying real models gives, how good, how small and how fast, and which come out badly](https://github.com/dvoyni/cog/issues/2427) and [lod: what levels save and cost, on a desktop, a phone and in the browser](https://github.com/dvoyni/cog/issues/2428).

  A later one of these wins over an earlier: the list takes sizes, the margin is for what switches alone, and the calls that make levels are plain functions.

- **Shadows** are [Shadows](architecture.md#shadows), the last of Scene's sections, from:
  - what casts: [shadows: what casts, and what a shader of the game's own does for it](https://github.com/dvoyni/cog/issues/2483);
  - the sun's cascades: [shadows: the sun's cascades, how far they reach, how they are split and what each camera gets](https://github.com/dvoyni/cog/issues/2481);
  - maps, and which lights get one: [shadows: where the maps are kept, which lights cast, and what is done when more ask than fit](https://github.com/dvoyni/cog/issues/2482);
  - how they look: [shadows: hard and soft edges, cascades and bias, judged by eye](https://github.com/dvoyni/cog/issues/2484);
  - how a surface finds its shadow, and a pipeline of the game's own: [shadows: how a surface finds its shadow, in lit, in a game's own shader and in a pipeline of its own](https://github.com/dvoyni/cog/issues/2485);
  - maps kept: [shadows: whether a map is drawn again when nothing in it moved](https://github.com/dvoyni/cog/issues/2486);
  - the settings: [shadows: what a game may set, where, and what each is called](https://github.com/dvoyni/cog/issues/2487);
  - what proves it: [shadows: what proves them, an example, the tests, their weight and their time](https://github.com/dvoyni/cog/issues/2488);
  - on the researches [shadows: how other engines draw them from the sun and from spot lights, and what their users complain of](https://github.com/dvoyni/cog/issues/2478), [shadows: what drawing and reading them costs, on a desktop, a phone and in the browser](https://github.com/dvoyni/cog/issues/2479) and [shadows: what WebGPU and cog's gfx allow, and what is missing](https://github.com/dvoyni/cog/issues/2480).

  A later one of these wins over an earlier: both faces cast, a smallest size for shadows is a setting, and of the biases only the one along the normal is a number in the buffer.

- **Fog** is [Fog](architecture.md#fog), in Scene after shadows, from:
  - what a game sets, what a shader calls, the background and a thing that takes less: [fog: what a game may set, where, and how a thing takes less of it](https://github.com/dvoyni/cog/issues/2520), whose correction, at its end, wins over all the others;
  - how it looks, its forms and its defaults: [fog: its forms, height and the glow toward the sun, judged by eye](https://github.com/dvoyni/cog/issues/2519);
  - what proves it, and its limits: [fog: what proves it, its limits, the tests and its weight](https://github.com/dvoyni/cog/issues/2521);
  - on the research [fog: what it costs, on and off, on a desktop, a phone and in the browser](https://github.com/dvoyni/cog/issues/2518).

  A later one of these wins over an earlier: there is no glow toward the sun and no noise against rings, sprites and texts pass one number from their corners, and how much a material takes is a var and not a feature with a value.

Settled as the docs were written, where the decisions left them open, each with the ticket that built it. For prefabs:

| What | Ticket |
|---|---|
| An enum's value or a bit with no name is written as its number, and read so | [prefab file: `*.prefab.json` loaded, its entities, their components' plain values and their references](https://github.com/dvoyni/cog/issues/2173), [prefab: `cog_prefab_serialize`, a prefab's JSON as a string](https://github.com/dvoyni/cog/issues/2177) |
| A file's `entity` is a whole number from 1; an entity field that names none is `null` | [prefab file: `*.prefab.json` loaded, its entities, their components' plain values and their references](https://github.com/dvoyni/cog/issues/2173), [prefab: `cog_prefab_serialize`, a prefab's JSON as a string](https://github.com/dvoyni/cog/issues/2177) |
| An array of vectors is an array of arrays; fewer items leave the rest as they were, items past the field's end are warned of and skipped, and a vector of the wrong count is a value of the wrong kind | [prefab file: `*.prefab.json` loaded, its entities, their components' plain values and their references](https://github.com/dvoyni/cog/issues/2173), [prefab file: what a changed game or model breaks is warned of and skipped](https://github.com/dvoyni/cog/issues/2176) |
| `name` beside `prefab` or `part` renames the entity in the outer prefab; left out, the inner name stays | [prefab file: another prefab copied in, and its parts changed by name](https://github.com/dvoyni/cog/issues/2175) |
| A resource whose row has a form is always written in place, else by its id, else as `null` with a warning | [prefab: `cog_prefab_serialize`, a prefab's JSON as a string](https://github.com/dvoyni/cog/issues/2177) |
| NaN is written as 0 and an infinity as the largest number of its type, with a warning; a component not described is left out with none | [prefab: `cog_prefab_serialize`, a prefab's JSON as a string](https://github.com/dvoyni/cog/issues/2177) |
| `command_buffer_set_entity_name` on a world's buffer does nothing, silently | [ecs: a prefab recorded with a command buffer of no world, closed, and asked for its entities](https://github.com/dvoyni/cog/issues/2166) |
| One entity field in the whole process is the parent; a second is refused | [ecs: a component's fields described by a table, its default value, and fields only for tools](https://github.com/dvoyni/cog/issues/2164) |
| `{0}` is the root in `prefab_read`, and the whole prefab in `prefab_find` and in a copy's `from`; no call gives the root's id | [ecs: a prefab recorded with a command buffer of no world, closed, and asked for its entities](https://github.com/dvoyni/cog/issues/2166), [ecs: a part of a prefab copied alone, parts' ids given back, and one prefab recorded into another](https://github.com/dvoyni/cog/issues/2168) |
| `cog_animation_state`'s default has both tracks at speed 1 | [scene, ui: their components registered with their plugins, and described](https://github.com/dvoyni/cog/issues/2165) |
| The code of prefabs' files is in `src/ecs/builtin/`, its three plain exports declared in `cog/plugins/ecs.h` | [prefab file: `*.prefab.json` loaded, its entities, their components' plain values and their references](https://github.com/dvoyni/cog/issues/2173), [prefab: `cog_prefab_serialize`, a prefab's JSON as a string](https://github.com/dvoyni/cog/issues/2177) |
| ecs is registered before scene and scene before ui; another order ends the process with a fatal log | [scene, ui: their components registered with their plugins, and described](https://github.com/dvoyni/cog/issues/2165) |

For glTF, each with the ticket that builds it, the second, the fifth, the seventh and the eighth settled with the owner on 2026-12-27:

| What | Ticket |
|---|---|
| The limit of images is `gfx_api->set_image_decode_memory(bytes)`, beside `core_api->set_background_budget`; 0 decodes one at a time | [gfx: images decoded within a limit of memory, the game's to set](https://github.com/dvoyni/cog/issues/2221) |
| What a loader's pieces share lies in `core_api->resource_alloc(res, size)`, which core frees once the id's work has ended, since no piece can know it is the last and a dropped one is never called | [core: a loader's work done in pieces, and the progress that counts them](https://github.com/dvoyni/cog/issues/2219) |
| The include of `lit`'s `material` is `cog:wgsl/material`, and its struct `CogLitMaterial`, as `lit` has it already; `unlit`'s, of a colour alone, stays its own | [scene: `lit` with emissive and occlusion textures and a normal scale, a texture not set costing nothing](https://github.com/dvoyni/cog/issues/2214) |
| The loader writes 1 for a normal scale or an occlusion strength the file leaves out, so a custom shader reads plain numbers and needs no rule of 0 | [gltf: a file's materials on `lit` and `unlit`](https://github.com/dvoyni/cog/issues/2225) |
| A tint is read in WGSL by `cog_tint_get(instance)`, and its component's id is `scene_api->tint_component()`, as its neighbours' are | [scene: `cog_tint`, a colour of an entity's own on `lit` and `unlit`](https://github.com/dvoyni/cog/issues/2218) |
| A material's sub-id is `hero.glb#material/2`, and `hero.glb#material/default` that of a primitive with none; `"*"` in the traits takes that one too | [gltf: a file's materials on `lit` and `unlit`](https://github.com/dvoyni/cog/issues/2225), [gltf: a model's material on a shader of the game's own, by its traits](https://github.com/dvoyni/cog/issues/2235) |
| A loader learns that a texture came out as colour by `gfx_api->texture_get_format`, `COG_GFX_FORMAT_NONE` until it is known | [gltf: a model's images, beside the file or inside it, colour or data](https://github.com/dvoyni/cog/issues/2227) |
| An image inside a file that does not decode fails the model, as a resource of its own; one beside it leaves the model loaded | [gltf: a model's images, beside the file or inside it, colour or data](https://github.com/dvoyni/cog/issues/2227) |
| `cogtool`'s command is `write-traits <folder>`, and `--dry-run` writes nothing | [cogtool: the traits a folder of models lacks, written beside their images](https://github.com/dvoyni/cog/issues/2237) |
| `zig build fuzz-gltf` takes `-Dfuzz-seconds=<seconds>` | [gltf: what a broken file or one asking for more gets, and `fuzz-gltf`](https://github.com/dvoyni/cog/issues/2231) |
| The 3D call is in `src/core/builtins_3d.c`, declared in `cog/plugin.h` beside the builtins' | [gltf: a `.glb` or a `.gltf` of one mesh loaded as a prefab, by a call of its own](https://github.com/dvoyni/cog/issues/2222) |

For a world's save, each with the ticket that builds it, the last settled with the owner on 2026-12-28:

| What | Ticket |
|---|---|
| The names: `cog_world_write_json` with `cog_world_writing`, `cog_world_read_json` with `cog_world_recording`, `derived_check_register`, `component_is_derived` and `COG_FIELD_NEXT_SIBLING` | [ecs, scene, ui: a module tells which components it put on an entity itself](https://github.com/dvoyni/cog/issues/2270), [save: a world, or some of its entities with all below them, written as JSON](https://github.com/dvoyni/cog/issues/2271), [save: a world's JSON read straight into a command buffer](https://github.com/dvoyni/cog/issues/2272) |
| `entities` left `NULL` is the whole world, and an empty list writes `[]`, so that a list that came out empty does not save everything | [save: a world, or some of its entities with all below them, written as JSON](https://github.com/dvoyni/cog/issues/2271) |
| With no list, roots come in the tree's order too, then what stands in no tree, in the order it was made; a node that scene has not linked yet comes after its siblings that are | [save: a world, or some of its entities with all below them, written as JSON](https://github.com/dvoyni/cog/issues/2271) |
| An entity listed below one that is not saved is left out as well | [save: a world, or some of its entities with all below them, written as JSON](https://github.com/dvoyni/cog/issues/2271) |
| Not loaded yet and refused are told apart by a `cog_resource_state`, `PENDING` and `FAILED` | [save: a world's JSON read straight into a command buffer](https://github.com/dvoyni/cog/issues/2272) |
| A refused save is a problem of the caller's `cog_json` too, so that a game that checks `cog_json_close` alone sees it; one that waits for a prefab is not | [save: a world's JSON read straight into a command buffer](https://github.com/dvoyni/cog/issues/2272) |
| `[]` loads, as a save of nothing, where a prefab's file with no entity fails | [save: a world's JSON read straight into a command buffer](https://github.com/dvoyni/cog/issues/2272) |
| A resource that many entities name is held once, as by a get, so that one unload lets go of it | [save: a world's JSON read straight into a command buffer](https://github.com/dvoyni/cog/issues/2272) |
| A text whose font has no id, or any resource in place that cannot be read back whole, is written whole as `null`, with a warning that names the entity and the field and says to give the font an id by a loader. A resource in place that cannot be made is warned of as it is read, its field none and the rest loaded, where a prefab's file fails | [save: a world, or some of its entities with all below them, written as JSON](https://github.com/dvoyni/cog/issues/2271), [save: a world's JSON read straight into a command buffer](https://github.com/dvoyni/cog/issues/2272) |

For an agent's tools over a world, each with the ticket that builds it:

| What | Ticket |
|---|---|
| The names: `COG_MCP_OBJECT` read by `call_get_object`, `COG_MCP_STRINGS` read by `call_get_count` and `call_get_item_string`; `get_worlds`; `cog_component_write_json` with `cog_component_writing`; `keep_made`; `cog_ecs_mcp_register` | [mcp: a tool that takes a JSON object of any keys, and a list of strings](https://github.com/dvoyni/cog/issues/2278), [ecs: the worlds listed, and one component written as JSON](https://github.com/dvoyni/cog/issues/2279), [mcp: an agent looks at a game's worlds, entities and values](https://github.com/dvoyni/cog/issues/2280) |
| An object's text is a `cog_bytes`, which `cog_json_open` takes as it is; an item of a list of strings that is `null` or no string is refused | [mcp: a tool that takes a JSON object of any keys, and a list of strings](https://github.com/dvoyni/cog/issues/2278) |
| The reader's option is a function, `keep_made`, told of each resource made in place, so that a caller that drops the value can destroy it. In no loader a resource that cannot be made, or one named by its id, goes as in a world's save | [ecs: the worlds listed, and one component written as JSON](https://github.com/dvoyni/cog/issues/2279) |
| The writer is told a table, the main or the inspected one, and logs no warning; a tag is `{}`, and a component with nothing in that table gives false | [ecs: the worlds listed, and one component written as JSON](https://github.com/dvoyni/cog/issues/2279) |
| A resource with no id is `"0x"` and 16 digits, as cog's log writes it, and the reader refuses one in no loader; a negative infinity is `"-Infinity"` | [ecs: the worlds listed, and one component written as JSON](https://github.com/dvoyni/cog/issues/2279) |
| `ecs_entities` lists in the order of a world's save, what is in no tree and what has a dead parent among the roots; its `values` come split as `ecs_entity`'s, with an `inspected` beside them, and name described components alone | [mcp: an agent looks at a game's worlds, entities and values](https://github.com/dvoyni/cog/issues/2280) |
| `ecs_entity` leaves out what is empty; a derived component's fields are all in `inspected` | [mcp: an agent looks at a game's worlds, entities and values](https://github.com/dvoyni/cog/issues/2280) |
| An entity field sent names an entity alive in that world, or is `null`; one that holds a dead id shows it | [mcp: an agent looks at a game's worlds, entities and values](https://github.com/dvoyni/cog/issues/2280), [mcp: an agent changes, creates and destroys entities, and does so in `wickwalk`](https://github.com/dvoyni/cog/issues/2281) |
| `null` removes the component that has the parent, as any command may, and a derived one is refused even so; `null` for a component the entity lacks does nothing | [mcp: an agent changes, creates and destroys entities, and does so in `wickwalk`](https://github.com/dvoyni/cog/issues/2281) |
| A refused change destroys the texts it made; what it named by its id stays loaded | [mcp: an agent changes, creates and destroys entities, and does so in `wickwalk`](https://github.com/dvoyni/cog/issues/2281) |
| `ecs_create` needs `components` or `prefab`, and `ecs_destroy` answers `count` | [mcp: an agent changes, creates and destroys entities, and does so in `wickwalk`](https://github.com/dvoyni/cog/issues/2281) |

For skeletal animation, each with the ticket that builds it:

| What | Ticket |
|---|---|
| The names: `cog_hook_fn`, as other callbacks' types end; `COG_SCENE_UPDATE_HOOK` and `COG_SCENE_DRAW_HOOK` with `cog_scene_update_data` and `cog_scene_draw_data`; `cog_joint_turns` for the component that holds turns; `skeleton_create`, `skin_create` and `motion_create`, each with its desc | [core: hooks between plugins, triggered by one and subscribed to by any](https://github.com/dvoyni/cog/issues/2302), [scene: a hook in its update and one at each view's draw](https://github.com/dvoyni/cog/issues/2304), [skeletal_anim: a skeleton made in code, and where its joints are](https://github.com/dvoyni/cog/issues/2307), [skeletal_anim: a motion made in code and played](https://github.com/dvoyni/cog/issues/2308), [skeletal_anim: a joint turned by the game](https://github.com/dvoyni/cog/issues/2312), [skeletal_anim: a skinned mesh drawn in its character's pose](https://github.com/dvoyni/cog/issues/2314) |
| `cog_hook_get` gives `{0}` once the loop runs and nobody subscribed, so scene lists what a view shows only where someone listens | [core: hooks between plugins, triggered by one and subscribed to by any](https://github.com/dvoyni/cog/issues/2302), [scene: a hook in its update and one at each view's draw](https://github.com/dvoyni/cog/issues/2304) |
| A subscriber gives an entity its joints' matrices in room of the frame's own, by `scene_api->joint_matrices_add`, and writes where they begin beside the entity, which stands for the frame's later views; 0 is none | [scene: a hook in its update and one at each view's draw](https://github.com/dvoyni/cog/issues/2304) |
| gfx tells one value for every vertex by a flag, `per_draw`, beside `per_instance`, and `stride` 0 stays an unused slot | [gfx, scene: a game's own shader draws the meshes of a model that have no joints](https://github.com/dvoyni/cog/issues/2306) |
| `joint_get_transform` gives a `cog_transform`, as an entity at the joint would have, so it is written to one as it is and is the same thing a `cog_joint_bind` writes; a skewed place gives the nearest, as a skewed node of a model's does | [skeletal_anim: a skeleton made in code, and where its joints are](https://github.com/dvoyni/cog/issues/2307) |
| `cog_skin` is made of a skeleton and, for each of the mesh's joints in its order, a joint's name, its inverse bind matrix and a box: that of the vertices that follow it, in the joint's space, as the research measured with, all zeros for none | [skeletal_anim: a skinned mesh drawn in its character's pose](https://github.com/dvoyni/cog/issues/2314) |
| Joints are named by strings in every desc, as in every call, a parent among them, and may come in any order | [skeletal_anim: a skeleton made in code, and where its joints are](https://github.com/dvoyni/cog/issues/2307), [skeletal_anim: a motion made in code and played](https://github.com/dvoyni/cog/issues/2308), [skeletal_anim: a skinned mesh drawn in its character's pose](https://github.com/dvoyni/cog/issues/2314) |
| The calls that play and turn give a bool, false changing nothing. A motion more than 8 takes the place of the oldest on its way out, the one that began to leave first; with none on its way out the call logs a warning that names the character and is refused | [skeletal_anim: a motion made in code and played](https://github.com/dvoyni/cog/issues/2308), [skeletal_anim: motions faded from one to the next, and one that gives the body back](https://github.com/dvoyni/cog/issues/2309) |
| A mix always loops, its weights shares of their sum | [skeletal_anim: motions mixed by weights that keep step](https://github.com/dvoyni/cog/issues/2310) |
| `motion_set_speed` is of what plays on the body part, from where it stands, so that a lid held open closes at -1; the next motion played there starts at 1 | [skeletal_anim: a motion made in code and played](https://github.com/dvoyni/cog/issues/2308) |
| A joint the file gives no name, or one a joint before it has, is named by its node's number, `node/12`, the repeated name warned of; no file of the packs has one | [gltf: a file's skeletons and skins, its character standing in its rest pose](https://github.com/dvoyni/cog/issues/2318), [gltf: clips that move plain nodes, a chest's lid and a figure of rigid parts](https://github.com/dvoyni/cog/issues/2322) |
| A node no clip moves that stands above a moved one, below the root, is a joint too, at rest, with its entity and a `cog_joint_bind`, so that what is below it stands where the file has it; one with no moved node below it stays the game's | [gltf: clips that move plain nodes, a chest's lid and a figure of rigid parts](https://github.com/dvoyni/cog/issues/2322) |
| A pose is worked out again too when the character's own place changes, where a joint is turned in the world's space | [skeletal_anim: a joint turned by the game](https://github.com/dvoyni/cog/issues/2312) |
| What `mesh_anim` writes on a described component, a hung entity's place and a skinned mesh's box, is saved with the rest and written again at the first update, so it claims neither as derived | [skeletal_anim: a thing hung on a joint, by `cog_joint_bind`](https://github.com/dvoyni/cog/issues/2313), [skeletal_anim: a character's box follows what it plays](https://github.com/dvoyni/cog/issues/2316) |

For terrain and what it brought, each with the ticket that builds it:

| What | Ticket |
|---|---|
| Every square is cut by the diagonal from its corner at (x + 1, z) to that at (x, z + 1), at each level by that level's squares | [terrain: a terrain made in code, and the ground asked for at any point](https://github.com/dvoyni/cog/issues/2365), [terrain: drawn in patches, all of them in full detail](https://github.com/dvoyni/cog/issues/2367), [terrain: simpler with distance, with no crack and no popping](https://github.com/dvoyni/cog/issues/2369) |
| What a subscriber of `cog.scene.draw` has beside the entities: the view's matrices and its measure, as fields of `cog_scene_draw_data`, and `scene_api->drawing_add`, one `cog_scene_drawing` an entity, which gives room for the numbers | [scene: detail, how large a thing stands on the screen, and one control for it](https://github.com/dvoyni/cog/issues/2361), [scene: an entity drawn several times in a view, each with a number of its own](https://github.com/dvoyni/cog/issues/2362), [scene: textures, buffers and flags that a plugin gives an entity as it is drawn](https://github.com/dvoyni/cog/issues/2363) |
| The key for the colour picture is `color_picture`, in a terrain's file and in a landscape's | [terrain: 8 grounds, and one colour picture for far away](https://github.com/dvoyni/cog/issues/2376), [cogtool: a landscape's splat maps and colour picture cut too](https://github.com/dvoyni/cog/issues/2382) |
| The colour picture is mixed in from 200 m and alone from 300, by default | [terrain: 8 grounds, and one colour picture for far away](https://github.com/dvoyni/cog/issues/2376), and as settings [terrain: how fine land is drawn and where its colour picture begins, set by the game](https://github.com/dvoyni/cog/issues/2531) |
| Its outermost pixels stand on the terrain's edges; it may have any size, and is a texture by its id, with an image's traits, in a landscape a PNG | [terrain: 8 grounds, and one colour picture for far away](https://github.com/dvoyni/cog/issues/2376), [cogtool: a landscape's splat maps and colour picture cut too](https://github.com/dvoyni/cog/issues/2382) |
| A ground whose `repeat_every` is not given, or 0, has 4 m | [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375) |
| A terrain's heights, splat maps and colour picture are named from the folder of its file, and its material by its whole id | [terrain: a terrain's file, and its heights from .r16](https://github.com/dvoyni/cog/issues/2366), [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375), [terrain: 8 grounds, and one colour picture for far away](https://github.com/dvoyni/cog/issues/2376) |
| A landscape's file has `folder`, the folder its terrains are written to as the game names it, for the prefab's ids; left out, the game's root | [cogtool: a landscape's heights cut into terrains](https://github.com/dvoyni/cog/issues/2381) |
| Its terrains' files are `island_x0_z0.terrain.json`, `island_x0_z0.r16`, `island_x0_z0_splat_0.png`, `island_x0_z0_splat_1.png` and `island_x0_z0_color.png`, the numbers counted in terrains from the land's corner | [cogtool: a landscape's heights cut into terrains](https://github.com/dvoyni/cog/issues/2381), [cogtool: a landscape's splat maps and colour picture cut too](https://github.com/dvoyni/cog/issues/2382) |
| The names: `component`, `get_points`, `raycast`, `read_heights`, `write_heights`, `read_ground`, `write_ground`; `cog_terrain_desc`, `cog_terrain_point`, `cog_terrain_hit`, `cog_terrain_area`, `COG_TERRAIN_HOLE` | [terrain: a terrain made in code, and the ground asked for at any point](https://github.com/dvoyni/cog/issues/2365), [terrain: a ray against the ground](https://github.com/dvoyni/cog/issues/2373), [terrain: heights and holes changed while the game runs](https://github.com/dvoyni/cog/issues/2374), [terrain: grounds repainted while the game runs](https://github.com/dvoyni/cog/issues/2380) |
| `cog_terrain` is both the resource and the component, as `cog_mesh` is, and an entity without a `cog_material` is given the terrain's at `cog.scene.update`, told to ecs as derived; where none is named it is `cog:materials/terrain` | [terrain: a terrain made in code, and the ground asked for at any point](https://github.com/dvoyni/cog/issues/2365), [terrain: drawn in patches, all of them in full detail](https://github.com/dvoyni/cog/issues/2367), [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375) |
| A terrain's entity has no `cog_mesh`: terrain writes its `cog_local_bounds`, and an entity with that alone is among a view's | [scene: an entity drawn several times in a view, each with a number of its own](https://github.com/dvoyni/cog/issues/2362), [terrain: drawn in patches, all of them in full detail](https://github.com/dvoyni/cog/issues/2367) |
| A neighbour is one whose corner is within a hundredth of a grid step of where it would stand exactly beside; heights are compared in the world, so its range may differ | [terrain: neighbours, no line in the light where two terrains meet](https://github.com/dvoyni/cog/issues/2372) |
| An area's points are those of the first terrain's step; a terrain whose corner is at no whole step counts at the nearest, and one of another step is passed over | [terrain: heights and holes changed while the game runs](https://github.com/dvoyni/cog/issues/2374), [terrain: grounds repainted while the game runs](https://github.com/dvoyni/cog/issues/2380) |
| In a terrain with holes the highest height is 65534, so that a write never opens one by a height | [terrain: heights and holes changed while the game runs](https://github.com/dvoyni/cog/issues/2374) |
| A ground written less than whole where a point has no other is whole there | [terrain: grounds repainted while the game runs](https://github.com/dvoyni/cog/issues/2380) |
| Where two terrains stand over one place, the first in the world's order answers | [terrain: a terrain made in code, and the ground asked for at any point](https://github.com/dvoyni/cog/issues/2365), [terrain: a ray against the ground](https://github.com/dvoyni/cog/issues/2373) |
| A splat map in RGB has a fourth weight of 0, so its map still takes four of `grounds` where a second follows it; `cog_decoder_read_exact_png` gives 0 for a channel the file lacks | [decoder: a PNG unpacked on the web without the browser's image decoder](https://github.com/dvoyni/cog/issues/2364), [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375) |
| The set's size, by which a number it lacks is warned of, is the layers of the material's `base_color_texture`, asked by `material_get_binding` and `texture_get_layers`; without one nothing is warned of, and the shader still holds each number to the array's last layer | [gfx: one texture array made from several image files](https://github.com/dvoyni/cog/issues/2350), [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375) |
| `HAS_HOLES`, `HAS_TWO_SPLAT_MAPS` and `HAS_COLOR_PICTURE` are the flags terrain gives; `OCCLUSION`, `HIDE_REPEATS` and `TRIPLANAR` are the features | [terrain: holes](https://github.com/dvoyni/cog/issues/2371), [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375), [terrain: 8 grounds, and one colour picture for far away](https://github.com/dvoyni/cog/issues/2376), [terrain: grounds blended by height, and their repeats hidden](https://github.com/dvoyni/cog/issues/2377), [terrain: rock on steep slopes not stretched](https://github.com/dvoyni/cog/issues/2378) |
| A second read of a ground for `HIDE_REPEATS` is at 0.171 of its repeats, the two mixed half and half; a ground whose weight is 0.01 or less is not read; a triplanar projection weighs by the fourth power of the normal's part, by default, less 0.05 | [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375), [terrain: grounds blended by height, and their repeats hidden](https://github.com/dvoyni/cog/issues/2377), [terrain: rock on steep slopes not stretched](https://github.com/dvoyni/cog/issues/2378) |
| A level's slide takes the last 15 % of its range, by default, by the straight distance to the vertex at its height at the finest level, and once it stands on its even neighbour, to that one | [terrain: simpler with distance, with no crack and no popping](https://github.com/dvoyni/cog/issues/2369) |
| A terrain stands at a whole grid step from the world's origin where it is within a hundredth of one, so that two side by side place their shared edge the same | [terrain: drawn in patches, all of them in full detail](https://github.com/dvoyni/cog/issues/2367) |
| The heights' texture is one texel larger for every 16 squares along a side, the last row and column repeated | [terrain: drawn in patches, all of them in full detail](https://github.com/dvoyni/cog/issues/2367) |
| The names: `shader_create_variant`, `texture_get_layers`, `cog_wgsl_field`, `cog_wgsl_flag`; `cog_scene_detail`, `camera_get_detail`, `drawing_add`, `cog_number_get`, `material_get_binding` | [gfx: one texture array made from several image files](https://github.com/dvoyni/cog/issues/2350), [gfx: a shader's reflection gives the fields of its uniform structs](https://github.com/dvoyni/cog/issues/2352), [gfx: which flags a shader's source tests, and its source kept for variants](https://github.com/dvoyni/cog/issues/2353), [scene: detail, how large a thing stands on the screen, and one control for it](https://github.com/dvoyni/cog/issues/2361), [scene: an entity drawn several times in a view, each with a number of its own](https://github.com/dvoyni/cog/issues/2362), [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375) |
| A flag of a mesh's or a material's is `HAS_` and the name in capitals; `lit` tests all that a texture needs itself, `HAS_NORMAL_TEXTURE`, `HAS_NORMAL`, `HAS_TANGENT` and `HAS_UV` for its normals | [scene: variants for every shader, in place of lit's and unlit's own table](https://github.com/dvoyni/cog/issues/2354) |
| In a material's file ids are whole, as in a prefab's; `depth_write` is `true` left out, and the names of `blend`, `cull` and `depth_compare` are the enums' in small letters | [scene: a material's file, its shader, features, vars and state](https://github.com/dvoyni/cog/issues/2357), [scene: textures and samplers in a material's file](https://github.com/dvoyni/cog/issues/2358) |

Where new code goes, where two tickets built at once would choose apart:

| What | Where | Ticket |
|---|---|---|
| arrays and cubes of image files | `src/gfx/builtin/base/image_array.c`, both calls, with the headers' check; headless gfx calls it too | [gfx: one texture array made from several image files](https://github.com/dvoyni/cog/issues/2350), [gfx: a cubemap made from six image files](https://github.com/dvoyni/cog/issues/2351) |
| a uniform's fields | `src/gfx/builtin/base/`, where the reflection is | [gfx: a shader's reflection gives the fields of its uniform structs](https://github.com/dvoyni/cog/issues/2352) |
| a shader's flags | the same folder, where the preprocessor is | [gfx: which flags a shader's source tests, and its source kept for variants](https://github.com/dvoyni/cog/issues/2353) |
| variants and features | `src/scene/builtin/variants.c`, which takes `lit`'s table out of `embedded.c` | [scene: variants for every shader, in place of lit's and unlit's own table](https://github.com/dvoyni/cog/issues/2354), [scene: a material's features, from code](https://github.com/dvoyni/cog/issues/2355) |
| vars | `src/scene/builtin/`, where materials are | [scene: a material's vars, set from code by their names in the shader](https://github.com/dvoyni/cog/issues/2356) |
| the reading of a material's keys, and the loader | `src/scene/material_form.c` with `material_form.h`, `src/scene/material_parts.c` with `material_parts.h`, the loading of what the keys name, and `src/scene/material_loader.c`, over apis alone; `src/gltf/` calls the first two; `src/scene/material_names.h`, a feature or a var found in a shader's reflection, which `src/scene/builtin/material.c` and `src/gltf/` share | [scene: a material's file, its shader, features, vars and state](https://github.com/dvoyni/cog/issues/2357), [scene: textures and samplers in a material's file](https://github.com/dvoyni/cog/issues/2358), [gltf: a material's keys in a model's traits, or the name of a material's file](https://github.com/dvoyni/cog/issues/2359) |
| detail | `src/scene/builtin/detail.c` | [scene: detail, how large a thing stands on the screen, and one control for it](https://github.com/dvoyni/cog/issues/2361) |
| drawings, their numbers, bindings and flags | `src/scene/builtin/drawing.c` | [scene: an entity drawn several times in a view, each with a number of its own](https://github.com/dvoyni/cog/issues/2362), [scene: textures, buffers and flags that a plugin gives an entity as it is drawn](https://github.com/dvoyni/cog/issues/2363) |
| the exact PNG | `src/decoder/native/exact_png.c`, `src/decoder/web/exact_png.c` with `exact_png.js` beside it, and `src/decoder/exact_png.h`, what the two share | [decoder: a PNG unpacked on the web without the browser's image decoder](https://github.com/dvoyni/cog/issues/2364) |
| terrain | `src/terrain/api.h`; in `src/terrain/builtin/` `terrain.h`, `api.c`, `embedded.c`, `terrain.c`, `loader.c`, `given.c`, `gpu_copy.c`, `grounds.c`, `patches.c`, `normals.c`, `holes.c`, `changes.c` and `questions.c`; in its `wgsl/` `terrain.wgsl`, the include, `ground.wgsl` and `terrain_shader.wgsl` | [terrain: a terrain made in code, and the ground asked for at any point](https://github.com/dvoyni/cog/issues/2365) to [terrain: grounds repainted while the game runs](https://github.com/dvoyni/cog/issues/2380) |
| a ray's walk | `questions.c`, over the least and greatest heights that `patches.c` keeps | [terrain: patches out of view left out, and what the profiler tells of it](https://github.com/dvoyni/cog/issues/2370), [terrain: a ray against the ground](https://github.com/dvoyni/cog/issues/2373) |
| `cut-landscape` | `tools/cogtool/landscape.c`, tests in `tests/cogtool/` | [cogtool: a landscape's heights cut into terrains](https://github.com/dvoyni/cog/issues/2381), [cogtool: a landscape's splat maps and colour picture cut too](https://github.com/dvoyni/cog/issues/2382) |
| tests | `tests/terrain/`, a file a ticket, and `tests/terrain/builtin/` for what needs its private header | [terrain: a terrain made in code, and the ground asked for at any point](https://github.com/dvoyni/cog/issues/2365) on |
| the example and the benchmark | `examples/terrain/`, its script `art.py`; `bench/terrain/` | [terrain: an example, a small island to walk, dig and paint](https://github.com/dvoyni/cog/issues/2383), [terrain: a benchmark of 4 × 4 km, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2384) |

For morph targets, each with the ticket that builds it. The first four are what the decisions left to these docs, and [How the vertices are moved](architecture.md#how-the-vertices-are-moved) and Morphing, in [Scene](architecture.md#scene), have them whole. The binding, the instance's number and the dispatch, as they are written here, were tried in one small program on three GPUs, a GeForce, the small Radeon and lavapipe, with an entity that has neither, one of each and one with both, and each came out right:

| What | Ticket |
|---|---|
| **Binding 7 of group 0 is declared once,** by an include that `cog:wgsl/skin` and `cog:wgsl/morph` both include, `cog:wgsl/moved`, as `array<vec4u>`, since WGSL allows an entry point one variable a binding. Floats are had from it by `bitcast`, exactly. It is `vec4u` and not `vec4f` because of the packed normal: read as a float its bits may be a NaN or a number too small to be kept, which WGSL lets a GPU change, and read as a whole number they are as they were written | [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402) |
| **An instance is told where both begin by the one number it has already,** after the view's indices. With its highest bit 0 that number is where its joints' matrices begin, as before. With the bit 1 the rest leads to a pair in binding 7's buffer, which has both. A view that shows neither has no such numbers, as before, and one with joints alone is as it was | [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402) |
| **One buffer takes the CPU's matrices and the dispatch's vertices:** places in it are given from one count, so no two overlap; the CPU's go up by queue writes, which land before every command of the frame, and the dispatch comes after them, before the view's first pass. That it may be made larger while a view's subscribers are still asking is why the dispatch has a hook of its own, `cog.scene.move_vertices`, once all have asked | [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402), [mesh_anim: a mesh drawn in its moved shape, by a dispatch once a frame](https://github.com/dvoyni/cog/issues/2404) |
| **One dispatch for each mesh, for all its entities that a view adds,** x its vertices by 64 and y its entities, with 3 storage buffers of the 8: the mesh's one, which holds its own vertices, its targets' masks and its records; one of the frame's, with where each entity's vertices begin and its weights that are not 0; and scene's | [mesh_anim: a mesh drawn in its moved shape, by a dispatch once a frame](https://github.com/dvoyni/cog/issues/2404) |
| The names: `cog_mesh_extra`, `mesh_create_with_extra`, `mesh_get_extra`; `cog_moved_vertex`, `moved_vertices_add`, `COG_SCENE_MOVE_VERTICES_HOOK`, `cog_scene_move_vertices_data`, `first_vertices`; `morph_weights_component`; the field `target` of a `cog_motion_track` | [scene: a mesh that tells its shader a flag and carries another module's data](https://github.com/dvoyni/cog/issues/2400), [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402), [mesh_anim: a target's weight set by the game, by name, for all of a character's meshes](https://github.com/dvoyni/cog/issues/2403), [mesh_anim: a motion that moves targets, and the game's weight over it](https://github.com/dvoyni/cog/issues/2408) |
| A mesh's extra data is let go of by one call of its module's, on the main thread, whichever way it goes: the mesh destroyed, unloaded, made again by a reload, refused, or lost with its device, and as the game quits. It comes between a frame's updates and the next's, so what `mesh_get_extra` gave is good until the frame ends. So a module needs to be told nothing else after a lost device: the mesh made again brings its data again | [scene: a mesh that tells its shader a flag and carries another module's data](https://github.com/dvoyni/cog/issues/2400) |
| The buffer never passes 128 MiB, the most that WebGPU promises for one binding, and which Vulkan and every browser give, so no device cog runs on has less, and gfx tells no limit. 8 MiB of it are kept for what the CPU writes, 174 000 joints' matrices, so moved vertices are refused past 120 MiB, some 7.8 million, and no crowd takes a character's joints away | [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402), [mesh_anim: more moved vertices than a frame takes, and what the profiler tells of them](https://github.com/dvoyni/cog/issues/2405) |
| A mesh's own packed data passes no 128 MiB either: `morph_mesh_create` refuses more, and more than 4 194 240 vertices, 64 for each of the 65 535 groups that WebGPU lets a dispatch have along x | [mesh_anim: a mesh with targets made in code](https://github.com/dvoyni/cog/issues/2401), [mesh_anim: more moved vertices than a frame takes, and what the profiler tells of them](https://github.com/dvoyni/cog/issues/2405) |
| `morph_get_weight` gives what a mesh at that entity would show: the game's nearest weight from the entity up, else what its character plays, else the default of the first mesh, in tree order, that takes its weights from the entity or through it. A mesh below with a weight of its own is asked on its own entity | [mesh_anim: a target's weight set by the game, by name, for all of a character's meshes](https://github.com/dvoyni/cog/issues/2403), [mesh_anim: a motion that moves targets, and the game's weight over it](https://github.com/dvoyni/cog/issues/2408) |
| All of a mesh's targets are packed in the one call that makes it, and the loader makes a mesh with targets in one piece of its work, as it does any other. A face of 60 may so hold a frame on the web, which the owner accepts and `bench/characters/` measures; packing a target at a time within the loading budget, as the decision on files had it, is not built | [mesh_anim: a mesh with targets made in code](https://github.com/dvoyni/cog/issues/2401), [gltf: a file's targets, their names and their default weights](https://github.com/dvoyni/cog/issues/2411) |
| `COG_BODY_PART_MORPHS` is a text, `"cog:morphs"`, so that a save and a prefab's file hold it where they hold a joint's name | [mesh_anim: a face played over a body, by `COG_BODY_PART_MORPHS`](https://github.com/dvoyni/cog/issues/2409) |

Where new code goes, where two tickets built at once would choose apart. In `src/mesh_anim/builtin/`, but where a folder is named:

| What | Where | Ticket |
|---|---|---|
| a mesh's extra data and its flag | `src/scene/builtin/mesh.c`, `mesh_update`'s refusal among it, and `variants.c`, where a mesh's flags are counted | [scene: a mesh that tells its shader a flag and carries another module's data](https://github.com/dvoyni/cog/issues/2400) |
| the buffer of joints' matrices and moved vertices: its places, what the CPU writes, its growth, the pairs and the third hook | `src/scene/builtin/moved.c`, which takes the joints' part out of `render.c` | [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402) |
| the shaders' part | `src/scene/builtin/wgsl/moved.wgsl`, `packed_normal.wgsl` and `morph.wgsl` | [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402) |
| the form of targets, packed | `morph_pack.c`, over `src/scene/vertex_format.h`, which reads the mesh's own vertices in any format | [mesh_anim: a mesh with targets made in code](https://github.com/dvoyni/cog/issues/2401) |
| `morph_mesh_create`, what it refuses, a mesh's extra data and its buffer | `morph_mesh.c` | [mesh_anim: a mesh with targets made in code](https://github.com/dvoyni/cog/issues/2401) |
| the component and the four calls, which weight a mesh takes, and the warning for a name that no mesh has | `morph_weight.c`. One function there, `mesh_anim_work_out_morph_weights`, gives the weights a mesh shows, all of them; the dispatch calls it, with what plays, listed before | [mesh_anim: a target's weight set by the game, by name, for all of a character's meshes](https://github.com/dvoyni/cog/issues/2403), then [mesh_anim: a mesh drawn in its moved shape, by a dispatch once a frame](https://github.com/dvoyni/cog/issues/2404), [mesh_anim: a mesh's box grows with its weights](https://github.com/dvoyni/cog/issues/2407) and [mesh_anim: a motion that moves targets, and the game's weight over it](https://github.com/dvoyni/cog/issues/2408) beside one another |
| what a view shows moved, the frame's list and the dispatch | `morph_draw.c`, its shader in `wgsl/morph_dispatch.wgsl` and `embedded.c`, as terrain's. It works the weights out too, split over the workers by `crowd.c` as poses are | [mesh_anim: a mesh drawn in its moved shape, by a dispatch once a frame](https://github.com/dvoyni/cog/issues/2404) |
| the warning past the limit | `morph_draw.c` | [mesh_anim: more moved vertices than a frame takes, and what the profiler tells of them](https://github.com/dvoyni/cog/issues/2405) |
| the two metrics | `crowd.c`, beside `mesh_anim`'s others | [mesh_anim: more moved vertices than a frame takes, and what the profiler tells of them](https://github.com/dvoyni/cog/issues/2405) |
| a skin and targets on one mesh | no code of its own: `draw.c` and `morph_draw.c` each give what is theirs, in either order; scene has the rest from [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402) | [mesh_anim: a skinned mesh moved by its targets, then bent by its joints](https://github.com/dvoyni/cog/issues/2406) |
| boxes grown | `morph_box.c`, which `box.c` calls, and `kept_box.c`, which keeps what a motion does to a mesh beside the boxes of skins | [mesh_anim: a mesh's box grows with its weights](https://github.com/dvoyni/cog/issues/2407), [mesh_anim: the box of a character whose motion moves its targets](https://github.com/dvoyni/cog/issues/2410) |
| a motion's tracks of targets | `motion.c`, for their keys, and `morph_play.c`, for what of all that plays shows on a target | [mesh_anim: a motion that moves targets, and the game's weight over it](https://github.com/dvoyni/cog/issues/2408), [mesh_anim: a face played over a body, by `COG_BODY_PART_MORPHS`](https://github.com/dvoyni/cog/issues/2409) |
| a file's targets | `src/gltf/targets.c`, over what `structure.c` reads, names and defaults among it; `loader.c` makes the mesh, in its piece | [gltf: a file's targets, their names and their default weights](https://github.com/dvoyni/cog/issues/2411) |
| a clip's weights, and a skeleton with no joints | `src/gltf/clips.c`; `src/gltf/skeletons.c`, and `skeleton.c` for the call | [gltf: a clip's weights as tracks of its motion](https://github.com/dvoyni/cog/issues/2413), [gltf: clips that move targets alone, on a model with no skeleton](https://github.com/dvoyni/cog/issues/2414) |
| tests | `tests/mesh_anim/morph_mesh_tests.c`, `morph_weight_tests.c`, `morph_motion_tests.c` and `morph_box_tests.c`, and in its `builtin/` `morph_pack_tests.c`, `shown_weight_tests.c`, `morph_draw_tests.c` and `morph_skin_tests.c`; `tests/scene/builtin/mesh_extra_tests.c` and `morph_tests.c`; `tests/gltf/target_tests.c` | the ticket whose code each tests |
| the example and the benchmark | `examples/faces/`, its script `art.py`; `bench/faces/` | [mesh_anim: the `faces` example, the checklist's items and Zig's passage](https://github.com/dvoyni/cog/issues/2416), [mesh_anim: `bench-faces`, what targets cost the GPU, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2419) |

For levels of detail, each with the ticket that builds it. What the decisions left open, and why it is settled so:

| What | Ticket |
|---|---|
| **The share of the fade lies in the top 8 bits of an instance's slot number,** which leaves 24 for the slot: the mirror's world transforms are 64 bytes each in a binding of at most 128 MiB, so no slot passes 2 097 152. Bits 24 to 30 say how far the simpler level has come, 1 to 127 of 128; bit 31 is 1 for the one that goes. Both rows of a thing have the same 7 bits, but while both are drawn whole, as the variant that fades is not ready: then the one that goes has 0, so it drops nothing, and the one that comes 127. A pixel's noise is one of 0 to 127: the one that comes keeps the pixels where the noise is below the share and the one that goes all others, so each pixel is drawn by exactly one. All 8 bits are 0 where nothing fades | [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456) |
| **The slot is always masked:** `cog_slot` takes the top 8 bits off in every variant of every shader, and every helper of `cog:wgsl/scene` finds the slot by it. That is one `and` a vertex, and less than a flag for it, which each pass would have to have right, and the numbers uploaded a second time without the share. So the fade has one flag, `IS_FADING`, which `cog:wgsl/fade` tests and by which scene knows that a shader can fade | [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456) |
| **The rows that fade are written once, with their share,** for all passes of the view, and nothing more is uploaded. A pass that cannot discard draws the same numbers and leaves the share unread, so both levels whole: one whose variant that fades is not ready, and one of depth alone, whose shader has no fragment entry point for it. A pass of depth alone fades once its shader has a `fs_<name>` under `IS_FADING`, which [cog: shadows in the forward pipeline, from the sun and from spot lights](https://github.com/dvoyni/cog/issues/2119) adds to cog's for shadows | [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456), [scene: a fade whose shader is not ready, and a shader that does not fade](https://github.com/dvoyni/cog/issues/2458) |
| **How a pass picks is `level_choice` in `cog_scene_pass`,** a `cog_scene_level_choice`: `COG_SCENE_LEVEL_FADING`, `COG_SCENE_LEVEL_SWITCHING` or `COG_SCENE_LEVEL_SIMPLEST`. The first is 0, so a pass that says nothing does as its camera | [scene: a shadow's pass takes its camera's level, or the simplest](https://github.com/dvoyni/cog/issues/2457) |
| **Where the camera's choice comes from:** nothing is handed from view to view. A choice follows from the measure, the entity and, where levels switch, the last frame's byte, and a view that serves a camera has all three, so it comes to the same for what the camera does not show too | [scene: a shadow's pass takes its camera's level, or the simplest](https://github.com/dvoyni/cog/issues/2457) |
| **A card learns which way an orthographic camera looks from the measure of detail,** which a shadow's pass has from its camera already: `cog_scene_detail` gains `direction`. `CogScene` needs no field for it: nothing reads the place in `detail.xyz` of an orthographic view, so there it holds the direction. The pass's own matrices would give the light's | [scene: a card turned to the camera, by `FACE_CAMERA`](https://github.com/dvoyni/cog/issues/2461) |
| **Meshes that share a pair of buffers** are made by a private function of scene's, `scene_mesh_create_shared`, in `src/scene/shared_mesh.h`, and not by `scene_mesh_create_placed`, which a text's glyphs use: that one's owner makes, moves and frees the buffers, while these own theirs together and the last to go takes them. All indices count from the buffer's first vertex, since a draw of gfx's has no first vertex to add, and the pair has one index format | [scene: meshes that share one pair of buffers](https://github.com/dvoyni/cog/issues/2465) |
| **A moved vertex is found by its place in the mesh, not in the buffer:** `@builtin(vertex_index)` of a level starts where the shared copy does, so the pair that leads to an instance's moved vertices, 48 bytes of which two numbers are read, gains a third, where the mesh's vertices begin, and `cog_morph` takes it off | [mesh_anim: simpler levels for meshes with targets](https://github.com/dvoyni/cog/issues/2469) |
| **`cog_mesh_lods_make` is declared in `cog/plugins/scene.h`** and `cog_morph_mesh_lods_make` in `cog/plugins/mesh_anim.h`, each beside what it gives, as `cog_material_loader_register` is. Both are defined in `src/gltf/`, whose `meshopt.c` alone calls meshoptimizer, each in an object file of its own. So a static or web game that calls neither and loads no model has no simplifier | [lod: `cog_mesh_lods_make`, levels made for a mesh built in code](https://github.com/dvoyni/cog/issues/2466), [mesh_anim: simpler levels for meshes with targets](https://github.com/dvoyni/cog/issues/2469) |
| **Targets are packed for several meshes by private code at `src/mesh_anim/`'s top,** `morph_extras.c` behind `morph_extras.h`, which the builtin's `morph_mesh_create` and `src/gltf/` both call by name, as scene's `material_form.c` is called. `cog_mesh_anim_api` gains no field. The file holds the packed form, the checks of targets, their packing, the buffer and its letting go, and reading it back from a mesh. It reaches core, gfx and scene by their apis alone, and the builtin through two hooks, which `cog_mesh_anim_builtin_register` fills as it subscribes to scene's: one embeds the dispatch's shader, one drops the boxes kept of a mesh that goes. So a program with the loader and without `mesh_anim` holds the packing, and nothing of the builtin | [mesh_anim: simpler levels for meshes with targets](https://github.com/dvoyni/cog/issues/2469) |
| **The loader makes levels with targets only where those hooks are filled,** `mesh_anim_is_moving_vertices`, since the same call subscribes the dispatch: what it packs is then moved. That `mesh_anim_api` is registered does not tell it, as a game's own implementation may be there alone. With that one a file's mesh is made by its `morph_mesh_create`, as before, and has no levels made; with no `mesh_anim` at all the targets are left out, as before. `cog_morph_mesh_lods_make` goes by the same, and gives a list of the full mesh alone where they are not filled. A wrapper over the builtin's api does not see the meshes with targets that come with levels | [mesh_anim: simpler levels for meshes with targets](https://github.com/dvoyni/cog/issues/2469) |
| **A list made by `cog_mesh_lods_make` owns its meshes:** they go with the list, and the list counts as lost with them after a lost device, so that making it again into the same handle brings all back. A list made by `mesh_lods_create` owns none | [scene: meshes that share one pair of buffers](https://github.com/dvoyni/cog/issues/2465), [lod: `cog_mesh_lods_make`, levels made for a mesh built in code](https://github.com/dvoyni/cog/issues/2466) |
| **`mesh_anim` keeps what a frame gave by entity and mesh,** a short chain for each entity, in place of one mark an entity: where that mesh's moved vertices begin, or that its weights are all 0. For a skip for being under a pixel it keeps how far the targets that are on reach, so that a later view, which may be closer, works the weights out again only where that is over a pixel there, and one that serves the same camera never does | [mesh_anim: characters and faces drawn at the level each view shows](https://github.com/dvoyni/cog/issues/2463), [mesh_anim: targets that move less than a pixel are not moved](https://github.com/dvoyni/cog/issues/2464) |
| **A level given no size** takes over at √ of 1.5 × `triangle_pixels`, 8 by default, × the triangles of the last level before it that has a mesh: a thing covers about a third of the square of its size, and half its triangles face away, so each is then about that many pixels. It is never over half the size of the level before, so that no level is skipped for having more triangles than that one | [scene: each view draws the level for how large a thing stands in it](https://github.com/dvoyni/cog/issues/2452), [gltf: an artist's own levels, told by their objects' names](https://github.com/dvoyni/cog/issues/2470) |
| **Of a list whose sizes do not fall,** the last level whose size the thing stands under is drawn, so one that a later level covers whole is never seen, with no warning | [scene: each view draws the level for how large a thing stands in it](https://github.com/dvoyni/cog/issues/2452) |
| **Below its smallest size a thing is one level alone,** the simpler of the two it may have been between, which goes by the smallest size's share. The fade between those two ends at the smallest size at the latest, and one that would begin below it does not, so nothing jumps. A list's mesh of 0 that began to come above it goes on by its own share. What fades alone is always the one that goes, with bit 31, also where it comes after a mesh of 0: then its 7 bits fall from 126 to 0 | [scene: what becomes too small fades out](https://github.com/dvoyni/cog/issues/2459) |
| The names the decisions left open: `COG_MESH_MAX_LODS`, `cog_scene_level_choice`, `level_choice`, `direction` and `camera` in `cog_scene_detail`, `IS_FADING`, `cog:wgsl/fade` with `cog_fade`, `cog:wgsl/face_camera` with `cog_face_camera`. Those they gave stay, each a verb first where it is a call, or last in a plain function, as `cog_mesh_lods_make` | [scene: `cog_mesh_lods`, a list of meshes that an entity holds in place of its mesh](https://github.com/dvoyni/cog/issues/2451) on |

Where new code goes, where two tickets built at once would choose apart:

| What | Where | Ticket |
|---|---|---|
| both lists, the resources, their components' tables and what they derive | `src/scene/builtin/lods.c`; the first mesh and material are given by `given.c`, as sprites' and texts' are, which learns to give a part of what it gives them | [scene: `cog_mesh_lods`, a list of meshes that an entity holds in place of its mesh](https://github.com/dvoyni/cog/issues/2451), [scene: `cog_material_lods`, a level with a material of its own](https://github.com/dvoyni/cog/issues/2453) |
| which level, the sizes, the smallest size, the fade's zone and the bytes kept | `src/scene/builtin/levels.c`, called by `render.c`'s culling. The nearest point of a box is worked out in `src/terrain/builtin/patches.c` already: both take it from one inline beside `vertex_format.h` at scene's top | [scene: each view draws the level for how large a thing stands in it](https://github.com/dvoyni/cog/issues/2452), [scene: what stands under a pixel large is not drawn, and how a game says otherwise](https://github.com/dvoyni/cog/issues/2454), [scene: no flicker where levels switch at once](https://github.com/dvoyni/cog/issues/2455), [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456), [scene: a shadow's pass takes its camera's level, or the simplest](https://github.com/dvoyni/cog/issues/2457), [scene: what becomes too small fades out](https://github.com/dvoyni/cog/issues/2459) |
| the looks of all levels | `src/scene/builtin/render.c`, where the entities' are found, once [scene: each look found once a frame, however many kinds of mesh and material a scene mixes](https://github.com/dvoyni/cog/issues/2442) is in | [scene: each view draws the level for how large a thing stands in it](https://github.com/dvoyni/cog/issues/2452) |
| the variant that fades, and whether a shader can | `src/scene/builtin/variants.c` and `render.c` | [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456), [scene: a fade whose shader is not ready, and a shader that does not fade](https://github.com/dvoyni/cog/issues/2458) |
| the shaders' part | `src/scene/builtin/wgsl/fade.wgsl` and `face_camera.wgsl`, each embedded as `morph.wgsl` is | [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456), [scene: a card turned to the camera, by `FACE_CAMERA`](https://github.com/dvoyni/cog/issues/2461) |
| the noise | in `fade.wgsl`, written by `src/scene/builtin/wgsl/fade_noise.py`, which is committed beside it and run by hand, the same bytes each run | [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456) |
| rows and a plugin's drawings | `src/scene/builtin/drawing.c` | [scene: a plugin's own drawings of a thing that fades](https://github.com/dvoyni/cog/issues/2460) |
| meshes over one pair of buffers, and a list that owns its meshes | `src/scene/shared_mesh.h`, at scene's top since `src/gltf/` includes it; defined in `src/scene/builtin/mesh.c` and `lods.c` | [scene: meshes that share one pair of buffers](https://github.com/dvoyni/cog/issues/2465) |
| the triangles counted | `src/gfx/builtin/base/draw.c`, beside `cog.gfx.draws`, so that headless gfx counts them too | [gfx: `cog.gfx.triangles`, how many were drawn](https://github.com/dvoyni/cog/issues/2462) |
| which row's mesh is posed and moved, and what is under a pixel | `src/mesh_anim/builtin/draw.c` and `morph_draw.c`; how far a target reaches is `morph_box.c`'s already | [mesh_anim: characters and faces drawn at the level each view shows](https://github.com/dvoyni/cog/issues/2463), [mesh_anim: targets that move less than a pixel are not moved](https://github.com/dvoyni/cog/issues/2464) |
| targets packed for one mesh or several | `src/mesh_anim/morph_extras.c`, behind `morph_extras.h`: what `builtin/morph_pack.c` and the checks, the buffer and the release in `builtin/morph_mesh.c` are now, which keeps `morph_mesh_create` over it. `build.zig`'s `check-plugins` then checks the program with the loader of models against `mesh_anim/builtin`, and the others against all of `mesh_anim` as they are | [mesh_anim: simpler levels for meshes with targets](https://github.com/dvoyni/cog/issues/2469) |
| the simplifier's calls | `src/gltf/meshopt.c`; `vendor/meshoptimizer/` gains its files that simplify and that order triangles and vertices, under `meshopt_config.h` | [lod: `cog_mesh_lods_make`, levels made for a mesh built in code](https://github.com/dvoyni/cog/issues/2466) |
| which levels are made, their limits, and the sorted copy | `src/gltf/mesh_levels.c`, behind `mesh_levels.h`, which the loader and both plain functions call; it reads vertices of any layout by `src/scene/vertex_format.h` | [lod: `cog_mesh_lods_make`, levels made for a mesh built in code](https://github.com/dvoyni/cog/issues/2466) |
| the plain functions | `src/gltf/mesh_lods.c` and `src/gltf/morph_mesh_lods.c` | [lod: `cog_mesh_lods_make`, levels made for a mesh built in code](https://github.com/dvoyni/cog/issues/2466), [mesh_anim: simpler levels for meshes with targets](https://github.com/dvoyni/cog/issues/2469) |
| an artist's levels | `src/gltf/artist_levels.c`: which objects are levels of which, their parts, sizes and warnings; `loader.c` makes the meshes, and `skeletons.c` joins the skins | [gltf: an artist's own levels, told by their objects' names](https://github.com/dvoyni/cog/issues/2470), [gltf: an artist's level of several parts, and a card in their place](https://github.com/dvoyni/cog/issues/2471), [gltf: `lod_pixels`, and an artist's level with a skin of its own](https://github.com/dvoyni/cog/issues/2472) |
| tests | `tests/scene/lods_tests.c`, `card_tests.c` and, in its `builtin/`, `level_tests.c`, `fade_tests.c` and `shared_mesh_tests.c`; `tests/gltf/mesh_lods_tests.c` and `artist_level_tests.c`; `tests/mesh_anim/builtin/level_tests.c`; `tests/gfx/builtin/triangle_tests.c` | the ticket whose code each tests |
| the example and the benchmark | `examples/lods/`, its script `art.py`; `bench/lods/` | [lod: the `lods` example, the checklist's items and Zig's passage](https://github.com/dvoyni/cog/issues/2473), [lod: `bench-lods`, what levels save and cost, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2474) |

For shadows, each with the ticket that builds it. What the decisions left open, and why it is settled so:

| What | Ticket |
|---|---|
| **Scene reaches the shadows' code by a struct of hooks,** `scene_shadow_hooks` in `src/scene/builtin/scene.h`, empty until `cog_shadows_register` fills it, as `mesh_anim_morph_hooks` is filled. That function is defined in `shadows.c`, which names the rest of their code, and nothing of scene's names `shadows.c`, so a static or web game that does not call it links none of it. The calls of the api are in a file of scene's that goes through the hooks and has each refusal. Both components are scene's own and registered with its others, so a file or a save that holds one loads in any game | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497) |
| **The lookup's text comes by the hooks too.** `cog:wgsl/lighting` includes `cog:wgsl/shadows`, always, since the preprocessor takes no `#include` inside an `#if`. Scene embeds under that id the text the hooks give, or else a few lines of its own, `no_shadows.wgsl`, whose `cog_shadow` gives 1 and which tests no flag. So where shadows are not registered there is no second variant of anything either, with no rule for it | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497) |
| **The flag is `IS_SHADOWED`,** tested in `cog:wgsl/shadows` alone, as `IS_FADING` is in `cog:wgsl/fade`. Not `HAS_SHADOWS`, which a material's texture named `shadows` would set. A shader that does not include the lighting does not test it, as `unlit`, sprites' and texts' do not, and so has no second variant | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497) |
| **A pass says it takes the shadowed variant by `is_shadowed`** in `cog_scene_pass`, which `draw_shadows` sets with the bindings and nobody else needs to: without those bindings such a pass draws nothing | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497) |
| **Which variant is drawn:** the shadowed one where it is ready. Else the plain one where it was asked for before, drawn or not ready yet; where it never was, only the shadowed one is asked for, and the plain one once that has failed, which is logged once for the material. A thing that fades wants both flags, and falls back to its shadowed variant without the fade before the plain ones | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497) |
| **The scene remembers that a light asked:** `scene_api->update` notes the first `cog_light` with `cast_shadows` it meets, its entity hidden or not, and its intensity whatever it is. Until then `draw_shadows` leaves the pass as it is. `cog_light` reads an intensity of 0 as 1, so a lamp to be lit later is placed at load on a hidden entity, which is off, and not with an intensity of 0 | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497) |
| **A pass has its faces and its bias by three fields of `cog_scene_pass`,** `shows_both_faces`, `depth_bias` and `depth_bias_slope`, the two named and counted as `cog_gfx_pipeline_desc`'s are. They are part of what a material's pipeline is found by. Any pass of a game's own may set them, and 0 in all three is what a pass does today | [scene: the pass `depth`, in lit, in unlit and in a shader of the game's own](https://github.com/dvoyni/cog/issues/2496) |
| **Where `depth` runs a shader's `fs_color`, it runs its `vs_color` too,** whether it has a `vs_depth` or not, since the two stages have to agree on what passes between them. What they write to no target is dropped, and so the pass takes no colour attachment: one that has any is refused | [scene: the pass `depth`, in lit, in unlit and in a shader of the game's own](https://github.com/dvoyni/cog/issues/2496) |
| **What `depth` leaves out it leaves out for everyone:** blended materials, those with `no_depth_write`, sprites and texts are not drawn in a pass of that name, a game's own pass among them. `cog_no_shadow`, `smallest_size` and the swept slice are not the pass's: the shadows' code gives them to scene's drawing by a private call, so a game that draws `depth` for a camera has everything solid in it | [scene: the pass `depth`, in lit, in unlit and in a shader of the game's own](https://github.com/dvoyni/cog/issues/2496), [scene: `cog_no_shadow`, a thing that casts none](https://github.com/dvoyni/cog/issues/2500), [scene: each cascade draws only what can darken its slice](https://github.com/dvoyni/cog/issues/2502) |
| **A plugin culls by planes it is given.** `cog_scene_draw_data` gains `planes` and `plane_count`, those a view is culled by: six for any view but a cascade's, whose swept slice has more, 16 at most. Terrain takes its patches through them in place of the six it works out from the matrices. Scene tests 8 planes at once today, and takes two such groups where there are more | [scene: each cascade draws only what can darken its slice](https://github.com/dvoyni/cog/issues/2502) |
| **A map's near plane is found before the hook:** things are culled with no near plane, the nearest of what stays gives it, and only then is `cog.scene.draw` triggered, so the `projection` a subscriber reads is the one drawn with | [scene: each cascade draws only what can darken its slice](https://github.com/dvoyni/cog/issues/2502) |
| **`cog_no_shadow` is a component with no type in C,** a tag, since C has no struct without a field: `scene_api->no_shadow_component()` gives its id, and a file writes it `"cog_no_shadow": {}` | [scene: `cog_no_shadow`, a thing that casts none](https://github.com/dvoyni/cog/issues/2500) |
| **At most 9 `samples` a side, 4 `suns` and 64 `most_spots`.** 81 comparisons a pixel are past what any device here carries, and a wider edge is had by `spacing`. 4 suns of 4 cascades are 16 maps and with 64 spots 80, which with their matrices take 6.4 KB of a uniform buffer of at most 64, and 80 layers are far under the 256 a texture may have | [scene: `cog_shadow_settings`, a game's shadows set and read](https://github.com/dvoyni/cog/issues/2499), [scene: more than one sun casts](https://github.com/dvoyni/cog/issues/2505), [scene: which spot lights cast, where more ask than may](https://github.com/dvoyni/cog/issues/2509) |
| **A light finds its map by its place in `lights`,** from a table of 256 in the buffer, four to a `vec4u`. Scene puts the lights that ask for shadows first in each view's list, so a light is past the table only in a view with more than 256 that ask, and then it lights without a shadow. `CogLight` stays as it is | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497), [scene: spot lights cast shadows](https://github.com/dvoyni/cog/issues/2508) |
| **`get_shadow_settings` gives zeros where no shadows are registered,** and never fails, so a game that reads, changes and sets gets its one refusal from the setter | [scene: `cog_shadow_settings`, a game's shadows set and read](https://github.com/dvoyni/cog/issues/2499) |
| **With `cascades` 0 the rest of the sun's numbers are not looked at,** by the setter either, so that a `camera` of all zeros, no shadows but where a camera says so, is a setting and not a mistake | [scene: `cog_shadow_settings`, a game's shadows set and read](https://github.com/dvoyni/cog/issues/2499) |
| **The brightest sun** is the one whose `intensity` times the largest of its colour's three is the largest, and of two alike the one whose entity has the lower index, so that they do not change places | [scene: the sun casts shadows, by one map](https://github.com/dvoyni/cog/issues/2498), [scene: more than one sun casts](https://github.com/dvoyni/cog/issues/2505) |
| **Spot lights are picked once a frame,** at the first `draw_shadows` of it, by the cameras it was called for in the frame before and by this one, in all scenes together, since the maps are one set for the game. A camera new in the frame gets its lights' shadows a frame later. A light takes a place that was to spare as the frame before ended with its shadow whole, since no light then in view waited for one, so it is new: the first of a level or a flashlight. Where lights in view had all the places, whoever gains one fades in. A light's map shows the levels of detail of the camera that shows it largest. A light that is gained waits until the one it takes the place of has faded out, so no more than `most_spots` cast but where that was just lowered, and one that goes out of view keeps its place while there is room | [scene: which spot lights cast, where more ask than may](https://github.com/dvoyni/cog/issues/2509) |
| **How large a spot light stands on the screen** is the diameter of the sphere round its cone times that camera's pixels a metre at the sphere's nearest point, as a thing's size is | [scene: which spot lights cast, where more ask than may](https://github.com/dvoyni/cog/issues/2509) |
| **The bias of a pipeline changes as one:** while those of new `depth_bits`, `slope_bias` or `constant_bias` compile, maps are drawn with the old ones, all of them, and go over in the frame after one in which none is waited for. One that fails does not hold it up. What is asked for is what the frame's maps hold, so a thing that comes into one later waits for its own | [scene: shadow maps let go of, and settings changed while the game runs](https://github.com/dvoyni/cog/issues/2510) |
| **What the GPU alone knows has a number from who wrote it.** What a map shows is told from what scene has on the CPU: the rows, their meshes, materials, matrices, shares of a fade, joints' matrices and drawings' numbers. For the rest `cog_scene_draw_data` has a column, `versions`, in which `mesh_anim` puts a number made of the weights that moved a row's vertices, and terrain one of how many times its land was raised, with the camera's place where points of it slide between levels | [scene: a shadow map kept while nothing in it changes](https://github.com/dvoyni/cog/issues/2512) |
| **The number is made before a map is laid out,** so that one that is kept is neither sorted nor uploaded, and of a sun's map only where its camera stands where it stood, since a view that goes by whole texels may stay while the camera moves. While a new bias compiles each map is drawn, since drawing asks for the pipelines | [scene: a shadow map kept while nothing in it changes](https://github.com/dvoyni/cog/issues/2512) |
| **A spot light holds its layer with its place,** the lowest that is free as something first casts in it. An array with layers to spare is let go of after `unused_time`, and the lights then take the first ones anew | [scene: a shadow map kept while nothing in it changes](https://github.com/dvoyni/cog/issues/2512) |
| **A shader of the game's own is one whose id does not begin with `cog:`,** or that has none | [scene: a shadow map kept while nothing in it changes](https://github.com/dvoyni/cog/issues/2512) |
| **The fades and `unused_time` count by `platform_api->loop_time`,** as scene's clock does, but not by any scene's time scale | [scene: which spot lights cast, where more ask than may](https://github.com/dvoyni/cog/issues/2509), [scene: shadow maps let go of, and settings changed while the game runs](https://github.com/dvoyni/cog/issues/2510) |
| The names the decisions left open: `IS_SHADOWED`, `is_shadowed`, `shows_both_faces`, `depth_bias` and `depth_bias_slope` of a pass, `planes`, `plane_count`, `versions`, `camera_shadows_component`, `no_shadow_component`, `cog:wgsl/shadows` and what it declares, `cog.scene.shadow_maps` and `cog.scene.shadow_maps_kept`. Those they gave stay | [scene: the pass `depth`, in lit, in unlit and in a shader of the game's own](https://github.com/dvoyni/cog/issues/2496) on |

Where new code goes, where two tickets built at once would choose apart. All of it that only a game with shadows needs is in files that `shadows.c` alone leads to:

| What | Where | Ticket |
|---|---|---|
| the hooks, the calls of the api through them, the line for a light that asks where nothing is registered | `src/scene/builtin/shadow_calls.c`, which every game with scene has; the struct is in `scene.h` | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497) |
| `cog_shadows_register`, `draw_shadows`'s own work, the bindings and the buffer | `src/scene/builtin/shadows.c`, behind `shadows.h`, which the files below share | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497), [scene: the sun casts shadows, by one map](https://github.com/dvoyni/cog/issues/2498) |
| the settings, their defaults and checks | `src/scene/builtin/shadow_settings.c` | [scene: `cog_shadow_settings`, a game's shadows set and read](https://github.com/dvoyni/cog/issues/2499) |
| a cascade's sphere, its texels, its swept slice; an orthographic camera's; a spot light's matrices. Arithmetic alone, with no GPU | `src/scene/builtin/shadow_fit.c` | [scene: the sun casts shadows, by one map](https://github.com/dvoyni/cog/issues/2498), [scene: cascades, sharp shadows near and coarse ones far off](https://github.com/dvoyni/cog/issues/2501), [scene: each cascade draws only what can darken its slice](https://github.com/dvoyni/cog/issues/2502), [scene: shadows under an orthographic camera](https://github.com/dvoyni/cog/issues/2503), [scene: spot lights cast shadows](https://github.com/dvoyni/cog/issues/2508) |
| the two arrays, their growth and letting go, the pipelines' old bias | `src/scene/builtin/shadow_maps.c` | [scene: the sun casts shadows, by one map](https://github.com/dvoyni/cog/issues/2498), [scene: spot lights cast shadows](https://github.com/dvoyni/cog/issues/2508), [scene: shadow maps let go of, and settings changed while the game runs](https://github.com/dvoyni/cog/issues/2510) |
| which spot lights cast, and their fades | `src/scene/builtin/shadow_spots.c` | [scene: spot lights cast shadows](https://github.com/dvoyni/cog/issues/2508), [scene: which spot lights cast, where more ask than may](https://github.com/dvoyni/cog/issues/2509) |
| what each map holds, and whether it is kept; its number is made in `render.c`, which alone sees what a view shows | `src/scene/builtin/shadow_kept.c` | [scene: a shadow map kept while nothing in it changes](https://github.com/dvoyni/cog/issues/2512) |
| the pass `depth`: what it draws, by which entry points; faces and bias | `src/scene/builtin/material.c` and `render.c` | [scene: the pass `depth`, in lit, in unlit and in a shader of the game's own](https://github.com/dvoyni/cog/issues/2496) |
| the shadowed variant, and what stands in for it | `src/scene/builtin/variants.c` and `material.c` | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497) |
| the shaders' part | `src/scene/builtin/wgsl/shadows.wgsl`, and `no_shadows.wgsl`, which stands in for it | [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497), [scene: the sun casts shadows, by one map](https://github.com/dvoyni/cog/issues/2498) |
| `cog_no_shadow` and `cog_camera_shadows` as components | `src/scene/builtin/components.c` | [scene: `cog_no_shadow`, a thing that casts none](https://github.com/dvoyni/cog/issues/2500), [scene: `cog_camera_shadows`, and a scene of several cameras](https://github.com/dvoyni/cog/issues/2504) |
| tests | in `tests/scene/builtin/`, `depth_tests.c`, `shadow_variant_tests.c`, `shadow_tests.c` for what is read by pixels, `shadow_settings_tests.c`, `shadow_maps_tests.c` for settings changed while shadows are seen, `shadow_fit_tests.c`, `shadow_spot_tests.c` and `shadow_kept_tests.c`; `tests/terrain/builtin/shadow_tests.c` | the ticket whose code each tests |
| the example and the benchmark | `examples/shadows/`; `bench/shadows/` | [shadows: the `shadows` example, the checklist's items and Zig's passage](https://github.com/dvoyni/cog/issues/2513), [shadows: `bench-shadows`, what they cost, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2514) |

For settings, each with the ticket that builds it. What the decisions left open, and why it is settled so:

| What | Ticket |
|---|---|
| **Ranges** are in architecture.md's tables. A size, a distance or a margin is 0 or more where 0 has a meaning, and above 0 where it would divide by it or leave a thing with no end. An upper end is there only where more has no meaning: a part of a whole, 7 errors, a `slide` of a half, and 1000 `box_poses`, past which a count of poses would only hold a frame up | each |
| **Each feature checks its own struct,** by a table of its fields' ranges in the file that holds its defaults, as `shadow_settings.c` has one. The code is not shared: the tickets are built at once, and it is a few lines for each. What is checked is a copy, and that copy is what is kept, under a mutex | each |
| **A frame's numbers are read once,** as its first view asks, as `detail` is today, so that its views agree whatever is set meanwhile. `get` gives what was set last, in a render too | [scene: levels of detail set by one struct, which can be read back](https://github.com/dvoyni/cog/issues/2527), [terrain: how fine land is drawn and where its colour picture begins, set by the game](https://github.com/dvoyni/cog/issues/2531), [mesh_anim: how the boxes of moving characters are made, and which morph targets are too small to show, set by the game](https://github.com/dvoyni/cog/issues/2533) |
| **A list keeps the `triangle_pixels` it was made by,** since `mesh_lods_create` does not know its meshes' triangles yet, which may still be loading. The loader of models reads it by `scene_api->get_detail_settings` as it makes an artist's levels | [scene: levels of detail set by one struct, which can be read back](https://github.com/dvoyni/cog/issues/2527) |
| **`errors` past `error_count` are not looked at,** nor refused, so a game that lowers the count leaves the rest as it is. All other fields are checked at an `error_count` of 0 too, where the list is the mesh's alone | [scene, mesh_anim: how the levels cog makes of a mesh are made, chosen by the game](https://github.com/dvoyni/cog/issues/2528) |
| **The defaults of `cog_mesh_lods_settings` are had by NULL,** and by nothing else where no loader of models is linked: a game that changes one field writes all five, or, where it has the loader, begins from `cog_gltf_loader_get_settings().mesh_lods`. What the game set there does not reach `cog_mesh_lods_make`, so a mesh from code is the same with the loader and without | [scene, mesh_anim: how the levels cog makes of a mesh are made, chosen by the game](https://github.com/dvoyni/cog/issues/2528), [gltf: one struct for how models load, and how their levels are made, for one model too](https://github.com/dvoyni/cog/issues/2529) |
| **How many levels and how much room** follow from the settings: `GLTF_MESH_MAX_LEVELS` is `COG_MESH_MAX_LODS`, and the simpler levels' indices take at most the sum of the powers of `most_triangles_kept`, from the first to `error_count`, times the mesh's | [scene, mesh_anim: how the levels cog makes of a mesh are made, chosen by the game](https://github.com/dvoyni/cog/issues/2528) |
| **A model's settings are one copy,** taken from the game's as its file is read, over which its traits' keys go. Each key is checked by itself, by the field's range, and `errors` as a whole, so what comes of both is always in range | [gltf: one struct for how models load, and how their levels are made, for one model too](https://github.com/dvoyni/cog/issues/2529) |
| **A wrong value inside `mesh_lods` fails the model,** as one of any trait does, with the traits' path and the line, `mesh_lods.errors[1] is 0.01, not above 0.02, the one before it`. So does a `mesh_lods` that is no object. An unknown key there is warned of with its line, `cog knows no trait "mesh_lods.error_count"`, and skipped: `error_count` is one, since the length of `errors` is the count | [gltf: one struct for how models load, and how their levels are made, for one model too](https://github.com/dvoyni/cog/issues/2529) |
| **A lost device makes a model's levels again as they were,** though the game has set others since: their number is the list's, which stays, and a mesh of it that is not made again fails. So the loader keeps the settings that each model was loaded by, its traits' over the game's. A reload sets its materials' numbers again too, so they also keep its glass as clear as it was. All else that the settings shape stays on the CPU, and a reload leaves it | [gltf: one struct for how models load, and how their levels are made, for one model too](https://github.com/dvoyni/cog/issues/2529) |
| **`curve_rate` counts beside `motions_only`,** the one trait that does | [gltf: lamps with no range, clear glass, light's scale and curves, set for the game or one model](https://github.com/dvoyni/cog/issues/2530) |
| **32 steps between two keys of a curve stay the most,** so what is checked of a file's size does not depend on `curve_rate` | [gltf: lamps with no range, clear glass, light's scale and curves, set for the game or one model](https://github.com/dvoyni/cog/issues/2530) |
| **At a `least_glass_cover` of 0 wholly clear glass is not seen,** its highlights gone with it, since glass is drawn by plain blending, which multiplies them by its alpha. Glass whose highlights stay is [its own ticket](https://github.com/dvoyni/cog/issues/2258)'s | [gltf: lamps with no range, clear glass, light's scale and curves, set for the game or one model](https://github.com/dvoyni/cog/issues/2530) |
| **Terrain's numbers are in each terrain's own uniform,** `CogTerrain`, at its end, written anew for those drawn in the first frame after a change. A view's number in `versions` is another for other numbers where its land slides, or a shadow's kept map would show the old shape | [terrain: how fine land is drawn and where its colour picture begins, set by the game](https://github.com/dvoyni/cog/issues/2531) |
| **The ground's vars lie in one struct,** `CogGroundMaterial`, `repeat_every` first, then `height_blend` and `triplanar_sharpness`, each an `f32`: 1040 bytes. [terrain: no torn triangles near 45°, and far land that keeps its shine](https://github.com/dvoyni/cog/issues/2422) and [terrain: repeats hidden for each ground by itself](https://github.com/dvoyni/cog/issues/2424) add theirs after those, so nothing moves. The variable is `ground_material`, at the binding `repeat_every` had. A whole `repeat_every` bound by `material_set_binding` is no longer had: a var does it | [terrain: how sharply grounds meet, and from which sides they are laid, as vars of the material](https://github.com/dvoyni/cog/issues/2532) |
| **A var's default that is not 0 comes from who declares the struct.** A material's uniform is zeros where nothing is set, but for the structs of scene's own shaders, and `height_blend` 0 means something, so the shader cannot tell it from one never set. Scene names nothing of terrain's, and what one module uses of another is public, so `cog_scene_api` gains `material_set_struct_defaults`, which terrain calls as it embeds its includes, and a plugin of a game's with an include of its own may too. `repeat_every` keeps its rule, 0 being 4, since a list shorter than the grounds leaves zeros | [terrain: how sharply grounds meet, and from which sides they are laid, as vars of the material](https://github.com/dvoyni/cog/issues/2532) |
| **`box_margin` has every box worked out again** at the next update, as a resource that changed has, and `box_poses` leaves the boxes there are. At `smallest_morph` 0 no mesh with a weight on is skipped | [mesh_anim: how the boxes of moving characters are made, and which morph targets are too small to show, set by the game](https://github.com/dvoyni/cog/issues/2533) |
| **A card that is fully turned needs to know where the view's top is,** in a light's view its camera's: `cog_scene_detail` gains `up`, which `camera_get_detail` and every view of scene's fill, and `CogScene` an `up` beside `detail`. One of {0}, as in a measure a game filled by itself, is the world's. It turns to the camera's place and not against the way a perspective one looks, as `FACE_CAMERA` does, so a card at the picture's edge is as wide as one in its middle. A kept map's number takes `up` in for such a card | [scene: a card that faces the camera fully, from above and below too](https://github.com/dvoyni/cog/issues/2534) |
| The names the decisions left open: `ground_material`, `CogGroundMaterial`, `material_set_struct_defaults`, `up` in `cog_scene_detail` and in `CogScene`, `cog_face_camera_fully`. Those they gave stay | each |

Where new code goes, where two tickets built at once would choose apart. AGENTS.md and architecture.md's [Repository](architecture.md#repository) name a file with the ticket that adds it:

| What | Where | Ticket |
|---|---|---|
| `cog_detail_settings`: defaults, ranges, set, get and the frame's own | `src/scene/builtin/detail_settings.c`, which takes the setters out of `detail.c` and `levels.c`; both read it, and `render.c` for the frame | [scene: levels of detail set by one struct, which can be read back](https://github.com/dvoyni/cog/issues/2527) |
| the size of a level given none | `src/scene/level_pixels.h`, which is given `triangle_pixels` | [scene: levels of detail set by one struct, which can be read back](https://github.com/dvoyni/cog/issues/2527) |
| `cog_mesh_lods_settings`: defaults and ranges | `src/gltf/mesh_levels.h` and `mesh_levels.c`, which both plain functions and the loader's settings call | [scene, mesh_anim: how the levels cog makes of a mesh are made, chosen by the game](https://github.com/dvoyni/cog/issues/2528) |
| `cog_gltf_settings`: defaults, ranges, set, get, and the reading of `mesh_lods` and of the keys that are numbers from traits | `src/gltf/settings.c`, behind `settings.h`; `loader.c` keeps what each model was made by | [gltf: one struct for how models load, and how their levels are made, for one model too](https://github.com/dvoyni/cog/issues/2529), [gltf: lamps with no range, clear glass, light's scale and curves, set for the game or one model](https://github.com/dvoyni/cog/issues/2530) |
| `cog_terrain_settings`: the same, and the frame's own | `src/terrain/builtin/settings.c`; `patches.c` reads it, and `gpu_copy.c` writes it into each uniform | [terrain: how fine land is drawn and where its colour picture begins, set by the game](https://github.com/dvoyni/cog/issues/2531) |
| the defaults of a struct given by a plugin | `src/scene/builtin/embedded.c`, beside those of scene's own | [terrain: how sharply grounds meet, and from which sides they are laid, as vars of the material](https://github.com/dvoyni/cog/issues/2532) |
| `cog_mesh_anim_settings`: the same as terrain's | `src/mesh_anim/builtin/settings.c`; `box.c`, `skin_box.c` and `morph_draw.c` read it | [mesh_anim: how the boxes of moving characters are made, and which morph targets are too small to show, set by the game](https://github.com/dvoyni/cog/issues/2533) |
| a card fully turned | `src/scene/builtin/wgsl/face_camera.wgsl`, beside `cog_face_camera` | [scene: a card that faces the camera fully, from above and below too](https://github.com/dvoyni/cog/issues/2534) |
| tests | `tests/scene/builtin/detail_settings_tests.c`, `tests/gltf/settings_tests.c`, `tests/terrain/builtin/settings_tests.c`, `tests/mesh_anim/builtin/settings_tests.c`; `tests/gltf/mesh_lods_tests.c`, `tests/terrain/builtin/ground_tests.c` and `tests/scene/builtin/card_tests.c` for the rest | the ticket whose code each tests |

For fog, each with the ticket that builds it. What the decisions left open, and why it is settled so:

| What | Ticket |
|---|---|
| **The flags are `IS_FOGGED` and `IS_FOGGED_BY_HEIGHT`,** the second given beside the first where `thinning` is above 0, and, beside the first alone, `IS_BLENDED_PREMULTIPLIED`, `IS_BLENDED_ADD` and `IS_BLENDED_MULTIPLY`. Not `HAS_FOG`, which a material's texture named `fog` would set. Alpha needs none, since it mixes as what does not blend does. So a material has one more variant for each kind of fog it is seen in, and no more for its blending | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), [scene: sprites and texts in fog, and each blending fading in its own way](https://github.com/dvoyni/cog/issues/2538), [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| **All are tested in `cog:wgsl/fog`,** so a shader that does not include it has no second variant. cog's own shaders have their calls, and the world's place or the number that they pass from stage to stage for it, under `//#if IS_FOGGED` too, so that without fog their entry points are word for word what they are today, which a test compares | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), [scene: sprites and texts in fog, and each blending fading in its own way](https://github.com/dvoyni/cog/issues/2538), [terrain: land in fog](https://github.com/dvoyni/cog/issues/2542) |
| **`NO_FOG` is tested there too,** as `IS_FOGGED & !NO_FOG`, and so is a feature of every shader with the include. Scene gives a material that has it neither flag of fog nor of blending, so it is compiled once | [scene: `out_of_fog` and `NO_FOG`, things that take less fog or none](https://github.com/dvoyni/cog/issues/2540) |
| **A pass named `depth` is given no fog,** a camera's own among them, since where it runs `fs_color` it does so for what that discards | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536) |
| **Fog's numbers lie in `CogScene` after `up`,** from byte 188 to 240, as the surface below has them. `up` was added since the research counted 80 free bytes, and 68 were left; `lights` stays at 256. They are zeros in a view with no fog. What can be worked out once a view is, so a shader gets rates and not the distance, and no shader of a game's reads them by itself | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| **One formula for the three forms, with no branch:** over `m`, metres past `start`, `min(m * rates.x, 1) + 1 - exp2(-m * (rates.y + m * rates.z))`, times `most_cover`, where of the three rates those of the other forms are 0. With `h` as `half_distance` less `start` they are `0.5 / h` for linear, `1 / h` for exponential and `1 / h²` for squared. `h` is a millimetre at least, so a `half_distance` that is not past `start` is a wall | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536) |
| **A number is brought into its range as a view is laid out,** not in the component, which stays as the game wrote it. One not finite counts as its default and not as the least, as in `cog_camera_shadows` it does | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536) |
| **An orthographic camera's distance is counted from its own place,** along its view, and what is behind that has none. Not from its near plane, which is 1000 m behind it by default, so that `start` and `half_distance` would mean nothing that a game can see. Each pixel's way then begins on the camera's plane, straight behind it, and height is summed along that | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| **The sum by height** is `m` times the mean of the density on the whole way from the camera, `start` not cut off it: what lies below `level` counts as full, and what lies above by the difference of how thick it is at the way's two ends, over what the way climbs, as the code below has it. Heights are in the metres in which fog halves, `thinning`, and a way that climbs less than 0.0007 of those counts as climbing so much, so that nothing jumps as the view turns level. How high the camera stands above `level`, and how thick it is there, are the same for the whole view, so they are worked out once, on the processor. With that and powers of 2 in place of e, by [terrain: land in fog](https://github.com/dvoyni/cog/issues/2542), fog takes about a tenth less of the small Radeon's time than the numbers after this say. Tried in 32-bit numbers against exact ones, at 300 000 places for each `thinning`, from 1 to 4000 m away, what it hides is off by 0.0006 of a thing at most, whatever `thinning` is, and by 0.001 where a GPU's `exp` is 2 steps off: a quarter of a step of an 8-bit picture. The formula that stood here before was off by 0.0003 from a metre up, but by 0.003 at 0.1 m and by 0.03 at a centimetre, and took a third longer: on the small Radeon fog by height added 0.45 ms to `lit` over the whole screen by it, and 0.36 by this. The prototype's changed over to another at a slope of 0.05, which shows | [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| **A `thinning` above 0 and under a centimetre counts as one,** since below that the sum loses its figures, and by eye it is an edge either way | [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| **With a fall of 0 the mean is 1,** to 3 parts in 10 000, so the variant by height draws fog with none right. So what has that variant alone, as `thinning` goes to 0, is drawn by it with nothing wrong, until the other is ready | [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| **Which variant is drawn.** A thing may want shadows, fog of a kind and a fade at once. Tried in this order, each as its fading variant first where the thing fades, and doubles passed over: all it wants; the same shadows with the other kind of fog; no shadows with the fog it wants; no shadows with the other kind; its shadows without fog; neither. The first that is ready is drawn. Only the first is asked for. Each of the rest is looked at where something asked for it before, and is asked for only once all before it have failed, so nothing is compiled only to stand in. This is what shadows' rule becomes, with two more choices. In a view with no fog one in fog is the other kind, in both its places: there `CogScene`'s numbers are zeros, by which it draws the same, so that what was only ever drawn in fog does not vanish as its camera loses it. It is looked at alone and never asked for | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| **So as fog comes on** a thing keeps its shadows and has no fog for that while; as a light first casts in fog it keeps its fog; and as `thinning` leaves 0 it keeps even fog. Where fog alone and shadows alone are both there, fog is drawn, since a thing with none stands out more. A thing never drawn before is not there until its variant is, as with any new material. A failure is logged for a material once for each of the two that it is drawn without | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536) |
| **A camera with `most_cover` 0 is given the flags all the same,** all zeros among them, which is how a game compiles ahead. It pays for fog and sees none, and one that is to pay nothing has no component | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536) |
| **The plain clear is the fog at the far plane straight ahead,** worked out on the processor by the same formula, mixed linear into the clear's own colour, its alpha kept. At the picture's middle it is exact, and for an orthographic camera everywhere. Towards the sides a perspective one's far plane is farther, so there thin fog of another colour than the clear's is a little too weak; a `clear_color` of the fog's colour is right everywhere, and the docs say so. So the test in thin fog has a plane of the clear's colour, read at the picture's middle | [scene: the background takes the fog, in the forward pipeline and in a game's own](https://github.com/dvoyni/cog/issues/2537) |
| **The background's triangle is drawn right before the first thing that does not hide it,** at the far plane and tested by depth, so that fog is worked out once for each pixel, for the land or for what is behind it. What hides it is a material that writes colour and depth, blends by nothing and is drawn where its depth is less than what is there, which is never at the far plane. So a sky, which writes none or is compared by `less_equal`, and all that blends are drawn over it, and nothing is drawn in another order than it was. **It is drawn before all** where depth cannot tell: in a pass with no depth target, with one that it keeps or clears to another number than 1, and with several colour targets. On the small Radeon at 1920 × 1080 fog by height adds so 0.37 ms to `lit` ground over the whole screen, 0.39 over its lower half, and 0.41 where there is nothing but the background. Drawn first always it added 0.78 and 0.59: a triangle of one colour takes 0.03, and the rest is the fog's arithmetic. Worked out at fewer places than every pixel it would show a line, since mist of 2 m is 2 pixels high at the far plane. So a game whose sky covers the picture sets `keep_clear_color`, and pays nothing for what is not seen. What the land of `bench/terrain/` takes is measured by [fog: rows in `bench-terrain`, what it costs, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2544) | [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| **It is drawn into the pass's first colour target alone.** A pipeline writes every colour target of its pass, so in a pass with several it is drawn in a gfx pass of its own before, over the first, which the pass then keeps | [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| **With a viewport that leaves part of the target out,** the forward pipeline paints the viewport by `cog:shaders/clear` as today, in the fogged colour. In a game's pass, whose clear covers the whole target, the target is cleared to the pass's own colour and the viewport painted after | [scene: the background takes the fog, in the forward pipeline and in a game's own](https://github.com/dvoyni/cog/issues/2537), [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| **The background takes the clear of the pass,** its first target's, and not the camera's `clear_color`, which in the forward pipeline are one. With `fogs_background` and a target that is kept, no camera, a camera with no fog or `keep_clear_color` nothing happens, and nothing is logged, so a pipeline sets it for every camera | [scene: the background takes the fog, in the forward pipeline and in a game's own](https://github.com/dvoyni/cog/issues/2537) |
| **`out_of_fog` lies where nothing moves:** in `CogLitMaterial` after `occlusion_strength`, at byte 44, which was padding, so the struct stays 48 bytes; in `CogGroundMaterial` after `triplanar_sharpness`, at 1032 of 1040. `CogUnlitMaterial` has no room, and games bind its 16 bytes whole today, some from a buffer of their own, which scene could not lengthen and for which WebGPU would refuse the whole frame. So it stays as it is, and `unlit` has `out_of_fog` as a uniform of its own, at binding 3 of group 1. A game sets either by the one name | [scene: `out_of_fog` and `NO_FOG`, things that take less fog or none](https://github.com/dvoyni/cog/issues/2540), [terrain: land in fog](https://github.com/dvoyni/cog/issues/2542) |
| **The shader holds `out_of_fog` to 0 to 1,** since a var is never refused, and multiplies `cog_fog_get` by what is left of 1. So `lit`, `unlit` and terrain call the two functions and not `cog_fog` | [scene: `out_of_fog` and `NO_FOG`, things that take less fog or none](https://github.com/dvoyni/cog/issues/2540), [terrain: land in fog](https://github.com/dvoyni/cog/issues/2542) |
| **`cog_fog_far` takes the far plane and not a great distance,** so a sky, the background and the land's last metre agree. Under a perspective camera the place is where the way meets the far plane, and under an orthographic one the place straight ahead of the camera's own, whatever the direction. There a sky by height calls `cog_fog` with the place on the far plane | [scene: a sky and a game's own shader in fog, by the docs' two shaders](https://github.com/dvoyni/cog/issues/2541) |
| The names the decisions left open: `COG_FOG_SQUARED`, `COG_FOG_EXPONENTIAL`, `COG_FOG_LINEAR`, `fog_component`, the flags, and `CogScene`'s `fog_*`. Those they gave stay | each |

The sum by height, as it was built, under a perspective camera, where `metres` is what is past `start`:

```wgsl
let start = scene.fog_above;
var climb = (world_position.y - scene.camera_position.y) * scene.fog_fall;
climb = select(climb, 7e-4, abs(climb) < 7e-4);
let end = start + climb;
let below = clamp(-min(start, end), 0.0, abs(climb));
let above = 1.442695 * abs(scene.fog_at_camera - exp2(-max(end, 0.0)));   // 1 / ln 2
let full_metres = metres * (below + above) / abs(climb);
```

Where new code goes, where two tickets built at once would choose apart. AGENTS.md and architecture.md's [Repository](architecture.md#repository) name a file with the ticket that adds it:

| What | Where | Ticket |
|---|---|---|
| the defaults, the ranges, a view's numbers, the far plane's fog on the processor, and the background, its colour and its pipeline | `src/scene/builtin/fog.c`, declared in `scene.h` | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), [scene: the background takes the fog, in the forward pipeline and in a game's own](https://github.com/dvoyni/cog/issues/2537), [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| the component and its description | `src/scene/builtin/components.c` | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536) |
| `cog:wgsl/fog` | `src/scene/builtin/wgsl/fog.wgsl` | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536) |
| the background's triangle, which calls `cog_fog` with the place on the far plane, right under every camera | `src/scene/builtin/wgsl/fog_background.wgsl` | [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| the flags, and the order of what stands in | `src/scene/builtin/variants.c` and `material.c` | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), [scene: sprites and texts in fog, and each blending fading in its own way](https://github.com/dvoyni/cog/issues/2538) |
| where a view's numbers are written, and where a pass has its background | `src/scene/builtin/render.c`, by calls into `fog.c` | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), [scene: the background takes the fog, in the forward pipeline and in a game's own](https://github.com/dvoyni/cog/issues/2537) |
| terrain's call and its var | `src/terrain/builtin/wgsl/terrain_shader.wgsl`, `ground.wgsl` | [terrain: land in fog](https://github.com/dvoyni/cog/issues/2542) |
| tests | `tests/scene/builtin/fog_tests.c`, `tests/scene/builtin/fog_shader_tests.c` for the docs' two shaders, `tests/terrain/builtin/fog_tests.c` | the ticket whose code each tests |
| the example and the benchmark | `examples/terrain/`; `bench/terrain/` | [terrain: the example's `Fog` button, haze, mist and none, and the fog under the sea](https://github.com/dvoyni/cog/issues/2543), [fog: rows in `bench-terrain`, what it costs, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2544) |

### The API surface

Each ticket changed api.md and its header for its part, and together they reached this. Where a comment below is short, api.md has the whole of it: a rule its caller could trip over is on the call it governs.

Versions, each moved once since v0.2.0 (see [Versions](architecture.md#versions)): core's from 2.2.0 to 2.3.0 and ecs's from 1.0.0 to 1.1.0, for what was appended, and scene's from 1.0.0 and ui's from 1.1.0 to 2.0.0, for a public struct's layout changed, `cog_animation_state`'s and `cog_ui_field`'s. glTF takes gfx's from 6.0.0 to 7.0.0, for `front_clockwise` in `cog_gfx_pipeline_desc`; what it appends to gfx's stays within it, and what it adds to core's and scene's within the versions they have moved to already. An agent's tools over a world take mcp's from 1.0.0 to 1.1.0, for what is appended; ecs's stays 1.1.0.

**`cog/json.h`:** the reader was there, `cog_json_read_double` included. The writer came after it, with [json: the writer public beside the reader, and localization and MCP reading and writing by them](https://github.com/dvoyni/cog/issues/2159):

```c
// A text of JSON being written: one value, most often an object or an array, and what is inside it, with no spaces. It
// begins zeroed, with nothing to open, and a game reads ptr and size once it has ended what it began. ptr is
// core_api->alloc's, NULL until something is written, and the game's to free with core_api->free. One thread's at a
// time.
//
// Each call below adds one value, after a comma where one is due. name is its field's in an object, and NULL in an
// array and for the outermost value. Both strings are terminated and in UTF-8. What does not fit where it is written, a
// name in an array, none in an object, an end of what is not begun, one more than COG_JSON_MAX_DEPTH inside one
// another, or a second outermost value, is left out and sets the last error.
typedef struct cog_json_writer {
    char    *ptr;        // what is written so far, terminated
    size_t   size;       // but for the terminator
    size_t   capacity;   // this and the rest are cog's
    uint64_t objects;    // a bit for each object or array that is open, the innermost lowest: 1 for an object
    uint32_t depth;      // how many they are
} cog_json_writer;

// Begins an object or an array, whose fields or items the calls after it add until it is ended.
COG_API COG_THREADSAFE void cog_json_writer_begin_object(cog_json_writer *out, const char *name);
COG_API COG_THREADSAFE void cog_json_writer_end_object(cog_json_writer *out);
COG_API COG_THREADSAFE void cog_json_writer_begin_array(cog_json_writer *out, const char *name);
COG_API COG_THREADSAFE void cog_json_writer_end_array(cog_json_writer *out);

COG_API COG_THREADSAFE void cog_json_write_null(cog_json_writer *out, const char *name);
COG_API COG_THREADSAFE void cog_json_write_bool(cog_json_writer *out, const char *name, bool value);
// In few digits, that read back as the same number: 0.1 is written 0.1. NaN and the infinities, which JSON lacks, are
// written null.
COG_API COG_THREADSAFE void cog_json_write_float(cog_json_writer *out, const char *name, float value);
COG_API COG_THREADSAFE void cog_json_write_double(cog_json_writer *out, const char *name, double value);
// Every digit. Another reader than cog's may lose the last ones of a number past 2 to the 53rd.
COG_API COG_THREADSAFE void cog_json_write_int64(cog_json_writer *out, const char *name, int64_t value);
COG_API COG_THREADSAFE void cog_json_write_uint64(cog_json_writer *out, const char *name, uint64_t value);
// Escaped as JSON asks, and null for NULL. A byte that is not UTF-8 is written as U+FFFD.
COG_API COG_THREADSAFE void cog_json_write_string(cog_json_writer *out, const char *name, const char *value);
// A value that is JSON already, copied as it is and not checked.
COG_API COG_THREADSAFE void cog_json_write_json(cog_json_writer *out, const char *name, cog_bytes json);
```

**core,** appended to `cog_core_api`. `resources_wait` came with [core: a loader called again once the resources it waits for are made or have failed](https://github.com/dvoyni/cog/issues/2161), and `string_keep` with [ecs: a component's strings, one kept until the game exits or one the entity's own](https://github.com/dvoyni/cog/issues/2169):

```c
// Called once each of the count resources waited for holds something or has failed: failed[i], valid during the call,
// tells whether the i-th failed. See resources_wait.
typedef COG_THREADSAFE void (*cog_resources_wait_fn)(void *payload, cog_resource res, const bool *failed, uint32_t count);

// Inside a loader: waits for what is inside other resources, which a get's handle does not tell. fn runs once,
// as a background job item, as the loader does, when each of ids has its own resource made, READY or still PENDING,
// or has failed; it creates, reads, waits again or fails res, which stays PENDING until it returns.
// The ids become res's dependencies, held as those a loader gets are. One that would close a cycle, res's own id or a
// sub-id of it included, fails res, logged, and fn is still called. An id whose work ends with nothing in its own
// handle, as a container's may, counts as failed. In a reload no id is loaded or held anew, so one that res's load
// did not keep counts as failed.
// Unloading res drops the wait: fn is never called, so payload holds nothing that only fn would free.
// A resource may be made a moment before its id is READY: fn reads it by its handle, as resource_object does, since
// a call that gives contents only once the id is READY, such as data_get, may still give none.
// Outside res's id's loader and its callbacks, or with a NULL fn or id, it does nothing and sets the last error.
COG_THREADSAFE void (*resources_wait)(cog_resource res, const char *const *ids, uint32_t count, cog_resources_wait_fn fn, void *payload);

// The one copy core keeps of text until the game exits: the same pointer for equal strings, from any thread. NULL gives
// NULL.
COG_THREADSAFE const char *(*string_keep)(const char *text);
```

**ecs, a component described,** in `cog/plugins/ecs.h`, with [ecs: a component's fields described by a table, its default value, and fields only for tools](https://github.com/dvoyni/cog/issues/2164). The kinds of string came with [ecs: a component's strings, one kept until the game exits or one the entity's own](https://github.com/dvoyni/cog/issues/2169), the prefab's with [ecs: prefabs loaded ahead, with those they name, and a copy of one not loaded](https://github.com/dvoyni/cog/issues/2172), the spawn time with [ecs, scene: the time a component came onto its entity, and a copy's animation starting then](https://github.com/dvoyni/cog/issues/2170) and the resource's form with [prefab file: resources and prefabs by their ids, strings, and a label's words written in place](https://github.com/dvoyni/cog/issues/2174):

```c
typedef struct cog_prefab { uint64_t id; } cog_prefab;   // a handle of core's, as any resource's; {0} none

typedef enum cog_field_kind {
    COG_FIELD_KIND_FLOAT, COG_FIELD_KIND_DOUBLE, COG_FIELD_KIND_BOOL,
    COG_FIELD_KIND_INT8, COG_FIELD_KIND_INT16, COG_FIELD_KIND_INT32, COG_FIELD_KIND_INT64,
    COG_FIELD_KIND_UINT8, COG_FIELD_KIND_UINT16, COG_FIELD_KIND_UINT32, COG_FIELD_KIND_UINT64,
    COG_FIELD_KIND_VEC2, COG_FIELD_KIND_VEC3, COG_FIELD_KIND_VEC4, COG_FIELD_KIND_QUAT, COG_FIELD_KIND_MAT4,
    COG_FIELD_KIND_RECT, COG_FIELD_KIND_INSETS, COG_FIELD_KIND_COLOR,
    COG_FIELD_KIND_ENUM, COG_FIELD_KIND_BITS,
    COG_FIELD_KIND_ENTITY, COG_FIELD_KIND_RESOURCE, COG_FIELD_KIND_STRUCT,
    COG_FIELD_KIND_SPAWN_TIME,
    COG_FIELD_KIND_STRING_REF, COG_FIELD_KIND_STRING_COPY,
    COG_FIELD_KIND_PREFAB
} cog_field_kind;

// One field of a component, or of a struct inside one: a row of its table. The macros below fill it.
typedef struct cog_field {
    const char        *name;
    uint32_t           offset;
    uint32_t           size;        // of one item
    uint32_t           count;       // 1, or how many items its array has
    uint8_t            kind;        // a cog_field_kind
    bool               is_parent;   // this entity is the parent of the one that has the component
    const char *const *names;       // an enum's, of 0, 1 and on; bits', of the lowest and on. NULL where one has none
    uint32_t           name_count;
    const struct cog_field         *fields;   // a nested struct's own table
    uint32_t                        field_count;
    const struct cog_resource_form *form;     // how a resource is written in place; NULL = by its id alone
} cog_field;

// All it points at is kept and not copied, so it lasts until the process ends.
typedef struct cog_component_desc {
    const cog_field *fields;          // what files, saves and copies know of; none for a tag
    uint32_t         field_count;
    const cog_field *inspected;       // what tools may read besides, and nothing holds
    uint32_t         inspected_count;
    const void      *default_value;   // the whole component's, kept and not copied; NULL = zeros
} cog_component_desc;

// What a resource is made from, written in a file where its id would stand. value is a struct of the game's or the
// plugin's own, which fields describes; its strings are COG_FIELD_STRING_REF, valid during make, and until the next
// call for what read gives. A field left out of a file is zero.
typedef struct cog_resource_form {
    const char      *label;   // its sub-ids', "text" for turret.prefab.json#text/0
    const cog_field *fields;
    uint32_t         field_count;
    uint32_t         size;    // of value
    void            *payload;
    COG_THREADSAFE bool (*make)(void *payload, cog_resource res, const void *value);   // creates it into res; false where value makes none
    COG_THREADSAFE bool (*read)(void *payload, uint64_t resource, void *value);        // false where it cannot: then its id is written, or null
} cog_resource_form;

// in cog_ecs_api:
bool (*component_describe)(cog_component component, const cog_component_desc *desc);   // false, the last error saying why, and nothing described
bool (*component_get_desc)(cog_component component, cog_component_desc *desc);         // false for one not described; default_value is given whole, zeros where none was
cog_component (*component_find)(const char *name);                                    // by its name; 0 for none
```

The macros each take the struct's type and its field, and give a row:

- `COG_FIELD_FLOAT`, `_DOUBLE`, `_BOOL`, `_INT8`, `_INT16`, `_INT32`, `_INT64`, `_UINT8`, `_UINT16`, `_UINT32`, `_UINT64`, `_VEC2`, `_VEC3`, `_VEC4`, `_QUAT`, `_MAT4`, `_RECT`, `_INSETS`, `_COLOR`, `_ENTITY`, `_PARENT`, `_RESOURCE`, `_PREFAB`, `_STRING_REF`, `_STRING_COPY` and `_SPAWN_TIME`, of `(type, field)`;
- `COG_FIELD_ENUM(type, field, ...)` and `COG_FIELD_BITS(type, field, ...)`, the names after the field;
- `COG_FIELD_STRUCT(type, field, item, table)`, the nested struct's type and its table;
- `COG_FIELD_RESOURCE_FORM(type, field, form)`, a pointer to its form.

Compiled as C11 and as C++11, with clang and GCC, they give the same rows in both and refuse a field of the wrong type in both. In C the check is `_Generic` over the field's address, which tells an array from a pointer, and the names a compound literal, so such a table stands at file scope. C cannot ask whether a struct has an `id`, so `COG_FIELD_RESOURCE` refuses there only the types the other macros take. In C++ the check is a template over `decltype` of the field, outside the header's `extern "C"` and with nothing of C++'s own library, and the names a `static` in a lambda that captures nothing.

**ecs, several components at once,** with [ecs: several components added to entities at once, moved in memory once](https://github.com/dvoyni/cog/issues/2162):

```c
// Adds component_count components to each entity, values[i] being count values of components[i], packed, NULL =
// zeroed, and moves its row once. One an entity has keeps its value, as with command_buffer_add.
void (*command_buffer_add_components)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                                      const cog_component *components, const void *const *values, uint32_t component_count);
```

**ecs, a prefab,** with [ecs: a prefab recorded with a command buffer of no world, closed, and asked for its entities](https://github.com/dvoyni/cog/issues/2166):

```c
COG_THREADSAFE cog_command_buffer (*prefab_get_command_buffer)(void);   // of no world: for prefab_create, or command_buffer_discard
void (*command_buffer_set_entity_name)(cog_command_buffer buffer, cog_entity entity, const char *name);   // copied; on a world's buffer nothing, silently
COG_THREADSAFE cog_prefab (*prefab_create)(cog_resource res, cog_command_buffer buffer, cog_entity root);   // takes the buffer either way, but for a world's, which it refuses; {0} where it fails, logged
COG_THREADSAFE void (*prefab_destroy)(cog_prefab prefab);   // an unmanaged one
COG_THREADSAFE cog_entity (*prefab_find)(cog_prefab prefab, cog_entity below, const char *name);   // the first in tree order, or {0}; below {0} = the whole prefab, else below left out
COG_THREADSAFE const void *(*prefab_read)(cog_prefab prefab, cog_entity entity, cog_component component);   // {0} = the root; NULL where it lacks it; valid while the prefab is there
```

**ecs, prefabs loaded,** with [ecs: prefabs loaded ahead, with those they name, and a copy of one not loaded](https://github.com/dvoyni/cog/issues/2172). `prefab_get` and `prefab_get_state` with `recursive` false came with `prefab_create`:

```c
COG_THREADSAFE cog_prefab (*prefab_get)(const char *id);   // starts loading it, as every get does
COG_THREADSAFE cog_resource_state (*prefab_get_state)(cog_prefab prefab, bool recursive);   // recursive: of all it names too, and those they name; one not loaded counts as failed
void (*prefabs_load)(const cog_prefab *prefabs, uint32_t count, bool recursive);   // not in a loader
void (*prefabs_unload)(const cog_prefab *prefabs, uint32_t count, bool recursive);   // what a load with the same flag reached
```

**ecs, copies,** with [ecs: copies of a prefab put into a world by one command](https://github.com/dvoyni/cog/issues/2167); `from`, `parts` and a prefab's buffer with [ecs: a part of a prefab copied alone, parts' ids given back, and one prefab recorded into another](https://github.com/dvoyni/cog/issues/2168):

```c
typedef struct cog_prefab_copies {
    cog_prefab           prefab;
    uint32_t             count;
    cog_entity           from;         // {0} = the whole prefab; else this entity and all below it
    const cog_component *components;   // given to each copy's root, over the prefab's own
    const void *const   *values;       // of each component, count values, packed
    uint32_t             component_count;
    cog_entity          *roots;        // filled with count ids; NULL = not wanted
    const cog_entity    *parts;        // entities of the prefab, whose ids in each copy are wanted
    uint32_t             part_count;
    cog_entity          *part_ids;     // filled with count * part_count ids, copy by copy; {0} for one not copied
} cog_prefab_copies;

// Records them; false, with no ids given, where the prefab is not loaded, which starts loading it, or failed.
bool (*command_buffer_instantiate_prefab)(cog_command_buffer buffer, const cog_prefab_copies *copies);
```

**ecs, an entity's string and a world's time,** the first with [ecs: a component's strings, one kept until the game exits or one the entity's own](https://github.com/dvoyni/cog/issues/2169), the others with [ecs, scene: the time a component came onto its entity, and a copy's animation starting then](https://github.com/dvoyni/cog/issues/2170):

```c
void (*string_set)(char **string, const char *text);   // of a component's COG_FIELD_STRING_COPY field: copies text, frees what was there; NULL for none
void   (*world_set_time)(cog_world world, double seconds);
double (*world_get_time)(cog_world world);   // 0 until set
```

scene sets it to its clock as it is made too, so that a world kept from an earlier scene does not give a new scene's entities that one's time. A component with a spawn time is described before a world's first entity with it.

**A prefab's file,** plain exports at the end of `cog/plugins/ecs.h`. The first and the last came with [prefab file: `*.prefab.json` loaded, its entities, their components' plain values and their references](https://github.com/dvoyni/cog/issues/2173), and `cog_prefab_serialize` with [prefab: `cog_prefab_serialize`, a prefab's JSON as a string](https://github.com/dvoyni/cog/issues/2177):

```c
COG_API void cog_prefab_loader_register(void);   // of *.prefab.json, after core is registered; cog_plugin_register_builtins calls it
COG_API COG_THREADSAFE char *cog_prefab_serialize(cog_prefab prefab);   // its file's JSON, freed with core_api->free; NULL, with the last error, for one not made

// How a file's components are read: one for all of them, zeroed but for res, payload and both functions.
typedef struct cog_component_reading {
    cog_resource res;       // the id being loaded: what it names becomes its dependency, and what is made in place its sub-ids
    void        *payload;
    cog_entity (*read_entity)(void *payload, cog_json *in);              // reads an entity field's value, as its file writes one; never called for a null, which is {0}
    void       (*warn)(void *payload, cog_json *in, const char *text);   // of what was skipped, a value of the wrong kind among it, in standing where it is
    uint32_t     made;      // how many resources were made in place so far; cog's
} cog_component_reading;

// Reads the object due over value, only the fields written. false, the object skipped, for a component not described or
// with inspected fields alone.
// value's strings of the entity's own are the thread arena's until the job item returns, since a command copies them.
COG_API COG_THREADSAFE bool cog_component_read_json(cog_component component, cog_json *in, void *value, cog_component_reading *reading);
```

**scene,** with [ecs, scene: the time a component came onto its entity, and a copy's animation starting then](https://github.com/dvoyni/cog/issues/2170). `spawned` is `COG_FIELD_SPAWN_TIME` and comes last, so the tracks and fades stay where shaders' code has them; the struct is 64 bytes for its 56:

```c
typedef struct cog_animation_state {
    cog_animation_track current, previous;        // previous: what current fades from
    float               fade_start, fade_length;  // seconds since spawned; fade_length 0 = a cut
    float               spawned;                  // the world's time it came onto its entity, filled by ecs
} cog_animation_state;
```

A track's `start` is the time since `spawned`, times its speed, at which its own time was 0.

**ui,** with [ui: an input holds what is typed, and ui makes its laid-out text](https://github.com/dvoyni/cog/issues/2171). `string` is `COG_FIELD_STRING_COPY`:

```c
typedef struct cog_ui_field {
    char    *string;       // what the player has typed, the entity's own, changed by ecs_api->string_set; NULL = empty
    uint32_t flags;        // and the rest as today
    uint32_t max_length;
    uint8_t  kind;
    bool   (*allow)(void *payload, uint32_t code_point);
    void    *allow_payload;
} cog_ui_field;
```

`cog_ui_name`'s `name` is a shared string, `COG_FIELD_STRING_REF`, its type as it is. scene's and ui's functions that give a component's id give it from their plugin's registration on.

**The Zig binding,** with [zig: a component described from its struct, `instantiatePrefab`, and Pop's discs from a prefab's file](https://github.com/dvoyni/cog/issues/2180): `cog.instantiatePrefab(ecs, buffer, prefab, parts)` and `cog.describeComponent(ecs, component, T, options)`, as [The binding](architecture.md#the-binding) says.

**`cog/gltf.h`,** which `cog.h` includes, a header of its own as `cog/decoder.h` is, with [gltf: a `.glb` or a `.gltf` of one mesh loaded as a prefab, by a call of its own](https://github.com/dvoyni/cog/issues/2222):

```c
// Registers the loader of glTF 2.0 models with core, for "*.gltf" and "*.glb": each a prefab, had by
// ecs_api->prefab_get, with its meshes, materials and the images inside it under sub-ids, "hero.glb#mesh/3/0",
// "hero.glb#material/2" and "hero.glb#image/3", and with its lights, a cog_light each, their intensities times the
// "light_scale" of its traits, 1/683 where they have none. cog_plugin_register_builtins_3d calls it.
// It needs core registered before it, and ecs, scene and gfx by the time a model loads. Images are read by the
// decoders the game registers. See architecture.md, Models.
COG_API void cog_gltf_loader_register(void);
```

**`cog/plugin.h`,** with [gltf: a `.glb` or a `.gltf` of one mesh loaded as a prefab, by a call of its own](https://github.com/dvoyni/cog/issues/2222):

```c
// Registers what of cog's only a 3D game needs, after cog_plugin_register_builtins, or after core's plugin: the loader
// of glTF models, cog_gltf_loader_register. No more than that call, and those later 3D work adds.
COG_API void cog_plugin_register_builtins_3d(void);
```

**core,** appended to `cog_core_api`, with [core: a loader's work done in pieces, and the progress that counts them](https://github.com/dvoyni/cog/issues/2219):

```c
// One piece of a loader's work. index is from 0 to one less than the count given. See resource_run.
typedef COG_THREADSAFE void (*cog_resource_run_fn)(void *payload, cog_resource res, uint32_t index);

// Inside a loader: splits its work. fn is called once for each index below count, in any order and at once from
// several threads, as background job items, so in single-thread mode within the background budget of each frame. It
// creates, reads, waits, runs more or fails res, as the loader may, and res stays PENDING until all have returned.
// Once res fails or is unloaded, the calls not begun are dropped. The bytes of the file the loader or a read's
// callback was given stay valid until then.
// Outside res's id's loader, its callbacks and its pieces, or with a NULL fn, it does nothing and sets the last error;
// so does a count of 0, but silently.
COG_THREADSAFE void (*resource_run)(cog_resource res, cog_resource_run_fn fn, void *payload, uint32_t count);

// Inside a loader, as resource_run: zeroed memory for what its pieces share, freed by core once all of res's work has
// ended, done, failed or unloaded, when none of it runs any more. NULL, setting the last error, anywhere else.
COG_THREADSAFE void *(*resource_alloc)(cog_resource res, size_t size);
```

`set_background_budget` keeps its form, and covers uploads too. What background work made is uploaded within it with [gfx: what background work made is uploaded within the frame's background budget](https://github.com/dvoyni/cog/issues/2220), which appends to `cog_core_api` what gfx learns it by:

```c
// Whether the calling thread runs an item of a background job, a loader's work among it, or of a job started
// inside such an item, whatever its priority.
COG_THREADSAFE bool (*job_is_in_background)(void);

// Takes seconds, spent on the main thread, or by a browser, on what background work left there, from this
// frame's background budget, and tells whether any is left. 0 only asks. The main thread's alone.
bool (*spend_background_time)(double seconds);
```

**gfx,** appended to `cog_gfx_api`, the first with [gfx: images decoded within a limit of memory, the game's to set](https://github.com/dvoyni/cog/issues/2221) and the second with [gltf: a model's images, beside the file or inside it, colour or data](https://github.com/dvoyni/cog/issues/2227):

```c
// How many bytes the pixels of images being decoded may take, for textures and sprites alike, from the decode's
// start to the upload: 128 MB until set. The rest wait their turn, in order. At least one always decodes, however
// large, so 0 is one at a time. At any time: what is decoding goes on, and the next follow it.
COG_THREADSAFE void (*set_image_decode_memory)(size_t bytes);

// COG_GFX_FORMAT_NONE for a texture not made yet, failed, or not there. An image's is known before it is decoded,
// but for a KTX2's.
COG_THREADSAFE cog_gfx_format (*texture_get_format)(cog_gfx_texture texture);
```

`*.jpeg` joins gfx's patterns of images, with [scene, gfx: a failed image draws as its slot's default, mirrored samplers, and `*.jpeg`](https://github.com/dvoyni/cog/issues/2217).

**scene.** In `cog_material_desc`, right after `blend`, with [scene: an alpha cutoff on a material, paid for by those that set one](https://github.com/dvoyni/cog/issues/2215):

```c
float           alpha_cutoff;    // 0 = none; below it a fragment is not drawn. For lit and unlit: with another shader
                                 // the desc is refused, as such a shader discards by itself. Each value is compiled
                                 // into variants of its own, so use few
```

The tint, with [scene: `cog_tint`, a colour of an entity's own on `lit` and `unlit`](https://github.com/dvoyni/cog/issues/2218). The component is described, its default white, and its id's function is appended to `cog_scene_api`:

```c
// A colour of the entity's own, which lit and unlit multiply into the base colour. Not of those below it. It darkens or
// colours, and cannot brighten. An entity without one is white.
typedef struct cog_tint { cog_color color; } cog_tint;

cog_component (*tint_component)(void);   // holds a cog_tint
```

**scene's shaders and embedded ids:**

| Name | What it is | Ticket |
|---|---|---|
| `emissive_texture` | a texture of `lit`, times the material's `emissive`, white by default | [scene: `lit` with emissive and occlusion textures and a normal scale, a texture not set costing nothing](https://github.com/dvoyni/cog/issues/2214) |
| `occlusion_texture` | a texture of `lit`, its red channel, on the ambient light alone, white by default | [scene: `lit` with emissive and occlusion textures and a normal scale, a texture not set costing nothing](https://github.com/dvoyni/cog/issues/2214) |
| `normal_scale`, `occlusion_strength` | two `f32` of `lit`'s `material`, after `roughness`, in the same 48 bytes; 0 is 1 | [scene: `lit` with emissive and occlusion textures and a normal scale, a texture not set costing nothing](https://github.com/dvoyni/cog/issues/2214) |
| `cog:wgsl/material` | the include that declares `CogLitMaterial`, `material`'s struct | [scene: `lit` with emissive and occlusion textures and a normal scale, a texture not set costing nothing](https://github.com/dvoyni/cog/issues/2214) |
| `occlusion` in `CogSurface` | an `f32` at its end, 1 where nothing darkens | [scene: `lit` with emissive and occlusion textures and a normal scale, a texture not set costing nothing](https://github.com/dvoyni/cog/issues/2214) |
| `cog_normal_from_map(normal, tangent, texel, scale)` | in `cog:wgsl/lighting`: takes a normal texture's RG, its Z worked out from them, and `normal_scale` | [scene: `lit` with emissive and occlusion textures and a normal scale, a texture not set costing nothing](https://github.com/dvoyni/cog/issues/2214) |
| `cog_tint_get(instance)` | in `cog:wgsl/scene`: the entity's tint, a `vec4f`, white where it has none | [scene: `cog_tint`, a colour of an entity's own on `lit` and `unlit`](https://github.com/dvoyni/cog/issues/2218) |
| `cog:samplers/linear_mirror`, `cog:samplers/nearest_mirror` | samplers, each direction mirrored as it repeats | [scene, gfx: a failed image draws as its slot's default, mirrored samplers, and `*.jpeg`](https://github.com/dvoyni/cog/issues/2217) |

What metals reflect changes `cog:wgsl/lighting`'s functions and no name, with [scene: metals reflect a sky, a horizon and a ground until environment light comes](https://github.com/dvoyni/cog/issues/2216).

**A model's traits,** `hero.glb.traits`, read by the loader:

```json
{
  "light_scale": 1,
  "materials": {
    "Water": {"shader": "shaders/water.wgsl", "textures": {"noise_texture": "textures/noise.png"}},
    "Ghost": {"shader": "shaders/dissolve.wgsl", "instance_component": "game.dissolve"},
    "*":     {"shader": "shaders/toon.wgsl"}
  }
}
```

`light_scale` comes with [gltf: a file's lights, as bright as in Blender, and the cameras an artist marks](https://github.com/dvoyni/cog/issues/2234), and `materials` with [gltf: a model's material on a shader of the game's own, by its traits](https://github.com/dvoyni/cog/issues/2235). As in every file's traits, a key cog does not know is warned of, a wrong value fails the id, and `game` is the game's.

**`cogtool`,** with [cogtool: the traits a folder of models lacks, written beside their images](https://github.com/dvoyni/cog/issues/2237): `cogtool write-traits [--dry-run] <folder>`.

**The Zig binding** needs nothing new: the calls come through the translated headers, and its guide says which to add, with [gltf: a `.glb` or a `.gltf` of one mesh loaded as a prefab, by a call of its own](https://github.com/dvoyni/cog/issues/2222).

**ecs, what a module derived,** appended to `cog_ecs_api`, with [ecs, scene, ui: a module tells which components it put on an entity itself](https://github.com/dvoyni/cog/issues/2270). ecs's version stays 1.1.0, to which it has moved since v0.2.0 already:

```c
// Whether its giver put component on entity itself, as ui a cog_sprite on an element, and not the game. Never called for
// an entity that lacks it. It reads the world and changes nothing.
typedef bool (*cog_component_is_derived_fn)(void *payload, cog_world world, cog_entity entity, cog_component component);

// Adds a function that component_is_derived asks, for a plugin that puts components a game sets too on entities: once,
// as the plugin is registered, and for good.
void (*derived_check_register)(cog_component_is_derived_fn fn, void *payload);
// Whether a module, and not the game, put the component on the entity: true where any function registered says so, by
// its module's last update. False where the entity is stale or lacks it.
bool (*component_is_derived)(cog_world world, cog_entity entity, cog_component component);
```

**ecs, the next sibling's mark,** with [save: a world, or some of its entities with all below them, written as JSON](https://github.com/dvoyni/cog/issues/2271). `cog_field` gains `bool is_next_sibling` right after `is_parent`, in bytes that were padding, and the macro fills it:

```c
// A cog_entity that is the next one below the same parent, by which a world's save keeps the order: one field of the
// whole process, in the inspected table of the component that has the parent, by itself, in no array and no nested struct.
#define COG_FIELD_NEXT_SIBLING(type, field)
```

**A world's save,** plain exports at the end of `cog/plugins/ecs.h`, after a prefab's file. The first with [save: a world, or some of its entities with all below them, written as JSON](https://github.com/dvoyni/cog/issues/2271):

```c
// What cog_world_write_json writes. Zeroed it is the whole world.
typedef struct cog_world_writing {
    const cog_entity *entities;       // each with all below it; NULL = the whole world
    uint32_t          entity_count;   // 0 with entities given = none, written as []
    cog_component     unsaved;        // an entity with it, and all below it, is left out, one listed too; 0 = none
} cog_world_writing;

// Writes a world's entities as one value, an array in the form of a prefab's file with any number of roots, into JSON
// being written: name as the cog_json_write_ functions take it. writing NULL = the whole world. Every described
// component with every field of its main table, but for those component_is_derived tells; a spawn time as how many
// seconds ago it was; an entity not written as null; a resource by its id, one without in place where its field has a
// form, and as null with a warning where neither can be, such as a text whose font has no id. Commands not drained are
// not in it, and what scene and ui give and link is as their last updates left it. A stale world writes nothing,
// failing the call. As any call on a world, beside no other on the same one.
COG_API void cog_world_write_json(cog_json_writer *out, const char *name, cog_world world, const cog_world_writing *writing);
```

The second with [save: a world's JSON read straight into a command buffer](https://github.com/dvoyni/cog/issues/2272):

```c
// What cog_world_read_json recorded.
typedef struct cog_world_recording {
    cog_command_buffer buffer;       // the caller's to submit or discard; {0} but where state is READY
    cog_resource_state state;        // READY: recorded. PENDING: it copies in a prefab not loaded yet, which now loads, so
                                     // the same call works later. FAILED: refused, the last error saying why and its line
    const cog_entity  *roots;        // the ids of those with no parent, in the file's order, in the thread's arena
    uint32_t           root_count;
} cog_world_recording;

// Reads the value due, what cog_world_write_json wrote or the array of a prefab's file, into a buffer taken from world,
// for the caller to submit: new entities, beside what the world holds. Refused whole, in then having the problem too,
// where it is no such array; what a changed game no longer fits is warned of with its line and skipped, as in a prefab's
// file. A resource named is loaded as by its get and stays until the game unloads it; a text written in place is made
// under a handle of its own, the game's to destroy. A spawn time is the world's time as the buffer is drained, less the
// age written. Not in a loader, which makes a prefab.
COG_API COG_THREADSAFE cog_world_recording cog_world_read_json(cog_world world, cog_json *in);
```

`cog_component_read_json` and the loader of prefabs' files pass over a spawn time with no warning, with [save: a world, or some of its entities with all below them, written as JSON](https://github.com/dvoyni/cog/issues/2271).

**For Zig** the two calls come through the translated headers with no helper, since the test finds the plain calls no more awkward than in C, and `describeComponent` takes a `next_sibling` beside its `parent`, with [save: a quick save and load in the `prefabs` example, from Zig too, and what they weigh](https://github.com/dvoyni/cog/issues/2273).

**mcp, two kinds of parameter,** with [mcp: a tool that takes a JSON object of any keys, and a list of strings](https://github.com/dvoyni/cog/issues/2278). `cog_mcp_type` gains two values at its end:

```c
typedef enum cog_mcp_type {
    COG_MCP_NUMBER, COG_MCP_STRING, COG_MCP_BOOL, COG_MCP_CHOICE, COG_MCP_LIST,
    COG_MCP_OBJECT,    // a JSON object of any keys, what is in it the tool's to check
    COG_MCP_STRINGS,   // a list of strings
} cog_mcp_type;
```

Appended to `cog_mcp_api`, whose version moves to 1.1.0. `call_get_count` counts a list of strings too:

```c
// A COG_MCP_OBJECT's JSON as the agent wrote it, for cog_json_open: {0} where the agent gave none. Valid until the call
// ends, as are the strings below.
cog_bytes (*call_get_object)(cog_mcp_call call, const char *name);
// A COG_MCP_STRINGS' string, of the call_get_count there are; NULL past the last, setting the last error.
const char *(*call_get_item_string)(cog_mcp_call call, const char *name, uint32_t index);
```

**ecs, the worlds there are,** appended to `cog_ecs_api`, whose version stays 1.1.0, with [ecs: the worlds listed, and one component written as JSON](https://github.com/dvoyni/cog/issues/2279):

```c
// Every world there is, in the order made; valid until the next ecs_api->world_create or ecs_api->world_destroy.
const cog_world *(*get_worlds)(uint32_t *count);
```

**One component written, and read in no loader,** in `cog/plugins/ecs.h` beside `cog_component_read_json`, with [ecs: the worlds listed, and one component written as JSON](https://github.com/dvoyni/cog/issues/2279). `cog_component_reading` gains a field at its end:

```c
    // Given where no id is being loaded, res then unused, and NULL in a loader: a resource written in place is made under
    // a handle of its own, core_api->new_resource_id's, told here before the reading returns and the caller's to destroy,
    // one that cannot be made is warned of and none, and one named by its id is held as by its get.
    void (*keep_made)(void *payload, cog_resource made);
```

```c
// How a component is written: one for all of them, zeroed but for what is used.
typedef struct cog_component_writing {
    void  *payload;
    void (*write_entity)(void *payload, cog_json_writer *out, const char *name, cog_entity entity);   // writes one value, an entity field's, name as the cog_json_write_ functions take it; never called for {0}, which is null
    double time;           // the world's, ecs_api->world_get_time's, which a spawn time is written as seconds before
    bool   is_inspected;   // the inspected fields, in the place of the main table's
} cog_component_writing;

// Writes a component's value as one object, by its description, into JSON being written: name as the cog_json_write_
// functions take it, value as entity_read or prefab_read gives it, any for a tag, which is {}. For one who looks, as an
// agent's tool: a resource whose field has a form is written in place even where it has an id, one with no id as its
// number, "0x0000000100000005", NaN and the infinities as "NaN", "Infinity" and "-Infinity", and nothing is warned of.
// Read over the component's default by cog_component_read_json it gives the same value, but for those numbers and spawn
// times, which that does not take. False, with nothing written, for a component not registered, not described or with
// no field in the table asked for, and, failing the call, for a writing without write_entity, for a value of NULL but a
// tag's, and where no object fits in out.
COG_API COG_THREADSAFE bool cog_component_write_json(cog_component component, cog_json_writer *out, const char *name,
                                                     const void *value, const cog_component_writing *writing);
```

**ecs's tools,** a plain export of `cog/plugins/ecs.h`, with [mcp: an agent looks at a game's worlds, entities and values](https://github.com/dvoyni/cog/issues/2280):

```c
// Registers ecs's tools for an agent, which look into the game's worlds and change them: ecs_worlds, ecs_entities,
// ecs_entity, ecs_change, ecs_create and ecs_destroy (see MCP in architecture.md). Called before cog_run, after
// cog_mcp_builtin_register, without which it ends the process with a fatal log. cog_plugin_register_builtin_mcp_tools
// calls it where ecs is registered. A game that calls neither links none of it. Requires ecs and mcp.
COG_API void cog_ecs_mcp_register(void);
```

The first three tools come with that ticket and the last three with [mcp: an agent changes, creates and destroys entities, and does so in `wickwalk`](https://github.com/dvoyni/cog/issues/2281). An argument in brackets may be left out:

| Tool | Takes | Answers |
|---|---|---|
| `ecs_worlds` | nothing | `worlds`, each `id`, `entity_count` and `components`, an object from names to counts |
| `ecs_entities` | [`world`], [`below`], [`with`], [`without`], [`values`], [`max_count`]: two strings, three lists of strings and a number | `entities`, each `id`, `parent`, `child_count`, `components`, a list of names, and where asked `values` and `inspected`; and `count` |
| `ecs_entity` | `entity`, a string | `id`, `world`, `parent`, `child_count`, `components`, `inspected`, `derived` and `undescribed` |
| `ecs_change` | `entity`, a string, and `components`, an object | as `ecs_entity` |
| `ecs_create` | [`world`], [`components`], an object, and [`prefab`], a string | as `ecs_entity`, of the new root |
| `ecs_destroy` | `entity`, a string | `count` |

**For Zig** nothing is new: a tool's object and strings, and the writer, come through the translated headers.

**Skeletal animation.** Its versions: `cog.mesh_anim` starts at 1.0.0 and stays there until v0.3.0 is out, however many tickets add to it. Scene's stays 2.0.0 and gfx's 7.0.0, which each moved to since v0.2.0. `cog/plugin.h` has no version.

**Hooks,** plain exports of `cog/plugin.h`, after `cog_plugin_run_phase`, with [core: hooks between plugins, triggered by one and subscribed to by any](https://github.com/dvoyni/cog/issues/2302):

```c
// A moment in a plugin's work at which it calls whoever subscribed to it by its name (see Hooks in architecture.md).
// {0} is none, whose trigger does nothing.
typedef struct cog_hook { uint64_t id; } cog_hook;

// payload is the subscriber's own, as it gave it. data is the triggering plugin's, a struct its header describes beside
// the hook's name, valid during the call; a subscriber may write an answer into it where that header says so.
typedef void (*cog_hook_fn)(void *payload, void *data);

// Has fn called each time the hook named name is triggered, on the thread that triggers it, after those that subscribed
// before. The plugin that triggers it may be registered later, or never, which nothing tells. Names are as apis' are,
// "cog." being cog's. Nothing unsubscribes. Called only on main()'s thread, before cog_run or cog_test_run: later it
// does nothing and sets the last error, as with a NULL name or fn. The name is copied.
COG_API void cog_hook_subscribe(const char *name, cog_hook_fn fn, void *payload);

// The hook named name, which the plugin that triggers it gets once and keeps. {0} once the loop has started where
// nobody subscribed, since nobody can any more: its owner may then leave out making what it would have given. Before
// that, called only on main()'s thread, it is never {0}; from then on any thread may call it. A NULL name gives {0} and
// sets the last error.
COG_API cog_hook cog_hook_get(const char *name);

// Calls every subscriber of hook in the order they subscribed, on this thread, and returns once all have. It takes no
// lock, and costs next to nothing where there are none.
COG_API void cog_hook_trigger(cog_hook hook, void *data);
```

The comment of `cog_plugin_register_builtins_3d` becomes, with [skeletal_anim: a skeleton made in code, and where its joints are](https://github.com/dvoyni/cog/issues/2307):

```c
// Registers what of cog's only a 3D game needs, after cog_plugin_register_builtins, or after the plugins of core, ecs
// and scene: skeletal animation, cog_mesh_anim_builtin_register, then the loader of glTF models,
// cog_gltf_loader_register. No more than those calls, and those later 3D work adds.
COG_API void cog_plugin_register_builtins_3d(void);
```

**gfx, one value for every vertex,** a field of `cog_gfx_vertex_layout` after `per_instance`, with [gfx, scene: a game's own shader draws the meshes of a model that have no joints](https://github.com/dvoyni/cog/issues/2306):

```c
    bool                per_draw;      // every vertex and instance reads the buffer's first element, of stride bytes; not with per_instance
```

`stride` 0 stays a slot not used. A layout with both flags is refused as any bad desc is.

**scene, a box of an entity's own,** in `cog/plugins/scene.h` after `cog_tint`, its assertion after `cog_tint`'s, with [scene: a box of an entity's own, `cog_local_bounds`, in place of its mesh's](https://github.com/dvoyni/cog/issues/2303):

```c
// A box in the entity's own space that takes the place of its mesh's bounds in working out cog_bounds, and so in
// culling, in the order of drawing and in picking: for an entity whose vertices its shader moves, as a flag's. An
// entity without it has its mesh's, and one with no mesh, or a mesh not ready, has no bounds either way. A change
// counts at the next scene_api->update. On an entity with a cog_skin below a skeleton, mesh_anim writes it.
typedef struct cog_local_bounds {
    cog_box box;
} cog_local_bounds;

COG_STATIC_ASSERT(sizeof(cog_local_bounds) == 24, "cog_local_bounds' layout");
```

**scene's hooks,** in `cog/plugins/scene.h` after `cog_scene_hit`, before the api's struct, with [scene: a hook in its update and one at each view's draw](https://github.com/dvoyni/cog/issues/2304):

```c
// scene's hooks, for cog_hook_subscribe, and what each gives.
// In scene_api->update, on its thread, right after the clock has moved and before anything is derived: what a
// subscriber writes there, a cog_transform or a new entity, counts in that same update. It may apply a command buffer
// of its own. data is a cog_scene_update_data.
#define COG_SCENE_UPDATE_HOOK "cog.scene.update"

// On the main thread, inside the render, once a frame for each view, a camera's or one with matrices of its own, its
// entities chosen and its first pass not begun. A subscriber reads the world and does not change it, and may give the
// entities joints' matrices. data is a cog_scene_draw_data.
#define COG_SCENE_DRAW_HOOK "cog.scene.draw"

typedef struct cog_scene_update_data {
    cog_scene scene;
} cog_scene_update_data;

// What a joint does to the vertices that follow it, as cog:wgsl/skin's cog_skin reads it: the first three rows of the
// matrix that takes a vertex from where it stands in its mesh to where the joint has it, in its entity's own space.
typedef struct cog_joint_matrix {
    cog_vec4 rows[3];
} cog_joint_matrix;

typedef struct cog_scene_draw_data {
    cog_scene         scene;
    const cog_entity *entities;       // those the view shows after culling, each once, in no particular order
    uint32_t          entity_count;
    uint32_t         *first_joints;   // for each of entities, where its joints' matrices begin, by
                                      // scene_api->joint_matrices_add: 0 = none, the mesh drawn as it is. A
                                      // subscriber writes it, and what it wrote stands for the frame's later views too
} cog_scene_draw_data;

COG_STATIC_ASSERT(sizeof(cog_joint_matrix) == 48, "cog_joint_matrix's layout");
```

**Appended to `cog_scene_api`,** in this order whichever lands first, the id with [scene: a box of an entity's own, `cog_local_bounds`, in place of its mesh's](https://github.com/dvoyni/cog/issues/2303) and the room with [scene: a hook in its update and one at each view's draw](https://github.com/dvoyni/cog/issues/2304):

```c
    // The id of one more of scene's components, as the others' above:
    cog_component (*local_bounds_component)(void);   // holds a cog_local_bounds

    // Called by a subscriber of COG_SCENE_DRAW_HOOK alone, while it is called: room for count joints' matrices more in
    // this frame's, which it writes before it returns, from any threads, and in *first where they begin, never 0, for
    // cog_scene_draw_data's first_joints. Several entities may have the same. Valid until its next call or the
    // subscriber's return. They go to the GPU once, however many views show the entity. Anywhere else, or for a count
    // of 0, it gives NULL, with 0 in *first, and sets the last error.
    cog_joint_matrix *(*joint_matrices_add)(cog_scene scene, uint32_t count, uint32_t *first);
```

**`cog:wgsl/skin`,** an include of scene's, with [scene: a mesh bent by joints' matrices, in `lit`, in `unlit` and in a game's own shader](https://github.com/dvoyni/cog/issues/2305). The scene shader contract in `scene.h` gains it, and binding 7 its third use:

```wgsl
// Joints' matrices, those of every entity in the frame, in the binding that cog:wgsl/sprite and cog:wgsl/text give
// theirs: a shader includes one of the three at most. A cog_joint_matrix each, its rows this one's columns.
@group(0) @binding(7) var<storage, read> joint_matrices: array<mat3x4f>;

// Where the vertex's joints have it, by the shares weights gives them, whatever they add up to: from the mesh's space
// to the entity's own. The matrix that moves nothing for an entity with no joints' matrices, and for weights that are
// all 0.
//   let world = cog_world(in.instance) * cog_skin(in.instance, in.joints, in.weights);
fn cog_skin(instance: u32, joints: vec4u, weights: vec4f) -> mat4x4f
```

`scene_api->animation_create`'s comment loses its word of a skeletal format, which there is none of. The contract's line, beside those of `sprites` and `texts`:

```c
//   @group(0) @binding(7) var<storage> joint_matrices: array<mat3x4f>; // the joints' matrices of the frame's
//                                                                 // skinned meshes, declared by
//                                                                 // #include cog:wgsl/skin, for its cog_skin
```

And with [gfx, scene: a game's own shader draws the meshes of a model that have no joints](https://github.com/dvoyni/cog/issues/2306), where the contract says what a shader reads: a mesh without locations 5 and 6 gives a shader that reads them zeros, and any other location a mesh lacks is logged and the mesh not drawn.

**`cog/plugins/mesh_anim.h`,** whole, in the order it stands, included by `cog.h` after `scene.h`. The table after it says which ticket adds what:

```c
#include "../core.h"
#include "../math.h"
#include "ecs.h"
#include "scene.h"

// A resource each. On an entity each is a component too, a bare handle: cog_skeleton makes the entity a character, and
// cog_skin, on a skinned mesh's entity, ties the mesh to the nearest skeleton at or above it in the tree.
typedef struct cog_skeleton { uint64_t id; } cog_skeleton;
typedef struct cog_skin     { uint64_t id; } cog_skin;
typedef struct cog_motion   { uint64_t id; } cog_motion;   // a resource alone, in the CPU's memory

// A skeleton: joints, in any order, each hanging from its parent.
typedef struct cog_joint {
    const char   *name;     // not empty, and no other joint's of the skeleton
    const char   *parent;   // a joint's name; NULL = none, the joint standing in the character's own space
    cog_transform rest;     // where it stands while nothing plays, in its parent's space
} cog_joint;

typedef struct cog_skeleton_desc {
    const cog_joint *joints;        // copied, their names too
    uint32_t         joint_count;   // at least 1
} cog_skeleton_desc;

// A skin: what a mesh's joints, its shader location 5, count into.
typedef struct cog_skin_joint {
    const char *name;           // a joint of the skeleton's
    cog_mat4    inverse_bind;   // from the mesh's space, as its vertices are, to the joint's, as the two were bound
    cog_box     reach;          // the box, in the joint's space, of every vertex that gives it a weight above 0, so
                                // of each vertex under inverse_bind; all zeros = no vertex follows it
} cog_skin_joint;

typedef struct cog_skin_desc {
    cog_skeleton          skeleton;      // the one it was made for
    const cog_skin_joint *joints;        // in the order the mesh's joints count them; copied
    uint32_t              joint_count;   // at least 1
} cog_skin_desc;

// A motion: keys for some joints of a skeleton. It runs from the first key of all its tracks to the last, and one whose
// keys are all at one time is a pose, 0 seconds long.
typedef enum cog_motion_track_kind {
    COG_MOTION_TRACK_TURN, COG_MOTION_TRACK_MOVE, COG_MOTION_TRACK_SCALE
} cog_motion_track_kind;

typedef struct cog_motion_track {
    const char           *joint;        // of the skeleton's; one track of each kind for a joint
    cog_motion_track_kind kind;
    bool                  is_stepped;   // each key holds until the next, in place of going over to it
    uint32_t              key_count;    // at least 1
    const float          *times;        // seconds, each later than the one before
    const float          *values;       // for each key x, y, z, w of a rotation for a turn, x, y, z for the others, in the
                                        // place of the joint's own rest values, in its parent's space
} cog_motion_track;

typedef struct cog_motion_desc {
    cog_skeleton            skeleton;      // the one it was made for
    const cog_motion_track *tracks;        // copied, their keys too
    uint32_t                track_count;   // 0 = the rest pose, 0 seconds long
} cog_motion_desc;

// What a motion does once it has played to its end.
typedef enum cog_motion_end {
    COG_MOTION_HOLD,        // keeps the last pose: a death, a lid held open
    COG_MOTION_LOOP,        // starts over
    COG_MOTION_GIVE_BACK    // fades out so that it ends with the motion, over the time it faded in, and what plays below
                            // it shows again: a shot, a hit
} cog_motion_end;

#define COG_MOTION_MAX_PLAYING 8   // on one character, those on their way out among them
#define COG_MOTION_MAX_MIXED   4   // in one mix

// One motion a character plays. Its times are seconds since cog_motion_state's spawned.
typedef struct cog_motion_playing {
    cog_motion     motion;        // {0} = a free place
    const char    *body_part;     // the name of the joint it plays on with all below; NULL = the whole body
    cog_motion_end end;
    uint32_t       mix;           // those of one mix have one number, from 1; 0 = it plays alone
    float          weight;        // its share in its mix, beside the others' of that number
    float          speed;         // the same for all of a mix
    float          start;         // the time since spawned, times speed, at which its own time, or its mix's, was 0
    float          fade_start;    // since when its fade runs, in, or out once it leaves
    float          fade_length;   // 0 = a cut
    float          leaving;       // 0 while it is to stay; else what it weighed as it was told to leave, from which it
                                  // falls to 0, or more where a later fade took it over, so that it goes on from
                                  // what it weighed then
} cog_motion_playing;

// What a character plays, on the entity with its cog_skeleton: written by the calls below, or given in a creation, an
// addition or a prefab, which then plays from when the entity appears. By default each motion has a weight and a speed
// of 1 and zeros elsewhere, so a file names a motion, and an end.
typedef struct cog_motion_state {
    cog_motion_playing motions[COG_MOTION_MAX_PLAYING];   // in no particular order, but a mix's in its own
    float              spawned;   // as cog_animation_state's: COG_FIELD_SPAWN_TIME
} cog_motion_state;

// The space a joint's place or a turn is given in.
typedef enum cog_joint_space {
    COG_JOINT_SPACE_PARENT,      // of the joint above it, or the character's for one with none
    COG_JOINT_SPACE_CHARACTER,   // the character's entity's own
    COG_JOINT_SPACE_WORLD
} cog_joint_space;

typedef enum cog_joint_turn_way {
    COG_JOINT_TURN_REPLACE,   // the rotation in place of what plays: a head that looks at someone
    COG_JOINT_TURN_ADD        // the rotation after what plays, about the space's axes: a spine that pitches with the aim
} cog_joint_turn_way;

#define COG_JOINT_MAX_TURNS 8   // on one character

typedef struct cog_joint_turn {
    const char        *joint;      // NULL = a free place
    cog_quat           rotation;
    cog_joint_space    space;
    cog_joint_turn_way way;
    float              weight;     // 0 to 1, how far from what plays to the turned
} cog_joint_turn;

// The joints of a character the game turns, on the entity with its cog_skeleton, written by
// mesh_anim_api->joint_turn.
typedef struct cog_joint_turns {
    cog_joint_turn turns[COG_JOINT_MAX_TURNS];   // in no particular order
} cog_joint_turns;

// Has its entity follow a joint: mesh_anim writes the entity's cog_transform, which it needs, in each
// scene_api->update, so the game does not. The entity is a child of the character, or stands below the entity of a
// joint above its own, by a cog_joint_bind too. What it holds is its child, with a transform of its own. One that names
// no joint of the character's stands at the character's place, with one warning.
typedef struct cog_joint_bind {
    const char *joint;   // its name, as a COG_FIELD_STRING_REF: a literal, or core_api->string_keep's
} cog_joint_bind;

typedef struct cog_mesh_anim_api {
    // mesh_anim's components' ids, there from cog_mesh_anim_builtin_register on, which registers and describes
    // them:
    cog_component (*skeleton_component)(void);       // holds a bare cog_skeleton
    cog_component (*skin_component)(void);           // holds a bare cog_skin
    cog_component (*motion_state_component)(void);   // holds a cog_motion_state
    cog_component (*joint_turns_component)(void);    // holds a cog_joint_turns
    cog_component (*joint_bind_component)(void);     // holds a cog_joint_bind

    // Skeletons. A desc with no joint, a joint with no name, two of one name, a parent that is no joint of it or a ring
    // of parents gives 0 and sets the last error, which names them. READY at once.
    COG_THREADSAFE cog_skeleton (*skeleton_create)(cog_resource res, const cog_skeleton_desc *desc);
    COG_THREADSAFE cog_skeleton (*skeleton_get)(const char *id);   // "hero.glb#skeleton/0"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*skeleton_destroy)(cog_skeleton skeleton);

    // Skins, each PENDING until its skeleton is READY. A joint the skeleton has not fails it, naming the joint.
    COG_THREADSAFE cog_skin (*skin_create)(cog_resource res, const cog_skin_desc *desc);
    COG_THREADSAFE cog_skin (*skin_get)(const char *id);   // "hero.glb#skin/0"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*skin_destroy)(cog_skin skin);

    // Motions, each PENDING until its skeleton is READY. A joint the skeleton has not fails it, naming the joint; two
    // tracks of one kind for one joint, no key, times that do not rise or a number that is not finite give 0 and set
    // the last error.
    COG_THREADSAFE cog_motion (*motion_create)(cog_resource res, const cog_motion_desc *desc);
    COG_THREADSAFE cog_motion (*motion_get)(const char *id);   // "hero.glb#motion/Walk"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*motion_destroy)(cog_motion motion);

    // What a character plays. Each call takes the character's scene, whose clock it plays by, and writes its
    // cog_motion_state at once, adding it where the entity has none, which moves the entity's row as a drain does, so a
    // walk's pointers into its chunks are not valid after. body_part is a joint's name, for it and all below it, or
    // NULL for the whole body; each has motions, fades and a speed of its own, and where two overlap the deeper joint's
    // shows. The name is kept, as by core_api->string_keep. Each gives false, and sets the last error, for an entity
    // with no skeleton and for a joint the skeleton has not, and false alone for scene 0 or an entity not alive in its
    // world. While the skeleton still loads its joints are not known: a call goes by the name as given, and one the
    // skeleton turns out not to have shows nothing.

    // Plays motion from its start, what played on that body part leaving meanwhile, both over fade_seconds of the
    // scene's clock: 0 is a cut, and so is the whole body's from nothing. A part's comes in over what plays below it. A
    // motion still loading is left out until it is READY, then joins at the time it would have reached. Past
    // COG_MOTION_MAX_PLAYING it takes the place of the oldest on its way out, the one that began to leave first, and
    // never of one that is to stay: with none on its way out it logs a warning that names the character and gives
    // false, nothing changed.
    bool (*motion_play)(cog_scene scene, cog_entity character, const char *body_part, cog_motion motion, cog_motion_end end, float fade_seconds);
    // Plays count motions as one, 1 to COG_MOTION_MAX_MIXED, looping and in step: they go through their cycles
    // together, in a length between theirs by their weights, one of no length counting for nothing in it. weights are
    // shares of their sum, one for each: none below 0, and not all 0. More motions, or such weights, give false and set
    // the last error. Past COG_MOTION_MAX_PLAYING it makes room as motion_play does, for all its motions or for none.
    bool (*motion_play_mix)(cog_scene scene, cog_entity character, const char *body_part, const cog_motion *motions, const float *weights, uint32_t count, float fade_seconds);
    // Gives the mix that plays there other weights, one for each of its count motions, where it is in its cycle, so it
    // may be called at each update. False, with the last error, where no mix of count plays there.
    bool (*motion_set_weights)(cog_scene scene, cog_entity character, const char *body_part, const float *weights, uint32_t count);
    // The speed of what plays there now, 1 as it is played, from where it stands: 0 holds it, and below 0 it goes back,
    // one held at its end from there. False, with the last error, where nothing plays there.
    bool (*motion_set_speed)(cog_scene scene, cog_entity character, const char *body_part, float speed);
    // What plays there leaves over fade_seconds, for what plays below it, or for the whole body its rest pose. True
    // where nothing played.
    bool (*motion_stop)(cog_scene scene, cog_entity character, const char *body_part, float fade_seconds);
    // Seconds into the motion that plays there, looped, or held at its ends, and a mix's first motion's. 0 where
    // nothing plays there, and until the motion is READY.
    float (*motion_get_time)(cog_scene scene, cog_entity character, const char *body_part);

    // The character's joints, by their names. Both give false and set the last error for an entity with no skeleton and
    // for a joint the skeleton has not, and false alone for scene 0, for an entity not alive in its world and while the
    // skeleton still loads.

    // Where a joint is as the scene's clock stands, all that plays and every turn in it, in view or not, on headless
    // too: in the world by the character's place now, as scene_api->entity_world_transform gives it. As a transform, as
    // an entity there would have; a skewed place, by uneven scales above it, gives the nearest. The first ask works out
    // the character's whole pose, which is kept, and may write it, so no two threads ask of one character at once.
    // false leaves *transform the one that moves nothing.
    bool (*joint_get_transform)(cog_scene scene, cog_entity character, const char *joint, cog_joint_space space, cog_transform *transform);
    // Turns a joint after all that plays, from the root down, the joints below following, until it is turned again:
    // another call for that joint takes this one's place. weight is from 0 to 1, clamped, and at 0 the joint is let go,
    // exactly as what plays has it. It writes cog_joint_turns at once, as the calls above their component. A joint past
    // COG_JOINT_MAX_TURNS gives false and sets the last error.
    bool (*joint_turn)(cog_scene scene, cog_entity character, const char *joint, cog_quat rotation, cog_joint_space space, cog_joint_turn_way way, float weight);
} cog_mesh_anim_api;

#define COG_MESH_ANIM_API         "cog.mesh_anim"
#define COG_MESH_ANIM_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_mesh_anim_api *cog_mesh_anim_api_get(void);   // the registered mesh_anim at this header's version, or NULL

// Registers skeletal animation's plugin, which cog_plugin_register_builtins_3d does before the loader of models: cog's,
// under COG_MESH_ANIM_API, in the place of whatever is there. Requires core, platform, ecs and scene. It registers
// its components with ecs and subscribes to scene's two hooks, so ecs's plugin comes before it, and a game's own components
// after: without ecs, or with a component of one of their names, it ends the process with a fatal log.
COG_API void cog_mesh_anim_builtin_register(void);

static inline const cog_mesh_anim_api *cog_mesh_anim_api_get(void) {
    return (const cog_mesh_anim_api *)cog_api_get(COG_MESH_ANIM_API, COG_MESH_ANIM_API_VERSION);
}
```

| Added by | What |
|---|---|
| [skeletal_anim: a skeleton made in code, and where its joints are](https://github.com/dvoyni/cog/issues/2307) | `cog_skeleton`, `cog_joint`, `cog_skeleton_desc`, `cog_joint_space`; `skeleton_component`, `skeleton_create`, `skeleton_get`, `skeleton_destroy`, `joint_get_transform`; the api's name, version, getter and `cog_mesh_anim_builtin_register` |
| [skeletal_anim: a motion made in code and played](https://github.com/dvoyni/cog/issues/2308) | `cog_motion`, `cog_motion_track_kind`, `cog_motion_track`, `cog_motion_desc`, `cog_motion_end` with `COG_MOTION_HOLD` and `COG_MOTION_LOOP`, `COG_MOTION_MAX_PLAYING`, `cog_motion_playing` with `motion`, `end`, `speed` and `start`, `cog_motion_state`; `motion_state_component`, `motion_create`, `motion_get`, `motion_destroy`, `motion_play`, `motion_set_speed`, `motion_stop`, `motion_get_time`, whose `body_part` is `NULL` alone and `fade_seconds` 0 alone, any other giving false with the last error, until the next tickets |
| [skeletal_anim: motions faded from one to the next, and one that gives the body back](https://github.com/dvoyni/cog/issues/2309) | `COG_MOTION_GIVE_BACK`; `fade_start`, `fade_length` and `leaving` in `cog_motion_playing`; any `fade_seconds` |
| [skeletal_anim: motions mixed by weights that keep step](https://github.com/dvoyni/cog/issues/2310) | `COG_MOTION_MAX_MIXED`; `mix` and `weight` in `cog_motion_playing`; `motion_play_mix`, `motion_set_weights` |
| [skeletal_anim: a motion on a part of the body](https://github.com/dvoyni/cog/issues/2311) | `body_part` in `cog_motion_playing`; any `body_part` |
| [skeletal_anim: a joint turned by the game](https://github.com/dvoyni/cog/issues/2312) | `cog_joint_turn_way`, `COG_JOINT_MAX_TURNS`, `cog_joint_turn`, `cog_joint_turns`; `joint_turns_component`, `joint_turn` |
| [skeletal_anim: a thing hung on a joint, by `cog_joint_bind`](https://github.com/dvoyni/cog/issues/2313) | `cog_joint_bind`; `joint_bind_component` |
| [skeletal_anim: a skinned mesh drawn in its character's pose](https://github.com/dvoyni/cog/issues/2314) | `cog_skin`, `cog_skin_joint`, `cog_skin_desc`; `skin_component`, `skin_create`, `skin_get`, `skin_destroy` |

Each ticket puts its part where it stands above, in a struct's middle too, since 1.0.0 is not out.

**A model's sub-ids,** beside those of glTF: `hero.glb#skeleton/0` and `hero.glb#skin/0`, by number, with [gltf: a file's skeletons and skins, its character standing in its rest pose](https://github.com/dvoyni/cog/issues/2318), and `hero.glb#motion/Walk`, by the clip's name, or `hero.glb#motion/7`, by its number in the file, with [gltf: a file's clips as motions, had by their names](https://github.com/dvoyni/cog/issues/2320).

**A model's trait,** beside `light_scale` and `materials`, with [gltf: a file loaded for its motions alone, by its traits](https://github.com/dvoyni/cog/issues/2321): `motions_only`, `true` or `false`, `false` where it is left out.

**The metrics,** none of which stands, with [skeletal_anim: a crowd posed across the workers, and what the profiler tells of it](https://github.com/dvoyni/cog/issues/2317):

| Metric | Unit | What it is |
|---|---|---|
| `cog.mesh_anim.characters` | count | characters posed in the frame |
| `cog.mesh_anim.joints` | count | their joints |
| `cog.mesh_anim.pose` | seconds | the time it took |

**For Zig** nothing is new.

**Terrain, and what it brought.** Its versions: `cog.terrain` starts at 1.0.0 and stays there until v0.3.0 is out, however many tickets add to it. Scene's stays 2.0.0 and gfx's 7.0.0, which each moved to since v0.2.0. `cog/decoder.h` has no version.

Each part below stands in its header in the order it has here, whichever ticket lands first: one that lands before another leaves no gap for it, and the later one puts its part where it stands below. That holds for what is appended to `cog_gfx_api` and `cog_scene_api` too, whose functions below follow those there today.

**gfx,** after `cog_wgsl_entry` and before `cog_wgsl_reflection`:

```c
// What a uniform's field holds.
typedef enum cog_wgsl_scalar {
    COG_WGSL_NO_SCALAR,   // a matrix, a struct, or an array of either or of arrays: not to be set by its name
    COG_WGSL_SCALAR_F32, COG_WGSL_SCALAR_I32, COG_WGSL_SCALAR_U32
} cog_wgsl_scalar;

// A field of a uniform's struct, one that came by an #include too; or a uniform that is no struct, as one field of its
// own name, at 0. A struct within a struct is one field, NO_SCALAR. Where cog cannot work out how a uniform lies, as
// where an array's count is more than integers and consts under + - * /, each of its fields is NO_SCALAR, all else but
// its slot and name 0.
typedef struct cog_wgsl_field {
    uint32_t        group, binding;   // its uniform's
    const char     *name;
    cog_wgsl_scalar scalar;
    uint32_t        components;     // 1, or 2 to 4 for a vector; 0 = NO_SCALAR
    uint32_t        offset;         // from the uniform's start, in bytes
    uint32_t        count;          // an array's; 0 = no array
    uint32_t        stride;         // bytes from one item of an array to the next; 0 = no array
    uint32_t        uniform_size;   // the whole uniform's, in bytes
} cog_wgsl_field;

// A name that a shader's source, or anything it includes, tests in an #if, or gives a default to by a #const.
typedef struct cog_wgsl_flag {
    const char *name;
    bool        has_value;   // a #const's: given as "NAME=VALUE"
} cog_wgsl_flag;
```

At the end of `cog_wgsl_reflection`, after `arena`:

```c
    const cog_wgsl_field *fields;   // every uniform's, in the order declared
    uint32_t              field_count;
    const cog_wgsl_flag  *flags;    // each once, in the order first met
    uint32_t              flag_count;
```

At the end of `cog_gfx_api`:

```c
    // A 2D array made of image files, a layer for each in their order: 1 to 256, one giving an array of one layer. As
    // texture_create_image in all else: the files are copied, desc's linear and no_mips hold for all of them, and it is
    // PENDING, of size {0, 0}, until every layer is in, updates held meanwhile. All are of one size, one format and one
    // number of mips, and nothing is resized or converted: PNG, JPEG and WebP mix, and a KTX2 goes only with its like.
    // One that differs, or does not decode, fails the whole, logged with res's id and the image's number, from 0: "its
    // image 3 is 512x512, not 1024x1024 as image 0". An empty file, no files or more than 256 return 0 and set the last
    // error.
    COG_THREADSAFE cog_gfx_texture (*texture_create_image_array)(cog_resource res, const cog_bytes *files,
        uint32_t file_count, const cog_gfx_image_desc *desc);
    // A cube made of six image files, faces +X, -X, +Y, -Y, +Z, -Z, each square. As texture_create_image_array in all
    // else, a face named by its number.
    COG_THREADSAFE cog_gfx_texture (*texture_create_cubemap)(cog_resource res, const cog_bytes faces[6],
        const cog_gfx_image_desc *desc);
    // A texture's array layers, 6 for a cube, or a 3D one's depth; 0 for 0, for a stale one and until an image has decoded.
    COG_THREADSAFE uint32_t (*texture_get_layers)(cog_gfx_texture texture);
    // Another shader of shader's source and includes, with defines beside those it was created with, one of the same
    // name taking the place of the old. Only a shader whose reflection has flags keeps its source: of any other, and of
    // one not ready, it returns 0 and sets the last error. defines are shader_create's. It outlives shader.
    COG_THREADSAFE cog_gfx_shader (*shader_create_variant)(cog_resource res, cog_gfx_shader shader,
        const char *const *defines, uint32_t define_count);
```

| Added by | What |
|---|---|
| [gfx: one texture array made from several image files](https://github.com/dvoyni/cog/issues/2350) | `texture_create_image_array`, `texture_get_layers` |
| [gfx: a cubemap made from six image files](https://github.com/dvoyni/cog/issues/2351) | `texture_create_cubemap` |
| [gfx: a shader's reflection gives the fields of its uniform structs](https://github.com/dvoyni/cog/issues/2352) | `cog_wgsl_scalar`, `cog_wgsl_field`; `fields` and `field_count` |
| [gfx: which flags a shader's source tests, and its source kept for variants](https://github.com/dvoyni/cog/issues/2353) | `cog_wgsl_flag`; `flags` and `flag_count`; `shader_create_variant` |

**Scene's `cog_material_desc`,** its `alpha_cutoff` with [scene: variants for every shader, in place of lit's and unlit's own table](https://github.com/dvoyni/cog/issues/2354), and two fields at its end with [scene: a material's features, from code](https://github.com/dvoyni/cog/issues/2355):

```c
    float           alpha_cutoff;    // 0 = none; below it a fragment is not drawn. For a shader that tests
                                     // HAS_ALPHA_CUTOFF, as lit and unlit do; with another it does nothing, which is
                                     // warned of once. Each value is compiled into variants of its own, so use few
```
```c
    const char *const *features;     // flags the shader tests, "HIDE_REPEATS", or with a value for its #const,
    uint32_t        feature_count;   // "RAIN=0.5"; copied. Fixed once the material is made. One the shader
                                     // never tests is warned of once. Each set is compiled apart, so use few values
```

and two more with [scene: a material's file, its shader, features, vars and state](https://github.com/dvoyni/cog/issues/2357), so that what a file gives stands below what code sets while it loads:

```c
// A value of a shader's, by its name there, as scene_api->material_set_var takes it.
typedef struct cog_material_var {
    const char  *name;
    const float *values;
    uint32_t     count;   // of values
} cog_material_var;
```
```c
    const cog_material_var *vars;    // what the shader's vars start at, copied, as scene_api->material_set_var sets them,
    uint32_t        var_count;       // before anything set by it or by material_set_binding, while the id loads too
```

and four more with [scene: textures and samplers in a material's file](https://github.com/dvoyni/cog/issues/2358), for the same reason:

```c
// A texture and a sampler of a shader's, each by its name there, as scene_api->material_set_binding takes them.
typedef struct cog_material_texture { const char *name; cog_gfx_texture texture; } cog_material_texture;
typedef struct cog_material_sampler { const char *name; cog_gfx_sampler sampler; } cog_material_sampler;
```
```c
    const cog_material_texture *textures;   // what its textures and its samplers start at, copied, as
    uint32_t        texture_count;          // scene_api->material_set_binding sets them, before anything set by a call,
    const cog_material_sampler *samplers;   // as the vars are. None may be 0
    uint32_t        sampler_count;
```

The comment before the desc, on variants, says with the first of them what a flag is, by the table in [Materials](architecture.md#scene), in place of what it says of `unlit` and `lit` alone.

`cog_local_bounds`' comment becomes, with [scene: an entity drawn several times in a view, each with a number of its own](https://github.com/dvoyni/cog/issues/2362) and, for morph targets, [mesh_anim: a mesh's box grows with its weights](https://github.com/dvoyni/cog/issues/2407):

```c
// A box in the entity's own space that takes the place of its mesh's bounds in working out cog_bounds, and so in
// culling, in the order of drawing and in picking: for an entity whose vertices its shader moves, as a flag's. An
// entity without it has its mesh's, and one with a mesh not ready has none. One with no mesh has its bounds by it, and
// is among a view's entities, so that a subscriber of COG_SCENE_DRAW_HOOK can have it drawn; picking leaves it out. A
// change counts at the next scene_api->update. On an entity with a cog_skin below a skeleton, and on one whose mesh has
// morph targets, mesh_anim writes it, and on one with a cog_terrain terrain does.
```

**Scene's measure of detail,** before `cog_scene_pass`, with [scene: detail, how large a thing stands on the screen, and one control for it](https://github.com/dvoyni/cog/issues/2361):

```c
// How large a thing stands on the screen in a view, by which what gets simpler with distance chooses its form.
typedef struct cog_scene_detail {
    cog_vec3 position;          // the view's place in the world
    float    pixels;            // that a metre covers, one metre from there, or anywhere where is_orthographic, times
                                // the detail of scene_api->set_detail_settings
    bool     is_orthographic;   // it is the same at any distance
} cog_scene_detail;

// How many pixels a metre covers at place, in the world, in detail's view: detail's pixels over its
// distance, or as they are where it is orthographic. Very large at the view's own place.
static inline float cog_scene_detail_get_pixels(const cog_scene_detail *detail, cog_vec3 place);
```

At the end of `cog_scene_pass`:

```c
    cog_scene_detail detail;   // pixels 0 = its own: its camera's, or by its matrices and its targets' size. A shadow's
                               // view gives that of the camera it serves, by scene_api->camera_get_detail
```

At the end of `cog_scene_draw_data`:

```c
    cog_mat4         view, projection;   // the view's
    cog_scene_detail detail;             // its measure
```

At the end of `cog_scene_api`:

```c
    // The measure of detail of camera's view, as it stands now, in a target of size pixels: its viewport's height
    // counts. For the detail of a cog_scene_pass with matrices of its own. All zero for an entity without a camera,
    // which sets the last error, and, silently, where its viewport there has no size.
    cog_scene_detail (*camera_get_detail)(cog_scene scene, cog_entity camera, cog_size size);
```

**An entity drawn several times,** after `cog_scene_draw_data`, with [scene: an entity drawn several times in a view, each with a number of its own](https://github.com/dvoyni/cog/issues/2362), and its last four fields with [scene: textures, buffers and flags that a plugin gives an entity as it is drawn](https://github.com/dvoyni/cog/issues/2363):

```c
// How an entity is drawn in one view, given by a subscriber of COG_SCENE_DRAW_HOOK. All that is pointed at is copied
// as it is given.
typedef struct cog_scene_drawing {
    uint32_t             entity;     // its place in cog_scene_draw_data's entities
    cog_mesh             mesh;       // 0 = its cog_mesh
    uint32_t             count;      // how many times, all in one draw; 0 = not in this view
    const cog_gfx_bind  *bindings;   // group 3, array index = @binding; the subscriber keeps what they name until the
                                     // frame has been drawn
    uint32_t             binding_count;   // at most 8; 0 = none
    const char *const   *flags;      // choose its shader's variant, beside the mesh's and the material's: "HAS_HOLES"
    uint32_t             flag_count;
} cog_scene_drawing;
```

At the end of `cog_scene_api`:

```c
    // Called by a subscriber of COG_SCENE_DRAW_HOOK alone, on the thread it is called on, while it is called: has an
    // entity drawn as drawing says in this view alone, and gives room for drawing's count numbers, one for each
    // drawing, which the subscriber writes before its next call here or its return, and the shader reads by
    // cog:wgsl/scene's cog_number_get. A second for the same entity takes the place of the first. Not for an entity
    // given joints' matrices in this view, nor one that shows a sprite or a text. With bindings, a shader that declares
    // nothing in group 3 draws nothing, which is warned of once, naming the entity and the shader. NULL for a count of
    // 0; and anywhere else, or for a drawing that is wrong, NULL too, setting the last error.
    uint32_t *(*drawing_add)(cog_scene scene, const cog_scene_drawing *drawing);
```

**A material's vars,** at the end of `cog_scene_api`, with [scene: a material's vars, set from code by their names in the shader](https://github.com/dvoyni/cog/issues/2356):

```c
    // Sets one value that material's shader reads, by its name there: a uniform of group 1, or a field of a uniform
    // struct there, "roughness" and not "material.roughness". values: count floats, copied, turned into whole numbers
    // where the field is i32 or u32; an array is filled number by number, whatever its step, from its first, and what
    // is beyond count stays. The rest of the struct stays too. What was never set is the default of cog's shader, or of
    // a CogLitMaterial in a game's own, and else 0. Every entity with the material has it from the next frame drawn.
    // Held while the material or its shader loads; then, or at once, a name the shader does not have or two structs
    // have, a matrix, one in a uniform bound to a buffer, and a count that is more than it holds are each logged, and
    // change nothing.
    COG_THREADSAFE void (*material_set_var)(cog_material material, const char *name, const float *values, uint32_t count);
```

and, with [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375):

```c
    // material's binding of group 1 named name, as material_set_binding, material_set_var or its file set it, its data
    // valid until the next change of the material. False, with *bind zeroed, where none is set, or not yet, as the
    // material or its shader loads, silently, and for 0 or a stale material.
    bool (*material_get_binding)(cog_material material, const char *name, cog_gfx_bind *bind);
```

So `cog_scene_api` ends, after `joint_matrices_add`, with `set_detail_settings` and `get_detail_settings`, which are below, with [settings](https://github.com/dvoyni/cog/issues/2527), `camera_get_detail`, `drawing_add`, `material_set_var` and `material_get_binding`, in this order.

**A material's file,** a plain export of `cog/plugins/scene.h`, after `cog_scene_builtin_register`, with [scene: a material's file, its shader, features, vars and state](https://github.com/dvoyni/cog/issues/2357), its textures and samplers with [scene: textures and samplers in a material's file](https://github.com/dvoyni/cog/issues/2358):

```c
// Registers the loader of materials' files with core, for "*.material.json": each a material, had by
// scene_api->material_get, with what is its own under sub-ids, "gold.material.json#base_color_texture". Its keys, all of
// which may be left out: "shader", "features", "textures", "samplers", "vars", "blend", "cull", "depth_compare",
// "depth_write", "alpha_cutoff" and "instance_component". See architecture.md, Scene, Materials.
// cog_plugin_register_builtins_3d calls it, and cog_plugin_register_builtins does not. It needs core registered before
// it, and scene, gfx and ecs by the time a material loads. A material is PENDING until its shader has compiled, and so
// until there is a device.
COG_API void cog_material_loader_register(void);
```

The comment of `cog_plugin_register_builtins_3d` becomes, with the first of them:

```c
// Registers what of cog's only a 3D game needs, after cog_plugin_register_builtins, or after the plugins of core, ecs
// and scene: skeletal animation, cog_mesh_anim_builtin_register, then the loader of materials' files,
// cog_material_loader_register, then that of glTF models, cog_gltf_loader_register. No more than those calls, and
// those later 3D work adds. A game with terrain calls cog_terrain_builtin_register too.
COG_API void cog_plugin_register_builtins_3d(void);
```

**In WGSL,** what `cog:wgsl/scene` gains:

```wgsl
struct CogScene {
    // ... after light_count:
    detail: vec4f,   // the view's place, and in w its pixels a metre, times the game's detail: below 0 where it is
                     // orthographic, and the same at any distance
}

// How many pixels a metre covers at place, in the world, as cog_scene_detail_get_pixels.
fn cog_detail_pixels(place: vec3f) -> f32

// The number a plugin gave this drawing of the entity, by scene_api->drawing_add.
fn cog_number_get(instance: u32) -> u32
```

The first with [scene: detail, how large a thing stands on the screen, and one control for it](https://github.com/dvoyni/cog/issues/2361), the second with [scene: an entity drawn several times in a view, each with a number of its own](https://github.com/dvoyni/cog/issues/2362), which reads it where `cog_skin` reads where its joints' matrices begin, in the second half of `indices`. `cog_lighting` keeps its signature when it skips lights out of range, [scene: a light that does not reach a point costs nothing there](https://github.com/dvoyni/cog/issues/2360).

**A model's traits,** with [gltf: a material's keys in a model's traits, or the name of a material's file](https://github.com/dvoyni/cog/issues/2359): under `materials`, for each name, the keys of a material's file, or a string, the id of one.

**The decoders,** in `cog/decoder.h`, after `cog_decoder_release_image`, with [decoder: a PNG unpacked on the web without the browser's image decoder](https://github.com/dvoyni/cog/issues/2364):

```c
// Reads an 8-bit PNG, RGB or RGBA, to its exact bytes on every system, for numbers kept in a picture, such as a splat
// map's weights: a browser's decoder, and so cog_decoder_read_image on the web, may have multiplied its first three
// channels by the fourth. Needs no decoder registered. RGBA8, one mip, its data in the game's memory; a fourth channel
// the file lacks reads 0. The answers, and what is valid until when and released, are cog_decoder_read_image's: on the
// web it is WORKING until the browser has unpacked the file. NOT_MINE for what is no PNG. BROKEN, with why, for a
// palette, a grey, a 16-bit or an interlaced one, and for one that is damaged.
COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_read_exact_png(cog_bytes file, cog_decoded_image *image);
```

**`cog/plugins/terrain.h`,** which `cog.h` includes after `cog/plugins/mesh_anim.h`, as it stands once all have landed; `api.md` has its section, terrain, after mesh_anim's:

```c
#include "../plugin.h"
#include "../math.h"
#include "../core.h"
#include "gfx.h"
#include "ecs.h"

// Large land: square terrains of heights, side by side with no seam, simpler with distance, with holes and painted
// grounds. All terrains of a scene are of one number of squares and one grid step, and none is turned or scaled, by its
// own transform or by one above it: cog assumes it, and warns once of a terrain that is not so, naming what differs, and
// draws it as it comes. See architecture.md, Terrain.

// A terrain: its heights, its holes and its splat maps, a resource which any number of entities may show, and the
// component by which an entity shows it, beside its cog_transform, whose place is the terrain's corner of least x and
// z. Its look is the entity's cog_material: scene_api->update gives one without it the terrain's own, or
// "cog:materials/terrain". Described, so prefabs, saves and an agent's tools hold its id, never its heights.
typedef struct cog_terrain { uint64_t id; } cog_terrain;

// The height, in metres, that stands for a hole, and for where there is no terrain.
#define COG_TERRAIN_HOLE (-1.0e30f)

// All that is pointed at is copied.
typedef struct cog_terrain_desc {
    uint32_t         squares;         // a side: a power of two, patch_squares to 4096
    float            grid_step;       // metres from one height to the next; above 0
    float            lowest;          // metres above the entity that 0 stands for, and 65535; for good
    float            highest;         // above lowest
    const uint16_t  *heights;         // (squares + 1)^2, rows towards +Z, each towards +X, the first at the entity
    bool             holes;           // 65535 is a hole, taking out every square that touches it; else a height
    uint32_t         patch_squares;   // 16, 32 or 64; 0 = 16. Larger ones are fewer to choose and more triangles
    uint32_t         splat_points;    // a side of each splat map: 2^n + 1, squares + 1 at most
    const uint8_t   *splat_maps[2];   // splat_points^2 of 4 bytes, a weight for each of 4 grounds, rows as heights';
                                      // the second may be NULL, and the first where there are none: the set's ground 0
    const uint32_t  *grounds;         // the number in the material's set of each channel, the first map's then the
                                      // second's; NULL = 0, 1, 2 and so on
    uint32_t         ground_count;    // how many channels count, 4 at most for each splat map; 0 = all
    cog_gfx_texture  color_picture;   // the whole land from above, for far away, its outermost pixels on the terrain's
                                      // edges; 0 = none. The game's to keep and destroy
} cog_terrain_desc;

// A place on the ground. All zero where there is no terrain, a hole, or one still loading.
typedef struct cog_terrain_point {
    cog_entity terrain;    // the entity that shows it
    cog_vec3   position;   // in the world, on the triangle that is drawn from close by
    cog_vec3   normal;     // unit, smooth: mixed from the four heights' around, as the light has it
    uint32_t   ground;     // the number in the material's set of the ground there is most of
} cog_terrain_point;

typedef struct cog_terrain_hit {
    cog_terrain_point point;
    float             distance;   // along the ray
} cog_terrain_hit;

// A rectangle of a world's grid points, counted in grid steps from the world's origin.
typedef struct cog_terrain_area {
    int32_t  x, z;           // its least corner
    uint32_t width, depth;   // points along x and along z
} cog_terrain_area;

typedef struct cog_terrain_api {
    cog_component (*component)(void);   // holds a cog_terrain

    // A size that is no 2^n squares, or fewer than a patch's, returns 0 and sets the last error, naming those that fit,
    // as every other value the desc does not allow does.
    COG_THREADSAFE cog_terrain (*create)(cog_resource res, const cog_terrain_desc *desc);
    COG_THREADSAFE cog_terrain (*get)(const char *id);   // "levels/hills.terrain.json"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*destroy)(cog_terrain terrain);

    // What is asked and changed is a world's land, whichever terrains it is made of, as their entities stand at the
    // call, before any scene_api->update, shown or not and on any layers. It is the true ground, never the simpler one
    // that is drawn far away, and needs no GPU. A terrain still loading is not there yet.

    // The ground under each of count places, or over it: a place's y is not read. points: count of them. From any
    // threads at once, while none makes another call on the world, writes it or changes a terrain.
    void (*get_points)(cog_world world, const cog_vec3 *places, cog_terrain_point *points, uint32_t count);
    // The nearest place where ray meets the ground, from above alone and through holes; false, with *hit zeroed, for
    // none. scene_api->raycast leaves terrains out: for the nearest of both, cast both and compare the distances. From
    // threads as get_points.
    bool (*raycast)(cog_world world, cog_ray ray, cog_terrain_hit *hit);

    // Heights in metres, in the world, of area's points, width * depth of them, rows towards +Z, each towards +X. A
    // read gives COG_TERRAIN_HOLE for a hole and where there is no terrain. A write changes every terrain under area,
    // the row that two share in both, and is seen in the same frame; a read after it gives what it wrote. A height
    // outside a terrain's lowest to highest is cut to them, and COG_TERRAIN_HOLE opens a hole, which a height closes, in
    // a terrain made with holes: in another the point stays, which is warned of once. Where there is no terrain a write
    // does nothing. A write to a terrain that loads again is held until it has. The changes live as long as the
    // terrain does: a save holds none, and core_api->resource_reload brings its file's back. Best kept to about
    // 256 x 256 points a frame.
    void (*read_heights)(cog_world world, cog_terrain_area area, float *heights);
    void (*write_heights)(cog_world world, cog_terrain_area area, const float *heights);
    // How much of ground, a number in the material's set, there is at area's points, 0 to 255, laid out as heights. A
    // write shares out what is left among the point's other grounds, in proportion, and where there are none ground has
    // the point whole, whatever is written. Where a splat map has fewer points than there are heights only those on its
    // points count, and a read between them mixes. A terrain that does not have ground reads 0, as where there is none,
    // and is not painted, which is warned of once: list it in grounds from the start. All else is as for heights.
    void (*read_ground)(cog_world world, cog_terrain_area area, uint32_t ground, uint8_t *weights);
    void (*write_ground)(cog_world world, cog_terrain_area area, uint32_t ground, const uint8_t *weights);
} cog_terrain_api;

#define COG_TERRAIN_API         "cog.terrain"
#define COG_TERRAIN_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_terrain_api *cog_terrain_api_get(void);   // the registered terrain at this header's version, or NULL

// Registers terrain's plugin, which neither cog_plugin_register_builtins nor cog_plugin_register_builtins_3d does:
// cog's, under COG_TERRAIN_API, in the place of whatever is there, with the loader of "*.terrain.json". Requires core,
// platform, gfx, ecs and scene, and for a file that names a material, cog_material_loader_register. It registers its
// component with ecs and its loader with core, and subscribes to scene's two hooks, so their plugins come before it,
// and a game's own components after: without them, or with a component of its name, it ends the process with a fatal
// log.
COG_API void cog_terrain_builtin_register(void);

static inline const cog_terrain_api *cog_terrain_api_get(void) {
    return (const cog_terrain_api *)cog_api_get(COG_TERRAIN_API, COG_TERRAIN_API_VERSION);
}
```

| Added by | What |
|---|---|
| [terrain: a terrain made in code, and the ground asked for at any point](https://github.com/dvoyni/cog/issues/2365) | `cog_terrain`, `cog_terrain_desc` with `squares`, `grid_step`, `lowest`, `highest` and `heights`, `cog_terrain_point` with `terrain`, `position` and `normal`; `component`, `create`, `destroy`, `get_points`; the api's name, version, getter and `cog_terrain_builtin_register` |
| [terrain: a terrain's file, and its heights from .r16](https://github.com/dvoyni/cog/issues/2366) | `get` |
| [terrain: simpler with distance, with no crack and no popping](https://github.com/dvoyni/cog/issues/2369) | `patch_squares`; a patch is 16 squares until then |
| [terrain: holes](https://github.com/dvoyni/cog/issues/2371) | `holes` |
| [terrain: a ray against the ground](https://github.com/dvoyni/cog/issues/2373) | `cog_terrain_hit`; `raycast` |
| [terrain: heights and holes changed while the game runs](https://github.com/dvoyni/cog/issues/2374) | `COG_TERRAIN_HOLE`, `cog_terrain_area`; `read_heights`, `write_heights` |
| [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375) | `splat_points`, `splat_maps`, whose second is refused until the next ticket, `grounds`, `ground_count`; `ground` in `cog_terrain_point` |
| [terrain: 8 grounds, and one colour picture for far away](https://github.com/dvoyni/cog/issues/2376) | the second of `splat_maps`; `color_picture` |
| [terrain: grounds repainted while the game runs](https://github.com/dvoyni/cog/issues/2380) | `read_ground`, `write_ground` |

Each ticket puts its part where it stands above, in a struct's middle too, since 1.0.0 is not out.

**A terrain's file,** its keys as [A terrain](architecture.md#a-terrain) has them:

| Keys | With |
|---|---|
| `grid_step`, `lowest`, `highest`, `heights` | [terrain: a terrain's file, and its heights from .r16](https://github.com/dvoyni/cog/issues/2366) |
| `patch_squares` | [terrain: simpler with distance, with no crack and no popping](https://github.com/dvoyni/cog/issues/2369) |
| `holes` | [terrain: holes](https://github.com/dvoyni/cog/issues/2371) |
| `splat_maps`, `grounds`, `material` | [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375) |
| `color_picture` | [terrain: 8 grounds, and one colour picture for far away](https://github.com/dvoyni/cog/issues/2376) |

**A landscape's file,** `*.landscape.json`, which `cogtool cut-landscape` alone reads: those keys, `squares`, `folder` and any number of `splat_maps`, a `null` among `grounds` being a channel that holds none, as [For artists](architecture.md#for-artists) has them. `squares`, `folder` and the heights with [cogtool: a landscape's heights cut into terrains](https://github.com/dvoyni/cog/issues/2381), `splat_maps`, `grounds` and `color_picture` with [cogtool: a landscape's splat maps and colour picture cut too](https://github.com/dvoyni/cog/issues/2382).

**terrain's ids:** `cog:shaders/terrain`, `cog:wgsl/terrain` and `cog:materials/terrain`, that shader with nothing set, with [terrain: drawn in patches, all of them in full detail](https://github.com/dvoyni/cog/issues/2367), and `cog:wgsl/ground` with [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375). They are embedded as terrain's functions first run (api.md, Resources). The grid that every patch is drawn from is a mesh of cog's own beside them, for each size of patch, `cog:meshes/terrain_patch_16`.

**In WGSL,** what `cog:wgsl/terrain` declares for a shader, which includes `cog:wgsl/scene`:

```wgsl
// Where the vertex stands in the world: its patch's, by the drawing's number, slid towards the next level, at its
// height. corner is the shared grid's vertex, at location 0. The vertex stage's.
fn cog_terrain_place(instance: u32, corner: vec2f) -> vec3f

// The land's smooth normal at a place in the world, unit. The fragment stage's, in uniform control flow, since it takes
// derivatives.
fn cog_terrain_normal(instance: u32, world_position: vec3f) -> vec3f

// Discards the fragment where world_position lies in a hole; nothing without HAS_HOLES. The fragment stage's, called
// after anything taking derivatives.
fn cog_terrain_cut_holes(instance: u32, world_position: vec3f)

const COG_SPLAT_GROUNDS = 4u;   // 8u with HAS_TWO_SPLAT_MAPS

// The grounds at a point: their numbers in the material's set, and how much of each there is, adding up to 1.
struct CogSplat {
    grounds: array<u32, COG_SPLAT_GROUNDS>,
    weights: array<f32, COG_SPLAT_GROUNDS>,
}
fn cog_terrain_splat(instance: u32, world_position: vec3f) -> CogSplat

// The colour picture there, linear, and in a how much of the grounds' place it takes, 0 near by and without one.
fn cog_terrain_picture(instance: u32, world_position: vec3f) -> vec4f
```

and what `cog:wgsl/ground` does, which includes `cog:wgsl/terrain`:

```wgsl
struct CogGroundMaterial {
    repeat_every: array<vec4f, 64>,   // metres of land for each ground, four to a vector; 0 = 4
    height_blend: f32,                // how sharply grounds meet by their heights, 0 = by the splat maps alone; 12
    triplanar_sharpness: f32,         // the power by which TRIPLANAR weighs each side; 4
    out_of_fog: f32,                  // how much of a camera's fog the land is spared, 0 to 1; 0
}
@group(1) @binding(0) var<uniform> ground_material: CogGroundMaterial;   // a material's vars, each by its field's name
@group(1) @binding(1) var material_sampler: sampler;

// How the grounds are laid at a point: from above or from which side, how far each is turned, and its derivatives.
struct CogGroundPlace { ... }   // its fields are cog's
fn cog_ground_place(world_position: vec3f, normal: vec3f) -> CogGroundPlace   // the fragment stage's

fn cog_ground_blend(map: texture_2d_array<f32>, splat: CogSplat, at: CogGroundPlace) -> vec4f
fn cog_ground_blend_normals(map: texture_2d_array<f32>, splat: CogSplat, at: CogGroundPlace) -> vec3f   // in the world, unit
// The splat with each weight times 2 to the power of its ground's height, map's red, times height_blend, made to add up
// to 1 again.
fn cog_ground_weigh(map: texture_2d_array<f32>, splat: CogSplat, at: CogGroundPlace) -> CogSplat
```

| Added by | What |
|---|---|
| [terrain: drawn in patches, all of them in full detail](https://github.com/dvoyni/cog/issues/2367) | `cog_terrain_place` |
| [terrain: smooth light, by normals worked out from the heights](https://github.com/dvoyni/cog/issues/2368) | `cog_terrain_normal` |
| [terrain: holes](https://github.com/dvoyni/cog/issues/2371) | `cog_terrain_cut_holes` |
| [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375) | `COG_SPLAT_GROUNDS`, `CogSplat`, `cog_terrain_splat`; `cog:wgsl/ground` with `repeat_every`, a uniform by itself until [terrain: how sharply grounds meet, and from which sides they are laid, as vars of the material](https://github.com/dvoyni/cog/issues/2532), `material_sampler`, `CogGroundPlace`, `cog_ground_place`, laid from above alone, `cog_ground_blend` and `cog_ground_blend_normals`; the feature `OCCLUSION` |
| [terrain: 8 grounds, and one colour picture for far away](https://github.com/dvoyni/cog/issues/2376) | `cog_terrain_picture`; 8 grounds |
| [terrain: grounds blended by height, and their repeats hidden](https://github.com/dvoyni/cog/issues/2377) | `cog_ground_weigh`; the feature `HIDE_REPEATS` |
| [terrain: how sharply grounds meet, and from which sides they are laid, as vars of the material](https://github.com/dvoyni/cog/issues/2532) | `CogGroundMaterial` with `height_blend` and `triplanar_sharpness` |
| [terrain: land in fog](https://github.com/dvoyni/cog/issues/2542) | `out_of_fog` in it |
| [terrain: rock on steep slopes not stretched](https://github.com/dvoyni/cog/issues/2378) | `cog_ground_place` from the side; the feature `TRIPLANAR` |

**What terrain gives scene for its own shader,** the bindings of group 3, which are cog's own and no shader but `cog:wgsl/terrain` reads by their numbers. All are declared outside every `#if`, and one a terrain has not is a texture of one texel:

| `@binding` | What |
|---|---|
| 0 | a uniform: the terrain's range, step, sizes and the numbers of its grounds. Its place is its entity's, read by `cog_world`, so that two entities may show one terrain |
| 1 | the heights, `RG8`, the high byte in red |
| 2 | the normals |
| 3 | the holes' mask, a texel a square |
| 4 | the splat maps, a texture array |
| 5 | the colour picture |
| 6 | a sampler, linear and clamped |

The flags it gives are `HAS_HOLES`, `HAS_TWO_SPLAT_MAPS` and `HAS_COLOR_PICTURE`. The number of a drawing is a patch: `x | z << 12 | level << 24`, x and z counted in patches of its level from the terrain's corner. `cog:shaders/terrain`'s own bindings of group 1 are, from 2, `base_color_texture`, `normal_texture`, `metallic_roughness_texture` and `height_texture`, in this order, each a `texture_2d_array<f32>`.

**The metrics,** none of which stands, with [terrain: patches out of view left out, and what the profiler tells of it](https://github.com/dvoyni/cog/issues/2370): `cog.terrain.patches`, a count, the patches drawn in the frame; `cog.terrain.draw`, seconds, choosing and culling them; `cog.terrain.update`, seconds, following changes: normals, simpler levels, bounds and holes.

**For Zig** nothing is new.

**Morph targets.** Its versions: `cog.mesh_anim` starts at 1.0.0 and stays there until v0.3.0 is out, as for skeletal animation. Scene's stays 2.0.0 and gfx's 7.0.0, which each moved to since v0.2.0; gfx gains nothing. Each part below stands in its header in the order it has here, whichever ticket lands first.

**A mesh's flag and another module's data on it,** in `cog/plugins/scene.h` after `cog_mesh_layout` and the example below it, with [scene: a mesh that tells its shader a flag and carries another module's data](https://github.com/dvoyni/cog/issues/2400):

```c
// What another module puts on a mesh it makes: a flag for its shader, and data of its own. scene knows the meaning of
// neither. Two modules tell their data apart by release.
typedef struct cog_mesh_extra {
    const char *flag;   // the mesh counts as having it as its shader's variant is chosen, as the flags of its attributes:
                        // "HAS_" and a name in capitals; copied; NULL = none
    void       *data;   // the module's own
    void      (*release)(void *data);   // called with data once, on the main thread, when the mesh no longer has it: it
                        // was destroyed, unloaded, made again by a reload, refused, or lost with its device, whose
                        // reload then brings the mesh, and its data, anew; or the game quits. NULL = nothing to let go of
} cog_mesh_extra;
```

**Appended to `cog_scene_api`,** after `material_get_binding`, in this order, the first two with [scene: a mesh that tells its shader a flag and carries another module's data](https://github.com/dvoyni/cog/issues/2400) and the third with [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402):

```c
    // As mesh_create, for a module that gives the mesh a flag and data of its own, extra, copied; NULL = none, and then
    // it is mesh_create. mesh_update refuses such a mesh, saying to make a new one. extra's release is called however
    // this ends, for a mesh refused too, once a frame ends, with no update running, and never inside the call.
    COG_THREADSAFE cog_mesh (*mesh_create_with_extra)(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_mesh_extra *extra);
    // What the mesh was made with, valid until the frame ends, or on another thread than the main one while the mesh is
    // known to live. NULL, silently, for a mesh made without, for one not READY and for 0; for a stale one NULL too,
    // setting the last error.
    COG_THREADSAFE const cog_mesh_extra *(*mesh_get_extra)(cog_mesh mesh);

    // Called by a subscriber of COG_SCENE_DRAW_HOOK alone, on the thread it is called on, while it is called: room for
    // count vertices, moved, in this frame's buffer, for cog_scene_draw_data's first_vertices, which gives where they
    // begin, counted in cog_moved_vertex. Nothing is in them until a subscriber of COG_SCENE_MOVE_VERTICES_HOOK writes
    // them, all of them. 0, silently, where the frame has no more room: the entity is then to be drawn in its mesh's
    // own shape. Anywhere else, or for a count of 0, it gives 0 too, and sets the last error.
    uint32_t (*moved_vertices_add)(cog_scene scene, uint32_t count);
```

`mesh_update`'s comment gains `refused for a mesh made with an extra (mesh_create_with_extra)`, with [scene: a mesh that tells its shader a flag and carries another module's data](https://github.com/dvoyni/cog/issues/2400), and `drawing_add`'s, with [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402), that it is not for an entity given moved vertices in this view either.

**Moved vertices, and the hook that writes them,** in `cog/plugins/scene.h`, with [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402). The hook's name stands after `COG_SCENE_DRAW_HOOK`, `cog_moved_vertex` after `cog_joint_matrix`, and the last struct after `cog_scene_draw_data`, which gains `first_vertices` right after `first_joints`:

```c
// On the main thread, inside the render, for each view after COG_SCENE_DRAW_HOOK, where its subscribers asked for moved
// vertices, and before the view's first pass: a subscriber writes them, by a dispatch into the buffer given, or by
// gfx_api->buffer_update. No other subscriber asks for more until the frame's next view, so the buffer is the one this
// view draws from. It is called too where nobody asked in this view but its buffer is a new one, by is_new. data is a
// cog_scene_move_vertices_data.
#define COG_SCENE_MOVE_VERTICES_HOOK "cog.scene.move_vertices"

// A vertex moved, as cog:wgsl/morph's cog_morph reads it: in its mesh's own space, before any joint bends it.
typedef struct cog_moved_vertex {
    cog_vec3 position;
    uint32_t normal;   // of length 1, packed as cog:wgsl/packed_normal's cog_pack_normal packs it; 0x80008000 = none, the
                       // mesh's own staying
} cog_moved_vertex;

typedef struct cog_scene_draw_data {
    cog_scene         scene;
    const cog_entity *entities;       // those the view shows after culling, each once, in no particular order
    uint32_t          entity_count;
    uint32_t         *first_joints;   // for each of entities, where its joints' matrices begin, by
                                      // scene_api->joint_matrices_add: 0 = none, the mesh drawn as it is. A
                                      // subscriber writes it, and what it wrote stands for the frame's later views too
    uint32_t         *first_vertices;    // the same for where its moved vertices begin, by
                                         // scene_api->moved_vertices_add: 0 = none, the mesh drawn in its own shape. For
                                         // an entity whose mesh has the flag HAS_MORPH_TARGETS, one for each vertex of
                                         // it, in the mesh's order
    cog_mat4         view, projection;   // the view's
    cog_scene_detail detail;             // its measure
} cog_scene_draw_data;

typedef struct cog_scene_move_vertices_data {
    cog_scene      scene;
    cog_gfx_buffer buffer;   // where they go, a cog_moved_vertex each, bound whole
    bool           is_new;   // it is not the buffer of the frame's views before, which outgrew theirs: what was written
                             // for those is to be written again, into this one, at the same places
} cog_scene_move_vertices_data;

COG_STATIC_ASSERT(sizeof(cog_moved_vertex) == 16, "cog_moved_vertex's layout");
```

**`cog:wgsl/moved`,** an include of scene's, with [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402), which `cog:wgsl/skin` and `cog:wgsl/morph` include and no shader needs to by itself. It takes the place of `joint_matrices` in `cog:wgsl/skin`:

```wgsl
#include cog:wgsl/scene

// What moves the vertices of the frame's meshes, in the binding that cog:wgsl/sprite and cog:wgsl/text give theirs:
// joints' matrices, three of these each, a cog_joint_matrix's rows, and moved vertices, one each, a cog_moved_vertex.
// They are whole numbers since a packed normal read as a float may be changed; what is a float is had by bitcast. The
// first three are nobody's. Where the view shows no entity given any there are four, never read.
@group(0) @binding(7) var<storage> moved: array<vec4u>;

// Where what moves the draw's instance begins, 0 for none: x its joints' matrices, counted in matrices, y its moved
// vertices, counted in vertices.
fn cog_moved_get_first(instance: u32) -> vec2u {
    if arrayLength(&moved) <= 4u { return vec2u(0u); }
    // After the indices of the view's instances, in their order, a number each.
    let number = indices[arrayLength(&indices) / 2u + instance];
    if (number & 0x80000000u) == 0u { return vec2u(number, 0u); }
    return moved[number & 0x7fffffffu].xy;
}
```

`cog_skin` keeps its signature and what it gives. It takes `cog_moved_get_first(instance).x` for where its matrices begin, and matrix `i` is `moved[3 * i]` to `moved[3 * i + 2]`, each `bitcast<vec4f>`.

**`cog:wgsl/packed_normal`,** an include with no binding, since a compute shader that writes moved vertices includes it too, with [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402):

```wgsl
// A normal in 4 bytes, by its place on an octahedron, two numbers of 16 bits, within 0.01 degrees.
const cog_no_normal = 0x80008000u;   // which no normal packs to

// normal: of any length but 0.
fn cog_pack_normal(normal: vec3f) -> u32 {
    let n = normal / (abs(normal.x) + abs(normal.y) + abs(normal.z));
    let folded = (1.0 - abs(n.yx)) * select(vec2f(-1.0), vec2f(1.0), n.xy >= vec2f(0.0));
    return pack2x16snorm(select(folded, n.xy, n.z >= 0.0));
}

// Of length 1. Not for cog_no_normal.
fn cog_unpack_normal(bits: u32) -> vec3f {
    let p = unpack2x16snorm(bits);
    let z = 1.0 - abs(p.x) - abs(p.y);
    let fold = max(-z, 0.0);
    return normalize(vec3f(p + select(vec2f(fold), vec2f(-fold), p >= vec2f(0.0)), z));
}
```

**`cog:wgsl/morph`,** an include of scene's, with [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402):

```wgsl
#include cog:wgsl/moved
#include cog:wgsl/packed_normal

// A vertex's shape in its mesh's own space, as its attributes give it. A shader that needs less gives zeros for the rest.
struct CogShape {
    position: vec3f,
    normal: vec3f,
    tangent: vec4f,   // w its sign
}

// The vertex as the instance's morph targets have it, before cog_skin bends it: its position and its normal moved, the
// tangent made square to that normal, its sign kept. shape itself for a mesh with no targets, for an entity whose
// weights are all 0, and for a normal of a mesh that has none. instance and vertex are @builtin(instance_index) and
// @builtin(vertex_index), read by the entry point itself, as D3D12 needs. It tests HAS_MORPH_TARGETS itself.
//   let shape = cog_morph(in.instance, in.vertex, CogShape(in.position, in.normal, in.tangent));
fn cog_morph(instance: u32, vertex: u32, shape: CogShape) -> CogShape
```

`HAS_MORPH_TARGETS` is the flag of a mesh that `morph_mesh_create` made with targets. The scene shader contract in `scene.h` says of binding 7, in place of its lines for `joint_matrices`:

```c
//   @group(0) @binding(7) var<storage> moved: array<vec4u>;       // the joints' matrices and the moved vertices of
//                                                                 // the frame's meshes, declared by
//                                                                 // #include cog:wgsl/skin, for its cog_skin, and
//                                                                 // by #include cog:wgsl/morph, for its cog_morph
```

**`cog/plugins/mesh_anim.h`.** The table after the parts says which ticket adds what. `cog_skeleton_desc`'s `joint_count` may be 0:

```c
    uint32_t         joint_count;   // 0 = none: a character whose motions move morph targets alone
```

`skeleton_create`'s comment says so too, and no longer that a desc with no joint is refused.

The tracks of a motion:

```c
typedef enum cog_motion_track_kind {
    COG_MOTION_TRACK_TURN, COG_MOTION_TRACK_MOVE, COG_MOTION_TRACK_SCALE,   // a joint
    COG_MOTION_TRACK_MORPH                                                  // a morph target's weight
} cog_motion_track_kind;

typedef struct cog_motion_track {
    const char           *joint;        // of the skeleton's; one track of each kind for a joint; NULL for a target
    cog_motion_track_kind kind;
    bool                  is_stepped;   // each key holds until the next, in place of going over to it
    uint32_t              key_count;    // at least 1
    const float          *times;        // seconds, each later than the one before
    const float          *values;       // for each key x, y, z, w of a rotation for a turn, x, y, z for a move or a scale, in
                                        // the place of the joint's own rest values, in its parent's space, and for a
                                        // target one number, its weight, kept as given
    const char           *target;       // for COG_MOTION_TRACK_MORPH, the morph target's name, on every mesh of the
                                        // character that has it; one track for a target; else NULL
} cog_motion_track;
```

What plays, beside `COG_MOTION_MAX_MIXED`, and in `cog_motion_playing`:

```c
// Given where a body part's name is: the character's morph targets, over all that plays elsewhere on it. Of a motion
// played here only the targets show, never its joints. No joint is found by this name.
#define COG_BODY_PART_MORPHS "cog:morphs"

    const char    *body_part;     // the name of the joint it plays on with all below; NULL = the whole body;
                                  // COG_BODY_PART_MORPHS = its morph targets alone
```

The comments of the calls that take a `body_part` say so too. `motion_create`'s refuses two tracks for one target, a track of a target with no `target`, and one of a joint with no `joint`; a motion with no track of a joint fits any skeleton, and one with some that has no joint in common with the character's is an error as before.

A mesh's targets and an entity's weights, after `cog_joint_bind`:

```c
// A morph target of a mesh made by mesh_anim_api->morph_mesh_create: how far it moves each vertex at a weight of 1.
typedef struct cog_morph_target {
    const char *name;        // NULL = it goes by its number among the mesh's, "target/0"
    cog_bytes   positions;   // a cog_vec3 for each vertex, how far it is moved; empty = none is
    cog_bytes   normals;     // the same for its normal, a change and not the moved normal itself; empty = none
    float       weight;      // what it shows where nothing says otherwise
} cog_morph_target;

#define COG_MORPH_MAX_TARGETS 256   // on one mesh
#define COG_MORPH_MAX_WEIGHTS 64    // on one entity

typedef struct cog_morph_weight {
    const char *target;   // its name, as a COG_FIELD_STRING_REF: a literal, or core_api->string_keep's; NULL = a free
                          // place
    float       weight;   // kept as given, below 0 and above 1 too
} cog_morph_weight;

// The weights the game gives morph targets by their names, on a character's entity, on a mesh's or on any between,
// written by mesh_anim_api->morph_set_weight and morph_clear_weight, or by the game itself. For each of its targets a
// mesh takes the first given for that name on its own entity or going up from it, as far as the nearest entity with a
// cog_skeleton, or the top of the tree where there is none.
typedef struct cog_morph_weights {
    cog_morph_weight weights[COG_MORPH_MAX_WEIGHTS];   // in no particular order
} cog_morph_weights;
```

In `cog_mesh_anim_api`, the id after `joint_bind_component`, the rest at its end, after `joint_turn`:

```c
    cog_component (*morph_weights_component)(void);   // holds a cog_morph_weights

    // Morph targets.

    // A mesh with target_count targets, an ordinary cog_mesh, scene's, drawn and destroyed as any other, but that
    // scene_api->mesh_update refuses it. layout, vertices and indices are scene_api->mesh_create's; all that is pointed
    // at is copied. Each target keeps only the vertices it moves, a position's change to 16 bits of the largest in the
    // mesh and a normal's to 8. No target gives a plain mesh. Refused, with 0 and the last error, which names the
    // target: positions or normals that are not one for each vertex, normals for a mesh without, two targets of one
    // name, more than COG_MORPH_MAX_TARGETS, a number that is not finite, more than 4194240 vertices, and targets that
    // take over 128 MiB together.
    COG_THREADSAFE cog_mesh (*morph_mesh_create)(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_morph_target *targets, uint32_t target_count);

    // Weights. Each gives false alone for scene 0 and for an entity not alive in its world. The first two write
    // cog_morph_weights at once, adding it where the entity has none, as the calls that play motions do their component.

    // Gives target, by its name, weight, on entity and for the meshes below it (cog_morph_weights), over whatever
    // motion moves it, until it is given another or let go. At 0 the target is off. A name no mesh has is kept: once the
    // meshes are ready and drawn, one warning names it and the entity. The name is kept, as by core_api->string_keep.
    // False, with the last error, for a weight that is not finite, for no name, and for one name more than
    // COG_MORPH_MAX_WEIGHTS.
    bool (*morph_set_weight)(cog_scene scene, cog_entity entity, const char *target, float weight);
    // Lets go of what entity itself was given for target, or for all with NULL: a weight above it, a motion, or the mesh's
    // default shows again. True where there was none.
    bool (*morph_clear_weight)(cog_scene scene, cog_entity entity, const char *target);
    // What target shows at entity as the scene's clock stands, whoever set it, in view or not: the game's nearest
    // weight, else what the character's motions give, else the default of the first mesh, in tree order, that takes its
    // weights from entity or through it. False, with 0 in *weight, where none of the three gives it.
    bool (*morph_get_weight)(cog_scene scene, cog_entity entity, const char *target, float *weight);
    // The names of the targets of the meshes that take their weights from entity or through it, each once, in the
    // meshes' tree order and each mesh's own: up to capacity of them into names, valid until the game exits. Gives how
    // many there are, so a capacity of 0, with NULL, asks. A mesh still loading has none. 0 for scene 0 and for an entity
    // not alive in its world.
    uint32_t (*morph_get_targets)(cog_scene scene, cog_entity entity, const char **names, uint32_t capacity);
```

| Added by | What |
|---|---|
| [mesh_anim: a mesh with targets made in code](https://github.com/dvoyni/cog/issues/2401) | `cog_morph_target`, `COG_MORPH_MAX_TARGETS`; `morph_mesh_create` |
| [mesh_anim: a target's weight set by the game, by name, for all of a character's meshes](https://github.com/dvoyni/cog/issues/2403) | `cog_morph_weight`, `COG_MORPH_MAX_WEIGHTS`, `cog_morph_weights`; `morph_weights_component`, `morph_set_weight`, `morph_clear_weight`, `morph_get_weight`, `morph_get_targets` |
| [mesh_anim: a motion that moves targets, and the game's weight over it](https://github.com/dvoyni/cog/issues/2408) | `COG_MOTION_TRACK_MORPH`, `target` in `cog_motion_track` |
| [mesh_anim: a face played over a body, by `COG_BODY_PART_MORPHS`](https://github.com/dvoyni/cog/issues/2409) | `COG_BODY_PART_MORPHS` |
| [gltf: clips that move targets alone, on a model with no skeleton](https://github.com/dvoyni/cog/issues/2414) | a `cog_skeleton_desc` of 0 joints |

Each ticket puts its part where it stands above, in a struct's middle too, since 1.0.0 is not out.

**The dispatch's shader,** `src/mesh_anim/builtin/wgsl/morph_dispatch.wgsl`, is no game's to include, with [mesh_anim: a mesh drawn in its moved shape, by a dispatch once a frame](https://github.com/dvoyni/cog/issues/2404). Its bindings:

```wgsl
#include cog:wgsl/packed_normal

struct Mesh {
    vertex_count: u32,
    range: f32,            // what a position's change of 1 stands for
    first_block: u32,      // in targets, where the targets' blocks begin, after the mesh's own vertices
    first_record: u32,     // in targets, where the records begin
    first_entity: u32,     // in jobs, the dispatch's first
}

@group(0) @binding(0) var<uniform> mesh: Mesh;
// The mesh's one buffer, in three runs: its own vertices, a cog_moved_vertex each; for each target that moves any, a
// block for each 32 vertices, two numbers, a bit for each vertex it moves and which record is the first of theirs; and
// the records. A target that moves none has no block, and is in no list of jobs.
@group(0) @binding(1) var<storage> targets: array<u32>;
// The view's: four numbers an entity, where its vertices begin in moved, where its weights begin here, how many they are
// and 0; then for each weight that is not 0 two, which block is the target's first, and the weight's bits.
@group(0) @binding(2) var<storage> jobs: array<u32>;
@group(0) @binding(3) var<storage, read_write> moved: array<vec4u>;

@compute @workgroup_size(64)
fn cs_main(@builtin(global_invocation_id) id: vec3u)   // x the vertex, y the entity
```

A record is three numbers: x and y of the position's change, `unpack2x16snorm` of the first; its z, the low half of the second; and the normal's change, its x and y the two high bytes of the second and its z the lowest of the third, by `unpack4x8snorm`, times 2. The rest of the third is 0. Which record is a vertex's: the block's first, and as many more as bits below the vertex's are set.

**The metrics,** none of which stands, with [mesh_anim: more moved vertices than a frame takes, and what the profiler tells of them](https://github.com/dvoyni/cog/issues/2405):

| Metric | Unit | What it is |
|---|---|---|
| `cog.mesh_anim.morphed_meshes` | count | meshes the dispatch moved in the frame, each entity's counted |
| `cog.mesh_anim.morphed_vertices` | count | their vertices |

**For Zig** nothing is new, and an agent gets no new tool.

**Levels of detail.** The versions move no more: scene's stays 2.0.0, gfx's 7.0.0 and `mesh_anim`'s 1.0.0, each of which has moved since v0.2.0. gfx gains a metric and no call. Each part stands in its header in the order it has here, whichever ticket lands first.

**The lists,** in `cog/plugins/scene.h`, the handles after `cog_animation`'s, and `cog_mesh_lod` after `cog_mesh_extra`:

```c
typedef struct cog_mesh_lods     { uint64_t id; } cog_mesh_lods;       // a resource, a thing's levels, its full mesh first
typedef struct cog_material_lods { uint64_t id; } cog_material_lods;   // a resource, their materials

// One level of detail: a mesh, and how large a thing with the list stands in a view where that mesh takes over.
typedef struct cog_mesh_lod {
    cog_mesh mesh;     // 0 = nothing is drawn at this level; not for the first
    float    pixels;   // it is drawn under this size, in pixels (cog_scene_detail): the diagonal of the first mesh's own
                       // box, times the entity's largest scale in the world, at the nearest point of the entity's box. 0 =
                       // where the triangles of the level before would cover less than triangle_pixels each, by the
                       // cog_detail_settings there were as the list was made. Not read of
                       // the first
} cog_mesh_lod;

#define COG_MESH_MAX_LODS 8   // in a list, the full mesh among them
```

**The smallest size,** after `cog_local_bounds`:

```c
// The size under which this entity is not drawn in a view, in place of the game's, by scene_api->set_detail_settings. It counts
// for its entity alone, and not for those below it.
typedef struct cog_smallest_size {
    float pixels;   // 0 = drawn however small it stands
} cog_smallest_size;
```

with, among the assertions:

```c
COG_STATIC_ASSERT(sizeof(cog_mesh_lods) == 8 && sizeof(cog_material_lods) == 8, "cog_mesh_lods' and cog_material_lods' handles");
COG_STATIC_ASSERT(sizeof(cog_mesh_lod) == 16 && offsetof(cog_mesh_lod, pixels) == 8, "cog_mesh_lod's layout");
COG_STATIC_ASSERT(sizeof(cog_smallest_size) == 4, "cog_smallest_size's layout");
```

**Appended to `cog_scene_api`,** after `moved_vertices_add`, in this order:

```c
    // Levels of detail. An entity has a cog_mesh_lods in place of its cog_mesh, and may have a cog_material_lods in place
    // of its cog_material. In each view it is drawn by the level its size there asks for.

    cog_component (*mesh_lods_component)(void);   // holds a bare cog_mesh_lods
    // A list of count levels, copied, the full mesh first and each next one simpler. Any of its meshes may still be
    // loading, and the list does not keep them: a mesh is destroyed as any other. Refused, with 0 and the last error: no
    // level, more than COG_MESH_MAX_LODS, a first mesh of 0, and a size below 0 or not finite. Scene puts the first mesh in
    // the entity's cog_mesh, where it is derived: culling, picking and bounds go by it, and a save leaves it out.
    COG_THREADSAFE cog_mesh_lods (*mesh_lods_create)(cog_resource res, const cog_mesh_lod *lods, uint32_t count);
    COG_THREADSAFE cog_mesh_lods (*mesh_lods_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE uint32_t (*mesh_lods_get_count)(cog_mesh_lods lods);   // 0 for one not READY, and for 0
    COG_THREADSAFE void (*mesh_lods_destroy)(cog_mesh_lods lods);   // and its meshes, for one cog_mesh_lods_make gave

    cog_component (*material_lods_component)(void);   // holds a bare cog_material_lods
    // The materials of count levels, by their places in the list of meshes: where there are fewer, the last stays. 0 =
    // "cog:materials/default". With a cog_mesh and no list of them, the first is used. Refused as mesh_lods_create is.
    COG_THREADSAFE cog_material_lods (*material_lods_create)(cog_resource res, const cog_material *materials, uint32_t count);
    COG_THREADSAFE cog_material_lods (*material_lods_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE uint32_t (*material_lods_get_count)(cog_material_lods lods);   // 0 for one not READY, and for 0
    COG_THREADSAFE void (*material_lods_destroy)(cog_material_lods lods);

    cog_component (*smallest_size_component)(void);   // holds a cog_smallest_size
```

**The measure of detail** gains two fields, in this order, each with its ticket; `camera_get_detail` fills both:

```c
typedef struct cog_scene_detail {
    cog_vec3   position;          // the view's place in the world
    float      pixels;            // that a metre covers, one metre from there, or anywhere where is_orthographic, times
                                  // the detail of scene_api->set_detail_settings
    bool       is_orthographic;   // it is the same at any distance
    cog_vec3   direction;         // the way the view looks, of length 1: what a card turns against where is_orthographic
    cog_entity camera;            // whose it is: the levels this camera chose are the view's too; {0} = no camera's
} cog_scene_detail;
```

**A pass** says how it takes levels, before `cog_scene_pass` and at its end:

```c
// How a pass picks among an entity's levels of detail. Its camera is the one its detail names, or else its own; with
// neither the pass picks by its own measure and keeps nothing from frame to frame.
typedef enum cog_scene_level_choice {
    COG_SCENE_LEVEL_FADING,      // as its camera does, two levels where one fades into the other
    COG_SCENE_LEVEL_SWITCHING,   // as its camera would where nothing faded: one level alone
    COG_SCENE_LEVEL_SIMPLEST     // the last level in the list that has a mesh, at any distance
} cog_scene_level_choice;

    cog_scene_level_choice level_choice;   // what is too small for the camera is left out by all three, and by the last two
                                           // goes at once
```

**What a view tells its subscribers:** `cog_scene_draw_data` gains two columns after `entity_count`, and its comments speak of rows:

```c
typedef struct cog_scene_draw_data {
    cog_scene           scene;
    const cog_entity   *entities;       // a row for each the view shows after culling, and two, one right after the other,
                                        // the fuller first, for one that fades from a level into the next; in no
                                        // particular order otherwise
    uint32_t            entity_count;   // the rows
    const cog_mesh     *meshes;         // what each row draws, its level's; 0 for an entity with no mesh
    const cog_material *materials;      // the same
    uint32_t           *first_joints;   // for each row, where its joints' matrices begin, by
                                        // scene_api->joint_matrices_add: 0 = none, the mesh drawn as it is. A subscriber
                                        // writes it for one of an entity's two rows or both, which have
                                        // the same, and what it wrote stands for the entity in the frame's later views
    uint32_t           *first_vertices; // the same for where its moved vertices begin, by
                                        // scene_api->moved_vertices_add: 0 = none, the mesh drawn in its own shape. For a
                                        // mesh that has the flag HAS_MORPH_TARGETS, one for each vertex of it, in the
                                        // mesh's order. They are of this row's mesh, so 0 as each view begins; a place
                                        // given in an earlier view of the frame is still good
    cog_mat4            view, projection;   // the view's
    cog_scene_detail    detail;             // its measure
} cog_scene_draw_data;
```

`cog_scene_drawing` keeps its fields, and two comments change: `entity` is `its row in cog_scene_draw_data's entities`, and `mesh` `0 = the row's`. `drawing_add`'s comment says that a second for the same row takes the place of the first, that each row of an entity that fades has its own, and that each keeps its share of the fade.

**The plain function,** after `cog_material_loader_register`:

```c
// A list whose first level is the mesh scene_api->mesh_create would make of the same arguments, and the rest made from it
// by settings, NULL = the defaults of a cog_mesh_lods_settings. They share its buffers and go with the list. A mesh of too
// few triangles, or one that loses too much of its area as it is simplified, as leaves and hair do, has fewer, or none, and
// the list is then of the mesh alone. It is worked out in the call, about 1 ms for 1000 triangles natively. Each level's
// triangles are in an order of cog's, so a mesh whose own order shows, a blended one, is better given levels of the game's.
// Refused as mesh_create is, and, with 0 and the last error, for settings out of their range; scene_api->mesh_update
// refuses its meshes. Needs scene and gfx registered. A static or web game that does not call it, and registers no loader
// of models, carries nothing of what makes them.
COG_API COG_THREADSAFE cog_mesh_lods cog_mesh_lods_make(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_mesh_lods_settings *settings);
```

| Added by | What |
|---|---|
| [scene: `cog_mesh_lods`, a list of meshes that an entity holds in place of its mesh](https://github.com/dvoyni/cog/issues/2451) | `cog_mesh_lods`, `cog_mesh_lod`, `COG_MESH_MAX_LODS`; `mesh_lods_component`, `mesh_lods_create`, `mesh_lods_get`, `mesh_lods_get_count`, `mesh_lods_destroy` |
| [scene: each view draws the level for how large a thing stands in it](https://github.com/dvoyni/cog/issues/2452) | `meshes` and `materials` in `cog_scene_draw_data` |
| [scene: `cog_material_lods`, a level with a material of its own](https://github.com/dvoyni/cog/issues/2453) | `cog_material_lods`; `material_lods_component`, `material_lods_create`, `material_lods_get`, `material_lods_get_count`, `material_lods_destroy` |
| [scene: what stands under a pixel large is not drawn, and how a game says otherwise](https://github.com/dvoyni/cog/issues/2454) | `cog_smallest_size`; `smallest_size_component` |
| [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456) | `entities`' two rows; `cog:wgsl/fade`, `IS_FADING` |
| [scene: a shadow's pass takes its camera's level, or the simplest](https://github.com/dvoyni/cog/issues/2457) | `cog_scene_level_choice`, `level_choice`; `camera` in `cog_scene_detail` |
| [scene: a plugin's own drawings of a thing that fades](https://github.com/dvoyni/cog/issues/2460) | the comments of `cog_scene_drawing` and `drawing_add` |
| [scene: a card turned to the camera, by `FACE_CAMERA`](https://github.com/dvoyni/cog/issues/2461) | `direction` in `cog_scene_detail` and in `CogScene`'s `detail`; `cog:wgsl/face_camera`, `FACE_CAMERA` |
| [mesh_anim: characters and faces drawn at the level each view shows](https://github.com/dvoyni/cog/issues/2463) | `first_vertices` of a row's mesh and not of its entity |
| [lod: `cog_mesh_lods_make`, levels made for a mesh built in code](https://github.com/dvoyni/cog/issues/2466) | `cog_mesh_lods_make` |

**`cog:wgsl/scene`**: `CogScene`'s `detail` holds more, with [scene: a card turned to the camera, by `FACE_CAMERA`](https://github.com/dvoyni/cog/issues/2461):

```wgsl
    detail: vec4f,       // the view's place, and in w its pixels a metre, times the game's detail. Where
                         // it is orthographic w is below 0, and the same at any distance, and in place of the place is
                         // the way it looks, of length 1. In a light's view all is its camera's
```

and there is one way to a slot, which every helper goes through, with [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456):

```wgsl
// The slot in the mirror of the draw's instance, where instances holds its material instance data.
fn cog_slot(instance: u32) -> u32 {
    // The top 8 bits are the share of a level that fades (cog:wgsl/fade), 0 for any other.
    return indices[instance] & 0xffffffu;
}
```

**`cog:wgsl/fade`,** an include of scene's, with [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456):

```wgsl
#include cog:wgsl/scene

//#if IS_FADING
// Blue noise of 32 x 32, a number from 0 to 127 for each pixel, four to one of these, each number 8 times.
const cog_fade_noise = array<u32, 256>(...);
//#endif

// Drops the fragment where the draw's instance, one of two levels of detail that fade into each other, leaves the pixel
// to the other, and where a thing too small to be drawn goes. position is the fragment's @builtin(position). Called in the
// fragment stage, after anything that takes derivatives. It tests IS_FADING itself, and does nothing without it. A shader
// that does not call it has its levels switched at once. It writes no alpha and needs no blending.
//   cog_fade(in.instance, in.position.xy);
fn cog_fade(instance: u32, position: vec2f) {
//#if IS_FADING
    let share = indices[instance] >> 24u;
    let cell = vec2u(position) & vec2u(31u);
    let place = cell.y * 32u + cell.x;
    let noise = (cog_fade_noise[place / 4u] >> ((place & 3u) * 8u)) & 0x7fu;
    // Bit 7: it goes, and keeps what the one that comes drops.
    if share != 0u && (noise < (share & 0x7fu)) == (share >= 0x80u) { discard; }
//#endif
}
```

The instance reaches the fragment stage as a flat value of the shader's own, under `//#if IS_FADING` in `lit` and `unlit`.

**`cog:wgsl/face_camera`,** an include of scene's, with [scene: a card turned to the camera, by `FACE_CAMERA`](https://github.com/dvoyni/cog/issues/2461):

```wgsl
#include cog:wgsl/scene

// world, an entity's world transform, turned about the upright axis through the entity's place, so that normal, the
// mesh's own at a vertex, points to the camera's place, or against the way an orthographic one looks. In a light's view
// that is the camera the view serves. world itself where normal stands upright or is zeros, and where the camera is
// straight above. It tests no flag.
//   let world = cog_face_camera(cog_world(in.instance), in.normal);
fn cog_face_camera(world: mat4x4f, normal: vec3f) -> mat4x4f
```

`lit` and `unlit` call it where the feature `FACE_CAMERA` is on and the mesh has normals, which `unlit` then reads at location 1. The scene shader contract in `scene.h` names both includes, beside `cog:wgsl/morph`, and `FACE_CAMERA` where it tells of `lit`'s and `unlit`'s flags.

**`cog/plugins/mesh_anim.h`,** with [mesh_anim: simpler levels for meshes with targets](https://github.com/dvoyni/cog/issues/2469), gains no field of the api, and after `cog_mesh_anim_builtin_register`:

```c
// cog_mesh_lods_make for a mesh with targets: its first level is what mesh_anim_api->morph_mesh_create would make of the
// same arguments, and each simpler one has the same targets, by their names, over its own vertices. Refused as that one
// is, and for settings as cog_mesh_lods_make is. Needs scene, gfx and mesh_anim registered, and with a mesh_anim of the game's in the place of cog's gives a list of
// the mesh alone. A static or web game that does not call it, and registers no loader of models, carries nothing of what
// makes levels.
COG_API COG_THREADSAFE cog_mesh_lods cog_morph_mesh_lods_make(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_morph_target *targets, uint32_t target_count, const cog_mesh_lods_settings *settings);
```

**`cog:wgsl/moved`** gives a third number, with [mesh_anim: simpler levels for meshes with targets](https://github.com/dvoyni/cog/issues/2469), and `cog_morph` reads `moved[first.y + vertex - first.z]`:

```wgsl
// Where what moves the draw's instance begins, 0 for none: x its joints' matrices, counted in matrices, y its moved
// vertices, counted in vertices; and z the first vertex of its mesh in the buffer that it may share with others.
fn cog_moved_get_first(instance: u32) -> vec3u
```

**`cog/gltf.h`,** with [gltf: a model's meshes get simpler levels as it loads](https://github.com/dvoyni/cog/issues/2467): the comment of `cog_gltf_loader_register` names the lists under sub-ids, `"hero.glb#mesh_lods/3/0"`, and with [gltf: an artist's level of several parts, and a card in their place](https://github.com/dvoyni/cog/issues/2471) `"hero.glb#material_lods/3/0"`. Whether a model gets levels is a field of `cog_gltf_settings`, below.

**A file:**

| What | Where | Ticket |
|---|---|---|
| `_LOD` and a number at the end of an object's name, in any case, before the `.001` of a copy | the node's name | [gltf: an artist's own levels, told by their objects' names](https://github.com/dvoyni/cog/issues/2470) |
| `lod_pixels`, a number above 0 | the custom properties of a level's object | [gltf: `lod_pixels`, and an artist's level with a skin of its own](https://github.com/dvoyni/cog/issues/2472) |
| `make_mesh_lods`, `true` or `false` | the model's traits | [gltf: a model's meshes get simpler levels as it loads](https://github.com/dvoyni/cog/issues/2467) |
| `hero.glb#mesh_lods/3/0`, and its simpler meshes `hero.glb#mesh_lods/3/0/1` and on | sub-ids, numbered as the full mesh is, which stays `hero.glb#mesh/3/0` | [gltf: a model's meshes get simpler levels as it loads](https://github.com/dvoyni/cog/issues/2467), [gltf: an artist's own levels, told by their objects' names](https://github.com/dvoyni/cog/issues/2470) |
| `hero.glb#material_lods/3/0` | the same | [gltf: an artist's level of several parts, and a card in their place](https://github.com/dvoyni/cog/issues/2471) |

**Private, between cog's own modules,** `src/scene/shared_mesh.h`, with [scene: meshes that share one pair of buffers](https://github.com/dvoyni/cog/issues/2465):

```c
// One of several meshes over one pair of buffers.
typedef struct scene_shared_mesh {
    cog_resource          res;
    uint32_t              first_vertex, vertex_count;   // those its indices name, for its bounds and what moves them
    uint32_t              first_index, index_count;     // its part of the indices
    const cog_mesh_extra *extra;                        // as scene_api->mesh_create_with_extra's; NULL = none
} scene_shared_mesh;

// Makes count meshes that draw parts of indices over vertices, as scene_api->mesh_create takes them, each index counted
// from the first vertex of all. Each is an ordinary mesh with bounds of its own, but that mesh_update refuses it. The
// buffers go with the last of them, and are lost with the device. False, with the last error and no mesh made, for what
// mesh_create refuses; the extras are then let go of.
COG_THREADSAFE bool scene_mesh_create_shared(cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const scene_shared_mesh *parts, uint32_t count, cog_mesh *meshes);

// scene_api->mesh_lods_create's, but that the list owns its meshes, none of them an id's: they are destroyed with it,
// and it is lost with them. They are its own from the call on, so a list refused destroys them too.
COG_THREADSAFE cog_mesh_lods scene_mesh_lods_create_owning(cog_resource res, const cog_mesh_lod *lods, uint32_t count);
```

The plain functions make the second. The loader gives each mesh its own id and makes an ordinary list, so a reload puts all into the handles they had.

**And** `src/mesh_anim/morph_extras.h`, with [mesh_anim: simpler levels for meshes with targets](https://github.com/dvoyni/cog/issues/2469). It has `mesh_anim_morph_mesh`, what a mesh's extra holds, and its parts too, as `mesh_anim.h` has them now:

```c
// What mesh_anim's builtin does for the meshes whose targets are packed here.
typedef struct mesh_anim_morph_hooks {
    void (*embed_dispatch)(void);           // the shader that moves them, as some are about to be made, on any thread
    void (*drop_boxes)(const void *morphs); // those made of a mesh_anim_morph_mesh, as it goes, on the main thread
} mesh_anim_morph_hooks;

// The builtin's register function's, before any mesh is made.
void mesh_anim_fill_morph_hooks(mesh_anim_morph_hooks filled);

// Whether cog's own mesh_anim is there to move what is packed here. That COG_MESH_ANIM_API is registered does not tell
// it, since a game may register one of its own alone. Without it nothing is packed.
COG_THREADSAFE bool mesh_anim_is_moving_vertices(void);

// Who makes meshes with extras calls it once they are made, so that the boxes of entities that hold them are looked at
// again. What goes tells it itself.
COG_THREADSAFE void mesh_anim_tell_morph_mesh_changed(void);

// How many times that was told.
COG_THREADSAFE uint32_t mesh_anim_count_morph_mesh_changes(void);

// The vertices that targets are packed for.
typedef struct mesh_anim_morph_vertices {
    const cog_mesh_layout *layout;
    cog_bytes bytes;         // a mesh's own, then copies of some of them, which its levels of detail share
    uint32_t own_count;      // for each of which a target has a cog_vec3
    uint32_t copied_count;   // 0 for a mesh without levels
    const uint32_t *sources; // which of its own each copy is of
} mesh_anim_morph_vertices;

// Makes what each of count meshes has for the targets, in extras, for scene to let go of as any cog_mesh_extra. The
// first is the mesh itself, with all its own vertices, and each other a level of detail of it, with the first
// vertex_counts[i] of the copies. A target that moves none of a level's vertices keeps its name there and takes
// nothing. False, with nothing to let go of, failing call, or silently for NULL, for targets that morph_mesh_create
// refuses, or that take over 128 MiB with the levels'.
COG_THREADSAFE bool mesh_anim_make_morph_extras(const char *call, const mesh_anim_morph_vertices *vertices,
                                                const cog_morph_target *targets, uint32_t target_count,
                                                const uint32_t *vertex_counts, uint32_t count,
                                                cog_mesh_extra *extras);

// What mesh_anim_make_morph_extras made for mesh, valid until the frame ends, or on another thread than the main one
// while the mesh is known to live. NULL, silently, for any other mesh, for one not READY and for 0; for a stale one
// NULL too, setting the last error.
COG_THREADSAFE const mesh_anim_morph_mesh *mesh_anim_read_morph_mesh(cog_mesh mesh);
```

The full mesh's targets and its simpler levels' are packed by one call and into one buffer, over the full mesh's own vertices and over the copy its levels share, in which the simplest level's vertices come first. So the levels share their targets' data too, and each reads as much of it as it has vertices. A level none of whose vertices any target moves has the targets' names alone.

**The metric,** which does not stand, with [gfx: `cog.gfx.triangles`, how many were drawn](https://github.com/dvoyni/cog/issues/2462):

| Metric | Unit | What it is |
|---|---|---|
| `cog.gfx.triangles` | count | triangles of the draws gfx took, each times its instances; an indirect draw's are not known and not counted |

**For Zig** nothing is new, and an agent gets no new tool.

**Shadows.** The versions move no more: scene's stays 2.0.0, which has moved since v0.2.0. gfx gains nothing. The fields of each struct and of the api stand in the order they have here, whichever ticket lands first, and each ticket adds those it has a use for.

**The settings,** in `cog/plugins/scene.h`, after `cog_scene_pass`:

```c
// How a shadow's edge is read: samples by samples of the map round the point, spacing apart, each blending 4 texels.
typedef struct cog_shadow_edge {
    uint32_t samples;   // a side, 1 to 9: 1 is a hard edge; 3 by default
    float    spacing;   // texels between two, 0 to 16; 1 by default. 3 samples 1 apart cost the least but for 1
} cog_shadow_edge;

// Which shadows a camera shows: the whole game's, in cog_shadow_settings, and, as a component on a camera's entity, its
// own in their place. All zeros is a camera with none. Every number means what it says, 0 among them, but where 0 is said
// to be something else. In a component a number out of range counts as the nearest in it; a field that a prefab's file
// leaves out has the default here, and not the game's. In code begin from scene_api->get_shadow_settings().camera.
typedef struct cog_camera_shadows {
    uint32_t cascades;          // the parts a sun's shadow is split into by distance, 0 to 4, each with a map: 4 by
                                // default, 0 = no sun casts. An orthographic camera has one map for any number above 0
    float    distance;          // metres from the camera to where the sun's shadows end, cut by its far plane, 0 or more:
                                // 500 by default, 0 = the sun casts none. An orthographic camera's do not end
    float    cascade_split;     // where each cascade ends, as a share of where the next does, above 0 and below 1: a third
                                // by default, so 18, 55, 166 and 500 m
    float    cascade_ends[3];   // the ends themselves, in metres and rising, in place of the share: of each cascade but the
                                // last, which ends at distance. All 0 = by the share, the default
    float    cascade_blend;     // the last share of a cascade over which it goes over into the next, 0 to 1; 0.1 by default
    float    distance_fade;     // the last share of the last cascade over which the shadows end, 0 to 1; 0.1 by default
    float    caster_distance;   // metres toward the sun from what is seen within which things cast: 0 = all, the default
    uint32_t suns;              // how many directional lights that ask cast, the brightest first, 0 to 4; 1 by default. The
                                // others light without a shadow
    bool     spot_lights;       // whether spot lights do; true by default
} cog_camera_shadows;

// The whole game's shadows, for every scene and pipeline. What a new game has is beside each field.
typedef struct cog_shadow_settings {
    cog_camera_shadows camera;         // for each camera without a cog_camera_shadows of its own
    cog_shadow_edge sun_edge, spot_edge;
    uint32_t sun_size, spot_size;      // texels a side of a cascade's map and of a spot light's, 1 to 8192; 2048 and 1024
    uint32_t depth_bits;               // of a texel, 32 or 16; 32. 16 takes half the memory, and is no faster
    uint32_t most_spots;               // spot lights that cast at once, those largest on the screen, 0 to 64; 8
    float    spot_takeover;            // how many times larger another has to be to take a light's map, 1 or more; 1.25
    float    spot_fade_time;           // seconds over which the shadow of a spot light in view that is lost or gained fades; 0.25
    float    spot_near;                // the share of a spot light's range nearer than which nothing casts in it, above 0
                                       // and below 1; 0.01
    float    spot_widest_angle;        // the widest half-angle a map covers, radians, above 0 and below a quarter turn;
                                       // 80 degrees. A wider light shines on past it, with no shadow there
    float    normal_bias;              // how far along its normal a point is moved before it is looked up, in texels, times
                                       // how far the edge's samples reach, the less the more it faces the light; 1
    float    slope_bias;               // how much deeper a map's triangles are drawn, by their slope to the light, and by a
    float    constant_bias;            // constant, in whole steps, 2^24 either way at most: cog_scene_pass's depth_bias_slope and
                                       // depth_bias; 1, 0
    cog_scene_level_choice level_choice;   // the level of detail that casts; COG_SCENE_LEVEL_FADING
    float    smallest_size;            // a thing that stands under so many pixels in the camera's picture casts nothing; 0
    float    unused_time;              // seconds the suns' maps, or the spot lights', are kept once no light uses them, or not as many; 5
    bool     always_redraw;            // every map is drawn in every frame, for what cog cannot tell of; false
} cog_shadow_settings;

COG_STATIC_ASSERT(sizeof(cog_shadow_edge) == 8 && sizeof(cog_camera_shadows) == 44 && sizeof(cog_shadow_settings) == 120,
                  "the shadows' settings' layouts");
```

"Finite" goes without saying for each `float`. What the whole-game call refuses is what lies outside these ranges, a `cascade_ends` that, of each cascade but the last, is not all 0 and does not rise below a `distance` above 0, and a `level_choice` that is none; with `cascades` 0 it looks at none of the camera's other numbers of the sun. `constant_bias` is limited to what a depth of 32 bits has steps, since gfx makes a whole number of it, and the other biases by nothing but that. A component's `cascade_ends` that does not rise counts as the end before it, and that cascade is then empty and passed over.

**A pass,** at the end of `cog_scene_pass`:

```c
    bool  is_shadowed;        // materials draw by the variants that read shadows, IS_SHADOWED, from bindings 4 to 7.
                              // scene_api->draw_shadows sets it as it fills them; a game does not
    bool  shows_both_faces;   // both faces of everything are drawn, whatever a material's cull says
    float depth_bias;         // cog_gfx_pipeline_desc's two, for everything drawn: 0 = none. Finite, and not
                              // to be changed at every frame, since each material keeps a pipeline for each
    float depth_bias_slope;
```

and `bindings` says `group 2, array index = @binding: 0 to 3 are the pipeline's own, and 4 to 7 scene_api->draw_shadows's in a pass given to it. A place with nothing in it is passed over`, as `gfx_api->set_group`, to which scene's `draw` hands all of them, does with one. The comment on `name` tells of `depth`:

```c
    const char     *name;   // entry points vs_<name> and fs_<name>; a material whose shader lacks the first is skipped.
                            // "depth" is for what is solid: blended materials, those with no_depth_write, sprites and
                            // texts are left out of it, and no shader is skipped: one without vs_depth draws by its
                            // vs_color, and one without fs_depth, where its material has an alpha_cutoff or the thing
                            // fades, by its vs_color and fs_color, for what they discard. It takes no colour
                            // attachment, and as any pass it gives the group 2 that the shaders it draws by declare
```

**What a view tells its subscribers,** at the end of `cog_scene_draw_data`:

```c
    const cog_vec4     *planes;        // what the view is culled by, each an inward normal of length 1 and its offset: what
                                       // lies wholly where dot(normal, place) + offset < 0 for one of them is not drawn.
                                       // The six of its matrices, but for a light's view of scene_api->draw_shadows, which
                                       // shows only what can darken the picture
    uint32_t            plane_count;   // 16 at most
    uint64_t           *versions;      // for each row, a number that is another once what the subscriber writes to the GPU
                                       // for it alone is, its moved vertices or a buffer its drawing binds: by it a
                                       // shadow's map is kept while nothing in it changes. 0 as each view begins: where
                                       // it stays so, the row's shadow is what it was until something else in the map
                                       // changes. Joints' matrices, and what a drawing is given, cog compares itself
```

**Scene's api,** after `smallest_size_component`:

```c
    // Shadows. They need cog_shadows_register, which cog_plugin_register_builtins_3d calls.
    // A cog_light with cast_shadows, a directional or a spot light, casts the shadow of what it lights: each entity with a
    // mesh, and each terrain, that shares a layer with it, whatever layers the camera shows, by both faces, unless its
    // material is blended or writes no depth. The first such light a scene has, hidden or not, has every shader that
    // receives compiled once more: a lamp to be lit later is placed as the level loads, its entity hidden.
    cog_component (*no_shadow_component)(void);   // no data: its entity casts nothing. Not those below it. It still receives
    cog_component (*camera_shadows_component)(void);   // holds a cog_camera_shadows, on a camera's entity
    // Every field counts from the next frame drawn, and no frame is without its shadows meanwhile: sizes and most_spots
    // make the maps again, and depth_bits, slope_bias and constant_bias pipelines, the old values holding until they are
    // ready. Refused whole, with the last error and nothing changed, for a field outside its range, for NULL, and where no
    // shadows are registered. A struct filled from nothing is not the defaults: begin from get_shadow_settings.
    COG_THREADSAFE void (*set_shadow_settings)(const cog_shadow_settings *settings);
    COG_THREADSAFE cog_shadow_settings (*get_shadow_settings)(void);   // what was last set, or the defaults; all zeros where no shadows are registered
    // For a pipeline of the game's own, as scene_api->render_forward calls it: draws the maps that camera's picture reads, a
    // pass for each that has changed, and makes pass, its colour pass, read them, by is_shadowed and bindings 4 to 7. Before
    // the call pass has its camera, which is camera, its targets' textures, whose size is size, and its detail and its
    // level_choice where it gives them, since what it shows is found first: a light that lights nothing in it has no map.
    // And it has its own bindings, 0 to 3, which the maps' passes get too, for the shaders that declare them: a
    // spot light's map is drawn once in a frame, with those of one of the cameras that see it, so all of a scene's give the
    // same ones.
    // Called in the render, outside any pass, once for each camera, and that camera's pass is drawn before it is called for
    // the next, by scene_api->render_forward too, since cameras share the maps. In a scene that never had a light that
    // asks pass is left as it is, and where no shadows are registered the call does nothing. Refused, with the last error
    // and pass as it is, for an entity without a camera, for a pass of another camera or of matrices of its own, for one
    // that has one of those bindings set, as one given them before has, for another size than its targets', and inside a
    // pass.
    void (*draw_shadows)(cog_scene scene, cog_entity camera, cog_size size, cog_scene_pass *pass);
```

**The plain function,** after `cog_material_loader_register`:

```c
// Registers shadows with scene, after cog_scene_builtin_register and before any other call of scene's.
// cog_plugin_register_builtins_3d calls it, and cog_plugin_register_builtins does not: a static or web game that calls
// neither carries nothing of them, its lights cast none, and the first that asks is logged, once, with what to call.
COG_API void cog_shadows_register(void);
```

`render_forward`'s comment says `one "color" pass per camera, in order, each after its shadows, by scene_api->draw_shadows`, `cast_shadows`'s `a request, which a directional or a spot light makes and a point light's is ignored`.

| Added by | What |
|---|---|
| [scene: the pass `depth`, in lit, in unlit and in a shader of the game's own](https://github.com/dvoyni/cog/issues/2496) | the pass `depth`; `shows_both_faces`, `depth_bias`, `depth_bias_slope` |
| [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497) | `cog_shadows_register`; `is_shadowed`; bindings 4 to 7; `cog:wgsl/shadows`, `IS_SHADOWED`, and `cog_shadow`, which gives 1 |
| [scene: the sun casts shadows, by one map](https://github.com/dvoyni/cog/issues/2498) | `cog_shadow` gives the sun's |
| [scene: `cog_shadow_settings`, a game's shadows set and read](https://github.com/dvoyni/cog/issues/2499) | `cog_shadow_edge`, `cog_camera_shadows`, `cog_shadow_settings`, `set_shadow_settings`, `get_shadow_settings`; of their fields `distance`, `distance_fade`, `caster_distance`, `sun_edge`, `sun_size`, `depth_bits` and the three biases |
| [scene: `cog_no_shadow`, a thing that casts none](https://github.com/dvoyni/cog/issues/2500) | `no_shadow_component` |
| [scene: cascades, sharp shadows near and coarse ones far off](https://github.com/dvoyni/cog/issues/2501) | `cascades`, `cascade_split`, `cascade_ends`, `cascade_blend` |
| [scene: each cascade draws only what can darken its slice](https://github.com/dvoyni/cog/issues/2502) | `planes`, `plane_count` |
| [scene: `cog_camera_shadows`, and a scene of several cameras](https://github.com/dvoyni/cog/issues/2504) | `camera_shadows_component` |
| [scene: more than one sun casts](https://github.com/dvoyni/cog/issues/2505) | `suns` |
| [scene: the level of detail that casts, and a smallest size for shadows](https://github.com/dvoyni/cog/issues/2507) | `level_choice`, `smallest_size` |
| [scene: spot lights cast shadows](https://github.com/dvoyni/cog/issues/2508) | `spot_edge`, `spot_size`, `spot_near`, `spot_widest_angle` |
| [scene: which spot lights cast, where more ask than may](https://github.com/dvoyni/cog/issues/2509) | `most_spots`, `spot_takeover`, `spot_fade_time`, `spot_lights` |
| [scene: shadow maps let go of, and settings changed while the game runs](https://github.com/dvoyni/cog/issues/2510) | `unused_time` |
| [scene: `draw_shadows` and `cog_shadow`, for a pipeline and a shader of the game's own](https://github.com/dvoyni/cog/issues/2511) | `draw_shadows`, until then scene's own; what `cog_shadow` promises a game |
| [scene: a shadow map kept while nothing in it changes](https://github.com/dvoyni/cog/issues/2512) | `versions`, `always_redraw`, the two metrics |

The assertion of the layouts grows with the fields, and has the numbers above once all are there. Until [scene: `cog_camera_shadows`, and a scene of several cameras](https://github.com/dvoyni/cog/issues/2504) lands `cog_camera_shadows` is a part of the settings alone.

**`cog:wgsl/shadows`,** an include of scene's that `cog:wgsl/lighting` brings. What it declares is under its flag:

```wgsl
#include cog:wgsl/scene

//#if IS_SHADOWED
struct CogShadowMap {
    from_world: mat4x4f, // the world to the map's u and v, 0 to 1, and depth, once divided by w
    texel: f32,          // metres a texel covers: a sun's anywhere, a spot light's at 1 m along its axis
}

struct CogShadows {
    maps: array<CogShadowMap, 80>,  // suns' first, a cascade each, one sun's after another's, then spot lights', from 16
                                    // on: a map's layer in its array is its place here, less 16 for a spot light's
    lights: array<vec4u, 64>,       // for each of the first 256 of lights, 4 to a row: in the low 16 bits its first map's
                                    // place, and 1 more, 0 for none, in the high 16 how strong its shadow is, of 65535
    cascade_ends: vec4f,            // along the view, in its units, those past the last as the last
    cascade_count: u32,             // 1 for an orthographic camera, whose one map has no end
    cascade_blend: f32,
    distance_fade: f32,
    normal_bias: f32,
    sun_edge: vec2f,                // samples a side, and how many texels apart
    spot_edge: vec2f,
}

@group(2) @binding(4) var<uniform> cog_shadows: CogShadows;
@group(2) @binding(5) var cog_sun_maps: texture_depth_2d_array;
@group(2) @binding(6) var cog_spot_maps: texture_depth_2d_array;
@group(2) @binding(7) var cog_shadow_sampler: sampler_comparison;
//#endif

// How much of the light at place light in lights reaches position, from 0, in shadow, to 1, lit: with its cascade, its
// edge, its bias and its fades. normal: the surface's, of length 1, in the world. 1 for a light that casts none, and in
// any pass without shadows. It says nothing of the light's range, its cone or its layers. It may stand in a loop or a
// branch, and in the fragment stage alone.
fn cog_shadow(light: u32, position: vec3f, normal: vec3f) -> f32
```

- **The struct and the bindings are cog's own,** which a game's shader neither declares nor reads: it calls `cog_shadow`.
- **Binding 7** is a comparison sampler, linear, clamped, `COG_GFX_COMPARE_LESS_EQUAL`. 5 and 6 are `DEPTH32F` or `DEPTH16`, or the empty map, 1 × 1 and of depth 1, where that array has nothing to show.
- **The shift along the normal** is `normal_bias × texel × reach × √(1 − c²)`, where c is the cosine between the normal and the way the light points, a spot light's axis, and reach is `(samples − 1) ÷ 2 × spacing + 1`, so 2 texels for the default edge and 1 for a hard one. A spot light's texel is its `texel` times the distance from the light along its axis. The root counts as 0.1 at least: on a surface square to that way nothing else is between it and its own depth in the map, and rounding alone would put it in shadow, all of it or in specks.
- **3 samples 1 apart** are read by 4 calls of `textureGatherCompare`, one sample by one call of `textureSampleCompareLevel`, and any others in a loop of it, never `textureSampleCompare`, which Chromium refuses where not all pixels take the same way. Where a device may not blend what it compares, the default edge comes out the same, since the shader blends the gathered texels itself.
- **`cog_lighting`** keeps its signature, multiplies what each light gives by `cog_shadow(i, surface.position, surface.normal)`, and asks it only for a light that reaches the surface from its front.
- **`no_shadows.wgsl`** stands under the same id where no shadows are registered: `cog_shadow` alone, `return 1.0;`.

**`lit` and `unlit`** gain `vs_depth`, and `fs_depth` under `//#if HAS_ALPHA_CUTOFF | IS_FADING`.

**The hooks,** in `src/scene/builtin/scene.h`, with [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497):

```c
// What cog's shadows do for scene, which names nothing of them: all NULL until cog_shadows_register fills them, and then
// none is.
typedef struct scene_shadow_hooks {
    const char *wgsl;                                         // what cog:wgsl/shadows is
    void (*set_settings)(const cog_shadow_settings *settings);
    cog_shadow_settings (*get_settings)(void);
    void (*draw)(cog_scene scene, cog_entity camera, cog_size size, cog_scene_pass *pass); // draw_shadows, what it refuses among it, so that a game without shadows carries none of that
    void (*forget_scene)(cog_scene scene);                    // as it is destroyed
    void (*release)(void);                                    // at scene's shutdown
} scene_shadow_hooks;

// cog_shadows_register's, before scene's shaders are embedded.
void scene_fill_shadow_hooks(const scene_shadow_hooks *hooks);
```

`set_settings` and `get_settings` come with [scene: `cog_shadow_settings`, a game's shadows set and read](https://github.com/dvoyni/cog/issues/2499), and `forget_scene` and `release` with the first ticket whose maps need them, [scene: the sun casts shadows, by one map](https://github.com/dvoyni/cog/issues/2498). Called after scene has embedded its shaders, `cog_shadows_register` ends the process with a fatal log, since shaders without their shadows would be there already.

**The metrics,** neither of which stands, with [scene: a shadow map kept while nothing in it changes](https://github.com/dvoyni/cog/issues/2512):

| Metric | Unit | What it is |
|---|---|---|
| `cog.scene.shadow_maps` | count | shadow maps drawn in the frame, a cascade's and a spot light's one each |
| `cog.scene.shadow_maps_kept` | count | those a picture read that were not drawn, since nothing in them had changed |

A map that has nothing to show is in neither. `cog.scene.drawn` counts what maps show as it counts any pass with a view of its own.

**For Zig** nothing is new, and an agent gets no new tool.

For settings. No version moves for them: scene's 2.0.0, terrain's and mesh_anim's 1.0.0 are v0.3.0's own. What they take the place of goes without a trace.

**`cog/plugins/scene.h`, levels of detail,** the struct after `cog_smallest_size`, with [scene: levels of detail set by one struct, which can be read back](https://github.com/dvoyni/cog/issues/2527):

```c
// How levels of detail are picked and change, for the whole game. What a new game has is beside each field. Every number
// means what it says, 0 among them, and each is finite.
typedef struct cog_detail_settings {
    float detail;            // scales every size on the screen, terrain's too, above 0: at 0.5 everything counts as half as
                             // large, and so is drawn simpler sooner; 1
    float smallest_size;     // an entity with a mesh that stands under so many pixels in a view is not drawn there, 0 or
                             // more, unless it has a cog_smallest_size. Its size is as a cog_mesh_lod's, but of the box it
                             // is culled by, its cog_local_bounds where it has one. Sprites, texts, and a mesh whose box
                             // has no size, are always drawn; 1
    float fade;              // the part of its size over which a level fades into the next, and a thing too small
                             // vanishes, 0 or more and below 1: what begins at 200 pixels has ended at 160, and at the next
                             // level's size at the latest. 0 = at once, as where a shader does not call cog:wgsl/fade's
                             // cog_fade; 0.2
    float switch_margin;     // where levels switch at once, the part of its size that a thing has to fall below it by to go
                             // simpler, while it goes fuller at the size itself, 0 or more and below 1; 0.1
    float triangle_pixels;   // pixels that a triangle of the level before covers where a level given no size takes over,
                             // above 0, for lists made and models loaded after it is set; 8
} cog_detail_settings;

COG_STATIC_ASSERT(sizeof(cog_detail_settings) == 20, "cog_detail_settings' layout");
```

and in `cog_scene_api`, before `camera_get_detail`:

```c
    // Every field counts from the next frame drawn, but triangle_pixels. Refused whole, with the last error and nothing
    // changed, for a field outside its range and for NULL. A struct filled from nothing is not the defaults: begin from
    // get_detail_settings.
    COG_THREADSAFE void (*set_detail_settings)(const cog_detail_settings *settings);
    COG_THREADSAFE cog_detail_settings (*get_detail_settings)(void);   // what was last set, or the defaults
```

**The levels cog makes,** in the same header, after `COG_MESH_MAX_LODS`, with [scene, mesh_anim: how the levels cog makes of a mesh are made, chosen by the game](https://github.com/dvoyni/cog/issues/2528):

```c
// How cog makes the simpler levels of a mesh, each from the one before: for cog_mesh_lods_make, cog_morph_mesh_lods_make
// and the loader of models. The defaults are beside each field, and NULL to those two; a struct filled from nothing is
// not the defaults, so fill all, or begin from cog_gltf_loader_get_settings().mesh_lods.
typedef struct cog_mesh_lods_settings {
    float    errors[7];            // how far each level is off, as a part of the diagonal of the mesh's box, each above 0 and
                                   // below 1 and above the one before: it takes over where that is a pixel, at 1 over it.
                                   // Those past error_count are not looked at; 0.005, 0.01, 0.02, 0.05, 0.1
    uint32_t error_count;          // 0 to 7, 0 = no simpler level; 5
    uint32_t least_triangles;      // a mesh with fewer gets none; 100
    float    most_triangles_kept;  // a level with more than this part of the last kept one's triangles is skipped, 0 to 1;
                                   // 0.6
    float    least_area_kept;      // a level with less than this part of the mesh's area is refused, and no more are made,
                                   // 0 to 1; 0.8
} cog_mesh_lods_settings;

COG_STATIC_ASSERT(sizeof(cog_mesh_lods_settings) == 44 && offsetof(cog_mesh_lods_settings, error_count) == 28,
                  "cog_mesh_lods_settings' layout");
```

`cog_mesh_lods_make` and `cog_morph_mesh_lods_make` have `const cog_mesh_lods_settings *settings` as their last argument, as they stand above.

**`cog/gltf.h`,** which then includes `plugins/scene.h`, after `cog_gltf_loader_register`, its first two fields and both calls with [gltf: one struct for how models load, and how their levels are made, for one model too](https://github.com/dvoyni/cog/issues/2529), the rest with [gltf: lamps with no range, clear glass, light's scale and curves, set for the game or one model](https://github.com/dvoyni/cog/issues/2530):

```c
// How models load, for the whole game. What a new game has is beside each field. A model's traits have a key for each, of
// the same name and range, which stands in its place for that model, "mesh_lods" an object of its fields, one by one, whose
// "errors" is a list as long as its count.
typedef struct cog_gltf_settings {
    bool  make_mesh_lods;              // whether simpler levels of detail are made of meshes that have none; true
    cog_mesh_lods_settings mesh_lods;  // how
    float light_scale;                 // what the intensities of a file's lights are multiplied by, 0 or more, 0 = they are
                                       // left out; 1/683
    float light_range_end;             // how bright a white surface that faces a lamp with no range is where its range is
                                       // made to end, as a part of full white, above 0 and up to 1; 0.01
    float least_glass_cover;           // how much of what is behind it the clearest glass still covers, 0 to 1: at 0 it is
                                       // not seen; 0.25
    float curve_rate;                  // keys a second that a CUBICSPLINE curve is turned into, above 0, no more than 31
                                       // between two of the file's; 60
} cog_gltf_settings;

COG_STATIC_ASSERT(sizeof(cog_gltf_settings) == 64 && offsetof(cog_gltf_settings, mesh_lods) == 4 &&
                  offsetof(cog_gltf_settings, light_scale) == 48, "cog_gltf_settings' layout");

// For models whose file is read from now on: one still loading as it is called may go by either, and one loaded stays as it
// is, through a device loss too. Refused whole, with the last error and nothing changed, for a field outside its range, not
// finite, and for NULL. A struct filled from nothing is not the defaults: begin from cog_gltf_loader_get_settings. Both
// need core registered, and no loader.
COG_API COG_THREADSAFE void cog_gltf_loader_set_settings(const cog_gltf_settings *settings);
COG_API COG_THREADSAFE cog_gltf_settings cog_gltf_loader_get_settings(void);   // what was last set, or the defaults
```

The assertion grows with the fields: with the first ticket alone the struct is 48 bytes.

**`cog/plugins/terrain.h`,** the struct before `cog_terrain_api`, and the two calls at that api's end, after `write_ground`, with [terrain: how fine land is drawn and where its colour picture begins, set by the game](https://github.com/dvoyni/cog/issues/2531):

```c
// How land is drawn, for the whole game, since terrains side by side with other numbers would part along their edge. What a
// new game has is beside each field.
typedef struct cog_terrain_settings {
    float picture_start, picture_end;   // metres from the camera from where a colour picture is mixed in, 0 or more, and from
                                        // where it is alone, above picture_start; 200, 300
    float square_pixels;                // a square that covers fewer pixels doubles in size, above 0; 6
    float slide;                        // the last part of a level's range over which its vertices slide to the next, above
                                        // 0 and up to 0.5; 0.15
} cog_terrain_settings;

COG_STATIC_ASSERT(sizeof(cog_terrain_settings) == 16, "cog_terrain_settings' layout");

    // Every field counts from the next frame drawn, and nothing is compiled for it. Refused whole, with the last error and
    // nothing changed, for a field outside its range, not finite, and for NULL. A struct filled from nothing is not the
    // defaults: begin from get_settings.
    COG_THREADSAFE void (*set_settings)(const cog_terrain_settings *settings);
    COG_THREADSAFE cog_terrain_settings (*get_settings)(void);   // what was last set, or the defaults
```

**`cog/plugins/mesh_anim.h`,** the struct before `cog_mesh_anim_api`, and the two calls at that api's end, after `morph_get_targets`, with [mesh_anim: how the boxes of moving characters are made, and which morph targets are too small to show, set by the game](https://github.com/dvoyni/cog/issues/2533):

```c
// How the boxes of characters are made, and which morph targets are too small to show, for the whole game. What a new game
// has is beside each field.
typedef struct cog_mesh_anim_settings {
    float box_margin;       // what a character's box grows by on each side while motions mix, as a part of its height, 0 or
                            // more; 0.15
    float box_poses;        // poses for each second of a motion that its box is made from, above 0 and up to 1000, for boxes
                            // made after it is set, each at a motion's first play with a skin; 15
    float smallest_morph;   // pixels: a mesh none of whose vertices its targets move so far in a view is drawn there in its
                            // own shape, 0 or more; 1
} cog_mesh_anim_settings;

COG_STATIC_ASSERT(sizeof(cog_mesh_anim_settings) == 12, "cog_mesh_anim_settings' layout");

    // Every field counts from the next frame drawn, but box_poses. Refused whole, with the last error and nothing changed,
    // for a field outside its range, not finite, and for NULL. A struct filled from nothing is not the defaults: begin from
    // get_settings.
    COG_THREADSAFE void (*set_settings)(const cog_mesh_anim_settings *settings);
    COG_THREADSAFE cog_mesh_anim_settings (*get_settings)(void);   // what was last set, or the defaults
```

**The defaults of a plugin's struct,** at the end of `cog_scene_api`, with [terrain: how sharply grounds meet, and from which sides they are laid, as vars of the material](https://github.com/dvoyni/cog/issues/2532):

```c
    // For a plugin whose include declares a struct that materials' uniforms have: values are what such a uniform of group 1
    // holds where a material sets none of it, in every shader, by type, the struct's name in WGSL, its bytes as WGSL lays
    // them out, copied, and zeros past their end. Called once, before a shader with the struct is made. Refused, with the
    // last error, for a NULL type, and for values that are empty.
    COG_THREADSAFE void (*material_set_struct_defaults)(const char *type, cog_bytes values);
```

**`CogTerrain`,** terrain's own uniform, gains at its end, with [terrain: how fine land is drawn and where its colour picture begins, set by the game](https://github.com/dvoyni/cog/issues/2531), `picture_start`, `picture_end`, `square_pixels` and `slide`, each an `f32`, in the place of four constants. A shader reads none of them by itself.

**A card fully turned,** with [scene: a card that faces the camera fully, from above and below too](https://github.com/dvoyni/cog/issues/2534): the feature `FACE_CAMERA_FULLY` of `lit` and `unlit`, which goes before `FACE_CAMERA` where a material has both; `cog_scene_detail` gains a field after `direction`:

```c
    cog_vec3   up;                // the way the view's top points, of length 1: where a card's top goes under
                                  // FACE_CAMERA_FULLY; {0} = the world's
```

`CogScene` gains one after `detail`, which scene always fills:

```wgsl
    up: vec3f,           // the way the top of the view that detail is of points, of length 1. In a light's view its camera's
```

and `cog:wgsl/face_camera` a second function:

```wgsl
// world, an entity's world transform, turned about all axes through the entity's place, so that normal, the mesh's own at a
// vertex, points to the camera's place, or against the way an orthographic one looks, and the card's top, the mesh's +Y, or
// -Z where normal lies along Y, to the view's top. Of world's own turn nothing is left, and its scale stays. In a light's
// view the camera is the one the view serves. world itself where normal is zeros. It tests no flag.
//   let world = cog_face_camera_fully(cog_world(in.instance), in.normal);
fn cog_face_camera_fully(world: mat4x4f, normal: vec3f) -> mat4x4f
```

**A model's traits,** beside those above:

| Key | Value | Ticket |
|---|---|---|
| `mesh_lods` | an object of `errors`, `least_triangles`, `most_triangles_kept` and `least_area_kept`, any of them | [gltf: one struct for how models load, and how their levels are made, for one model too](https://github.com/dvoyni/cog/issues/2529) |
| `light_scale`, as before, now over the game's; `light_range_end`, `least_glass_cover`, `curve_rate` | a number of the field's range | [gltf: lamps with no range, clear glass, light's scale and curves, set for the game or one model](https://github.com/dvoyni/cog/issues/2530) |

**For Zig** nothing is new but the calls.

For fog. No version moves for it: scene's 2.0.0 is v0.3.0's own.

**The component,** in `cog/plugins/scene.h`, after `cog_camera`, with [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536):

```c
// How fog grows with distance.
typedef enum cog_fog_form {
    COG_FOG_SQUARED,       // what is near stays clear, and then it comes quickly
    COG_FOG_EXPONENTIAL,   // thick from the first step, and long in closing
    COG_FOG_LINEAR,        // as much with every metre, and all at twice half_distance, less start
} cog_fog_form;

// A component on a camera's entity: what it sees fades into color with distance. A camera without one has no fog. Every
// number means what it says, 0 among them, so one of all zeros is a camera with none: in code begin from
// scene_api->get_default_fog(). A number out of its range counts as the nearest in it, and one not finite as its default. A
// field that a prefab's file leaves out has the default, which is beside each. All may change at every frame: a shader is
// compiled for it only as a camera first has fog, and as thinning goes from 0 or to it.
typedef struct cog_fog {
    cog_fog_form form;         // COG_FOG_SQUARED
    float     half_distance;   // metres from the camera at which a thing is half hidden, above 0; 250. Of an orthographic
                               // camera, here and below, metres along its view from its own place
    float     start;           // metres from the camera before which there is no fog, 0 or more; 0
    float     most_cover;      // the most of a thing that fog covers, 0 to 1; 1, and 0 = no fog
    cog_color color;           // its alpha is not looked at; {188, 203, 220, 255}, a pale blue
    float     level;           // the height, in the world's Y, up to which fog is full; 0
    float     thinning;        // metres above level over which fog halves, 0 or more; 0 = the same at every height
    bool      keep_clear_color;   // the background takes no fog; false
} cog_fog;

COG_STATIC_ASSERT(sizeof(cog_fog) == 32 && offsetof(cog_fog, color) == 16 && offsetof(cog_fog, keep_clear_color) == 28,
                  "cog_fog's layout");
```

Its name in a file is `"cog_fog"`, with every field described, `form` by the names `"squared"`, `"exponential"` and `"linear"`. `level` and `thinning` are there from the first ticket and do nothing before [scene: fog by height](https://github.com/dvoyni/cog/issues/2539), as `keep_clear_color` does before [scene: the background takes the fog, in the forward pipeline and in a game's own](https://github.com/dvoyni/cog/issues/2537).

**In `cog_scene_pass`,** at its end, with [scene: the background takes the fog, in the forward pipeline and in a game's own](https://github.com/dvoyni/cog/issues/2537):

```c
    bool  fogs_background;    // where its camera has cog_fog, what the first colour target is cleared to takes the fog of
                              // the camera's far plane, over the camera's viewport. Nothing where that target is not
                              // cleared, where the fog has keep_clear_color, and in a pass with no camera
```

A pass's comment says too that it has its camera's fog, and that one with matrices of its own, or named `depth`, has none.

**In `cog_scene_api`,** at its end, after `material_set_struct_defaults`, with [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536):

```c
    cog_component (*fog_component)(void);              // cog_fog's, on a camera's entity
    COG_THREADSAFE cog_fog (*get_default_fog)(void);   // the defaults beside cog_fog's fields
```

**For shaders,** `cog:wgsl/fog`, which includes `cog:wgsl/scene`. `cog_fog` with [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), `cog_fog_get` and `cog_fog_mix` with [scene: sprites and texts in fog, and each blending fading in its own way](https://github.com/dvoyni/cog/issues/2538), `cog_fog_far` with [scene: fog by height](https://github.com/dvoyni/cog/issues/2539), and proved for a sky by [scene: a sky and a game's own shader in fog, by the docs' two shaders](https://github.com/dvoyni/cog/issues/2541):

```wgsl
// color, linear, in the fog of the pass's camera at world_position, its alpha as it was: color itself where there is no
// fog. Called last in the fragment stage, after the light and what glows.
fn cog_fog(color: vec4f, world_position: vec3f) -> vec4f

// How much fog there is at world_position, 0 to 1, and 0 where there is none. In either stage: in the vertex one, and
// passed on, it costs far less, and is right for what faces the camera and is small in the picture.
fn cog_fog_get(world_position: vec3f) -> f32

// color, linear, in so much fog, its alpha as it was, by how the material blends: to the fog's colour where it does not or
// by its alpha, to nothing where it adds and to white where it multiplies. In the fragment stage.
fn cog_fog_mix(color: vec4f, fog: f32) -> vec4f

// color, linear, in the fog of what stands at the camera's far plane that way, for a sky. direction is from the camera, in
// the world, of any length. Under an orthographic camera it is the fog straight ahead of it.
fn cog_fog_far(color: vec4f, direction: vec3f) -> vec4f
```

What `cog_fog_mix` gives of a colour `c` and fog `f`, `F` being the fog's colour:

| The material's `blend` | The colour | The flag |
|---|---|---|
| none, alpha | `mix(c.rgb, F, f)` | |
| premultiplied | `mix(c.rgb, F * c.a, f)` | `IS_BLENDED_PREMULTIPLIED` |
| add | `c.rgb * (1 - f)` | `IS_BLENDED_ADD` |
| multiply | `mix(c.rgb, vec3f(1), f)` | `IS_BLENDED_MULTIPLY` |

**`CogScene`** gains at its end, all with [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), zeros where the view has no fog:

```wgsl
    fog_start: f32,      // metres, at byte 188
    fog_color: vec3f,    // linear
    fog_most: f32,       // most_cover
    fog_rates: vec3f,    // linear's, exponential's and squared's, 0 but for the form there is
    fog_far: f32,        // the far plane, in the view's own units
    fog_above: f32,      // how far the camera is above level, over thinning
    fog_fall: f32,       // 1 over thinning; 0 = the same at every height
    fog_along: f32,      // 0 under a perspective camera; under an orthographic one the metres in one of the view's units
    fog_at_camera: f32,  // how thick it is at the camera's height, 0 to 1, of full
```

The last came with [scene: fog by height](https://github.com/dvoyni/cog/issues/2539). It is 240 bytes then, and `lights` stays at 256. A shader reads none of them by itself.

**Features and vars,** with [scene: `out_of_fog` and `NO_FOG`, things that take less fog or none](https://github.com/dvoyni/cog/issues/2540), terrain's with [terrain: land in fog](https://github.com/dvoyni/cog/issues/2542):

| Name | What | Of |
|---|---|---|
| `NO_FOG` | a feature: the material takes no fog | every shader over `cog:wgsl/fog` |
| `out_of_fog` | a var, an `f32`, 0 to 1: 0, the default, takes all the fog, 1 none | `lit`, `unlit` and terrain, the last field of `CogLitMaterial` and `CogGroundMaterial`, and in `unlit` a uniform of its own |

**Flags that scene gives,** beside those of [Scene](architecture.md#scene), Materials:

| Flag | Where | Ticket |
|---|---|---|
| `IS_FOGGED` | the pass's camera has `cog_fog`, its name is not `depth`, and the material has no `NO_FOG` | [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536) |
| `IS_FOGGED_BY_HEIGHT` | beside it, where `thinning` is above 0 | [scene: fog by height](https://github.com/dvoyni/cog/issues/2539) |
| `IS_BLENDED_PREMULTIPLIED`, `IS_BLENDED_ADD`, `IS_BLENDED_MULTIPLY` | beside `IS_FOGGED`, by the material's `blend` | [scene: sprites and texts in fog, and each blending fading in its own way](https://github.com/dvoyni/cog/issues/2538) |

**For Zig** nothing is new, an agent reaches `cog_fog` as any component, and there is no new metric.

### Build order

The tickets' blocking edges, each step once those it names are there. For prefabs and JSON, on the map's branch:

1. **The docs,** [prefab: the decisions in architecture.md, spec-v0.3.0.md and the Roadmap, done first](https://github.com/dvoyni/cog/issues/2157). JSON needs only the reader, which is on `main`: the exact `double`, [json: a `double` read exactly, and only its callers paying for it](https://github.com/dvoyni/cog/issues/2160), and the writer with the two modules moved, [json: the writer public beside the reader, and localization and MCP reading and writing by them](https://github.com/dvoyni/cog/issues/2159), beside each other.
2. **With the docs alone,** in any order: a loader's wait, [core: a loader called again once the resources it waits for are made or have failed](https://github.com/dvoyni/cog/issues/2161); several components at once, [ecs: several components added to entities at once, moved in memory once](https://github.com/dvoyni/cog/issues/2162); and components described, [ecs: a component's fields described by a table, its default value, and fields only for tools](https://github.com/dvoyni/cog/issues/2164).
3. **Once several components go at once:** scene's first update, [scene: a new entity's first update made cheaper, its nodes merged in order and linked by one look](https://github.com/dvoyni/cog/issues/2163).
4. **Once components are described,** side by side: cog's own, [scene, ui: their components registered with their plugins, and described](https://github.com/dvoyni/cog/issues/2165), and a prefab made and asked, [ecs: a prefab recorded with a command buffer of no world, closed, and asked for its entities](https://github.com/dvoyni/cog/issues/2166).
5. **Copies,** [ecs: copies of a prefab put into a world by one command](https://github.com/dvoyni/cog/issues/2167), once a prefab can be made. Then side by side:
   - parts, and one prefab in another: [ecs: a part of a prefab copied alone, parts' ids given back, and one prefab recorded into another](https://github.com/dvoyni/cog/issues/2168);
   - strings, once cog's components are described too: [ecs: a component's strings, one kept until the game exits or one the entity's own](https://github.com/dvoyni/cog/issues/2169); then an input's: [ui: an input holds what is typed, and ui makes its laid-out text](https://github.com/dvoyni/cog/issues/2171);
   - the spawn time, the same: [ecs, scene: the time a component came onto its entity, and a copy's animation starting then](https://github.com/dvoyni/cog/issues/2170);
   - loading ahead: [ecs: prefabs loaded ahead, with those they name, and a copy of one not loaded](https://github.com/dvoyni/cog/issues/2172).
6. **The file,** once the exact `double`, cog's own descriptions and loading ahead are there: its plain values, [prefab file: `*.prefab.json` loaded, its entities, their components' plain values and their references](https://github.com/dvoyni/cog/issues/2173); then side by side resources and strings, [prefab file: resources and prefabs by their ids, strings, and a label's words written in place](https://github.com/dvoyni/cog/issues/2174), once strings are there, and another prefab copied in, [prefab file: another prefab copied in, and its parts changed by name](https://github.com/dvoyni/cog/issues/2175), once a loader waits and parts are copied; then what is warned of, [prefab file: what a changed game or model breaks is warned of and skipped](https://github.com/dvoyni/cog/issues/2176).
7. **Writing one,** [prefab: `cog_prefab_serialize`, a prefab's JSON as a string](https://github.com/dvoyni/cog/issues/2177), once the writer, parts and the file's resources are there.
8. **Shown and measured,** last of all: the example, [prefab: the `prefabs` example, and the checklist's items](https://github.com/dvoyni/cog/issues/2178); the benchmark and the weight, [prefab: `bench-prefabs`, and what prefabs, described fields and their files weigh on the web](https://github.com/dvoyni/cog/issues/2179); and Zig, [zig: a component described from its struct, `instantiatePrefab`, and Pop's discs from a prefab's file](https://github.com/dvoyni/cog/issues/2180), which needs only the file's resources.

For glTF, after prefabs, since its loader makes them, on the map's branch:

1. **The docs,** [gltf: the decisions in architecture.md, spec-v0.3.0.md and the Roadmap, done first](https://github.com/dvoyni/cog/issues/2213).
2. **With the docs alone,** in any order:
   - scene: [scene: `lit` with emissive and occlusion textures and a normal scale, a texture not set costing nothing](https://github.com/dvoyni/cog/issues/2214), [scene: metals reflect a sky, a horizon and a ground until environment light comes](https://github.com/dvoyni/cog/issues/2216) and [scene: `cog_tint`, a colour of an entity's own on `lit` and `unlit`](https://github.com/dvoyni/cog/issues/2218);
   - core and gfx: [core: a loader's work done in pieces, and the progress that counts them](https://github.com/dvoyni/cog/issues/2219) and [gfx: what background work made is uploaded within the frame's background budget](https://github.com/dvoyni/cog/issues/2220);
   - the loader's first form, with its calls, its header and its vendored code's place: [gltf: a `.glb` or a `.gltf` of one mesh loaded as a prefab, by a call of its own](https://github.com/dvoyni/cog/issues/2222);
   - and, with no decision of these docs in it, [scene: a mirrored mesh shows its inside, its faces culled and lit the wrong way round](https://github.com/dvoyni/cog/issues/2197).
3. **Once `lit` has its variants by textures:** [scene: an alpha cutoff on a material, paid for by those that set one](https://github.com/dvoyni/cog/issues/2215) and [scene, gfx: a failed image draws as its slot's default, mirrored samplers, and `*.jpeg`](https://github.com/dvoyni/cog/issues/2217), side by side. Once uploads share the budget: [gfx: images decoded within a limit of memory, the game's to set](https://github.com/dvoyni/cog/issues/2221).
4. **Once a file of one mesh loads,** side by side: [gltf: a mesh with the file's vertices exactly, every attribute, index and kind of triangles](https://github.com/dvoyni/cog/issues/2223) and [gltf: a file's tree, its root, scenes and names](https://github.com/dvoyni/cog/issues/2224). And materials, once `lit` has its cutoff too: [gltf: a file's materials on `lit` and `unlit`](https://github.com/dvoyni/cog/issues/2225).
5. **Once there are materials and failed images have their defaults:** [gltf: a model's images, beside the file or inside it, colour or data](https://github.com/dvoyni/cog/issues/2227). **Once there is a tree:** [gltf: an artist's custom property made the component it names](https://github.com/dvoyni/cog/issues/2232), then [gltf: a file's lights, as bright as in Blender, and the cameras an artist marks](https://github.com/dvoyni/cog/issues/2234).
6. **Once there are images,** side by side: [gltf: a model's material on a shader of the game's own, by its traits](https://github.com/dvoyni/cog/issues/2235) and [cogtool: the traits a folder of models lacks, written beside their images](https://github.com/dvoyni/cog/issues/2237); and, with every attribute read too, [gltf: a moved texture and a second UV set, applied to the mesh's UVs](https://github.com/dvoyni/cog/issues/2228) and [gltf: tangents made for a mesh with a normal map and none of its own](https://github.com/dvoyni/cog/issues/2229), then [gltf: a file packed by meshopt read, always](https://github.com/dvoyni/cog/issues/2230), once tangents have brought meshoptimizer.
7. **Once all it reads is there:** [gltf: what a broken file or one asking for more gets, and `fuzz-gltf`](https://github.com/dvoyni/cog/issues/2231); and [gltf: a large file loaded in pieces](https://github.com/dvoyni/cog/issues/2236), once core runs a loader's work in pieces.
8. **Shown and measured,** last:
   - [gltf: Khronos' sample models fetched by a script, and `check-models` loading them all](https://github.com/dvoyni/cog/issues/2238) and [gltf: the `models` example, a small level of cog's own, and the checklist's items](https://github.com/dvoyni/cog/issues/2239);
   - [gltf: Khronos' models compared by eye with their screenshots](https://github.com/dvoyni/cog/issues/2240), once both are there, metals reflect and mirrored meshes are right;
   - [gltf: an export from Blender checked, and its light beside Blender's own](https://github.com/dvoyni/cog/issues/2241), once lights and mirrored meshes are;
   - [gltf: what a large level takes to load, and what models weigh on the web](https://github.com/dvoyni/cog/issues/2242), once the example, the images' limit and broken files are.

For a world's save, after prefabs, whose code it shares, on a branch of its own, each step once the one before is there:

1. **The docs,** [save: the decisions in architecture.md, spec-v0.3.0.md and the Roadmap, done first](https://github.com/dvoyni/cog/issues/2269).
2. **What a module derived,** [ecs, scene, ui: a module tells which components it put on an entity itself](https://github.com/dvoyni/cog/issues/2270), without which a save of an interface loads wrongly.
3. **Writing,** [save: a world, or some of its entities with all below them, written as JSON](https://github.com/dvoyni/cog/issues/2271).
4. **Reading,** [save: a world's JSON read straight into a command buffer](https://github.com/dvoyni/cog/issues/2272).
5. **Shown and measured,** [save: a quick save and load in the `prefabs` example, from Zig too, and what they weigh](https://github.com/dvoyni/cog/issues/2273).

For an agent's tools over a world, after a world's save, whose code they share, on a branch of its own:

1. **The docs,** [mcp: the world tools' decisions in architecture.md, spec-v0.3.0.md and the Roadmap, done first](https://github.com/dvoyni/cog/issues/2277).
2. **With the docs alone,** side by side: what a tool takes, [mcp: a tool that takes a JSON object of any keys, and a list of strings](https://github.com/dvoyni/cog/issues/2278), and what ecs gives, [ecs: the worlds listed, and one component written as JSON](https://github.com/dvoyni/cog/issues/2279).
3. **Looking,** once both are there, [mcp: an agent looks at a game's worlds, entities and values](https://github.com/dvoyni/cog/issues/2280).
4. **Changing,** and what is shown by hand, [mcp: an agent changes, creates and destroys entities, and does so in `wickwalk`](https://github.com/dvoyni/cog/issues/2281).

For skeletal animation, on the map's branch:

1. **The docs,** [skeletal: the decisions in architecture.md, spec-v0.3.0.md and the Roadmap, done first](https://github.com/dvoyni/cog/issues/2301).
2. **With the docs alone,** side by side: [core: hooks between plugins, triggered by one and subscribed to by any](https://github.com/dvoyni/cog/issues/2302), [scene: a box of an entity's own, `cog_local_bounds`, in place of its mesh's](https://github.com/dvoyni/cog/issues/2303) and [skeletal_anim: a skeleton made in code, and where its joints are](https://github.com/dvoyni/cog/issues/2307).
3. **scene:** once there are hooks, [scene: a hook in its update and one at each view's draw](https://github.com/dvoyni/cog/issues/2304), then [scene: a mesh bent by joints' matrices, in `lit`, in `unlit` and in a game's own shader](https://github.com/dvoyni/cog/issues/2305), then [gfx, scene: a game's own shader draws the meshes of a model that have no joints](https://github.com/dvoyni/cog/issues/2306).
4. **What plays,** once there is a skeleton: [skeletal_anim: a motion made in code and played](https://github.com/dvoyni/cog/issues/2308); then side by side [skeletal_anim: motions faded from one to the next, and one that gives the body back](https://github.com/dvoyni/cog/issues/2309) and [skeletal_anim: a joint turned by the game](https://github.com/dvoyni/cog/issues/2312); and once there are fades, side by side [skeletal_anim: motions mixed by weights that keep step](https://github.com/dvoyni/cog/issues/2310) and [skeletal_anim: a motion on a part of the body](https://github.com/dvoyni/cog/issues/2311).
5. **Once scene has its hooks and there is a skeleton:** [skeletal_anim: a thing hung on a joint, by `cog_joint_bind`](https://github.com/dvoyni/cog/issues/2313); and once a mesh is bent, [skeletal_anim: a skinned mesh drawn in its character's pose](https://github.com/dvoyni/cog/issues/2314).
6. **Once a skinned mesh is drawn in its pose and motions play,** side by side: [skeletal_anim: a motion or a skin of another skeleton, matched by the joints' names](https://github.com/dvoyni/cog/issues/2315) and [skeletal_anim: a crowd posed across the workers, and what the profiler tells of it](https://github.com/dvoyni/cog/issues/2317); and once mixes, body parts, turns and `cog_local_bounds` are there too, [skeletal_anim: a character's box follows what it plays](https://github.com/dvoyni/cog/issues/2316).
7. **The loader:** once a skinned mesh is drawn, [gltf: a file's skeletons and skins, its character standing in its rest pose](https://github.com/dvoyni/cog/issues/2318); then side by side [gltf: what an artist hung on a bone, hung on its joint](https://github.com/dvoyni/cog/issues/2319), once things hang on joints, and [gltf: a file's clips as motions, had by their names](https://github.com/dvoyni/cog/issues/2320), once motions play; then side by side [gltf: a file loaded for its motions alone, by its traits](https://github.com/dvoyni/cog/issues/2321) and [gltf: clips that move plain nodes, a chest's lid and a figure of rigid parts](https://github.com/dvoyni/cog/issues/2322), the second once things hang on joints.
8. **Shown and measured,** last:
   - [skeletal_anim: the `characters` example, the checklist's items and Zig's passage](https://github.com/dvoyni/cog/issues/2323), once all but another skeleton's motions and `motions_only` is there;
   - [skeletal_anim: Khronos' clips played on the pages of `examples/models`, and compared by eye](https://github.com/dvoyni/cog/issues/2324), once boxes and plain nodes are;
   - [skeletal_anim: the free packs gone through once, and a clip compared with Blender](https://github.com/dvoyni/cog/issues/2325), once boxes, another skeleton's motions, what hangs on a bone, `motions_only` and plain nodes are;
   - [skeletal_anim: `bench-characters`, and what skeletal animation weighs on the web](https://github.com/dvoyni/cog/issues/2326), once boxes, the crowd, what hangs on a bone, `motions_only` and plain nodes are.

For terrain, on the map's branch:

1. **The docs,** [terrain: the decisions in architecture.md, spec-v0.3.0.md and the Roadmap, done first](https://github.com/dvoyni/cog/issues/2349).
2. **With the docs alone,** side by side:
   - gfx: [gfx: one texture array made from several image files](https://github.com/dvoyni/cog/issues/2350), then [gfx: a cubemap made from six image files](https://github.com/dvoyni/cog/issues/2351); [gfx: a shader's reflection gives the fields of its uniform structs](https://github.com/dvoyni/cog/issues/2352); and [gfx: which flags a shader's source tests, and its source kept for variants](https://github.com/dvoyni/cog/issues/2353);
   - scene: [scene: a light that does not reach a point costs nothing there](https://github.com/dvoyni/cog/issues/2360), [scene: detail, how large a thing stands on the screen, and one control for it](https://github.com/dvoyni/cog/issues/2361) and [scene: an entity drawn several times in a view, each with a number of its own](https://github.com/dvoyni/cog/issues/2362);
   - the decoders: [decoder: a PNG unpacked on the web without the browser's image decoder](https://github.com/dvoyni/cog/issues/2364);
   - terrain: [terrain: a terrain made in code, and the ground asked for at any point](https://github.com/dvoyni/cog/issues/2365).
3. **Materials,** once a shader tells its flags and its fields: [scene: variants for every shader, in place of lit's and unlit's own table](https://github.com/dvoyni/cog/issues/2354), then [scene: a material's features, from code](https://github.com/dvoyni/cog/issues/2355); and [scene: a material's vars, set from code by their names in the shader](https://github.com/dvoyni/cog/issues/2356); then [scene: a material's file, its shader, features, vars and state](https://github.com/dvoyni/cog/issues/2357), once both are there; then [scene: textures and samplers in a material's file](https://github.com/dvoyni/cog/issues/2358), once there are cubemaps too; then [gltf: a material's keys in a model's traits, or the name of a material's file](https://github.com/dvoyni/cog/issues/2359).
4. **Once there are variants and drawings:** [scene: textures, buffers and flags that a plugin gives an entity as it is drawn](https://github.com/dvoyni/cog/issues/2363). **Once there is a terrain:** [terrain: a terrain's file, and its heights from .r16](https://github.com/dvoyni/cog/issues/2366).
5. **The picture,** once a plugin gives bindings and there is a terrain: [terrain: drawn in patches, all of them in full detail](https://github.com/dvoyni/cog/issues/2367); then side by side [terrain: smooth light, by normals worked out from the heights](https://github.com/dvoyni/cog/issues/2368) and [terrain: simpler with distance, with no crack and no popping](https://github.com/dvoyni/cog/issues/2369), the second once there is the measure of detail; then [terrain: patches out of view left out, and what the profiler tells of it](https://github.com/dvoyni/cog/issues/2370), once there are levels.
6. **Once there are normals:** [terrain: neighbours, no line in the light where two terrains meet](https://github.com/dvoyni/cog/issues/2372); and [terrain: holes](https://github.com/dvoyni/cog/issues/2371), once there is a terrain's file too.
7. **Once patches are culled and there are holes,** side by side: [terrain: a ray against the ground](https://github.com/dvoyni/cog/issues/2373); and [terrain: heights and holes changed while the game runs](https://github.com/dvoyni/cog/issues/2374), once there are neighbours too.
8. **Grounds,** once there are a material's textures, the exact PNG, a terrain's file and normals: [terrain: painted with up to 4 grounds by a splat map](https://github.com/dvoyni/cog/issues/2375); then side by side [terrain: 8 grounds, and one colour picture for far away](https://github.com/dvoyni/cog/issues/2376) and [terrain: grounds blended by height, and their repeats hidden](https://github.com/dvoyni/cog/issues/2377); then [terrain: rock on steep slopes not stretched](https://github.com/dvoyni/cog/issues/2378), once grounds blend by height; [terrain: a shader of the game's own](https://github.com/dvoyni/cog/issues/2379), once both are there; and [terrain: grounds repainted while the game runs](https://github.com/dvoyni/cog/issues/2380), once heights change and there are 8 grounds.
9. **`cogtool`,** once there are a terrain's file and holes: [cogtool: a landscape's heights cut into terrains](https://github.com/dvoyni/cog/issues/2381); then [cogtool: a landscape's splat maps and colour picture cut too](https://github.com/dvoyni/cog/issues/2382), once there are 8 grounds.
10. **Shown and measured,** last:
    - [terrain: an example, a small island to walk, dig and paint](https://github.com/dvoyni/cog/issues/2383), once rays, steep ground, repainting and `cut-landscape` whole are there;
    - [terrain: a benchmark of 4 × 4 km, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2384), once lights out of range, rays, changes, 8 grounds and steep ground are;
    - [terrain: checks by eye, its weight on the web, and the owner's phone](https://github.com/dvoyni/cog/issues/2385), once those two, a game's own shader and a model's keys are.

For morph targets, on the map's branch, after terrain, whose variants and drawings it stands beside:

1. **The rename,** [mesh_anim: `skeletal_anim` renamed](https://github.com/dvoyni/cog/issues/2398), then **the docs,** [morph: the decisions in architecture.md, spec-v0.3.0.md and the Roadmap](https://github.com/dvoyni/cog/issues/2399).
2. **scene's mesh,** [scene: a mesh that tells its shader a flag and carries another module's data](https://github.com/dvoyni/cog/issues/2400); then side by side [mesh_anim: a mesh with targets made in code](https://github.com/dvoyni/cog/issues/2401) and scene's moved vertices, [scene: `cog_morph`, a mesh drawn from vertices already moved, in lit, in unlit and in a game's own shader](https://github.com/dvoyni/cog/issues/2402).
3. **Weights,** [mesh_anim: a target's weight set by the game, by name, for all of a character's meshes](https://github.com/dvoyni/cog/issues/2403), once a mesh has targets.
4. **Once a target has a weight,** side by side: the picture, [mesh_anim: a mesh drawn in its moved shape, by a dispatch once a frame](https://github.com/dvoyni/cog/issues/2404), once scene draws moved vertices too; boxes, [mesh_anim: a mesh's box grows with its weights](https://github.com/dvoyni/cog/issues/2407); and motions, [mesh_anim: a motion that moves targets, and the game's weight over it](https://github.com/dvoyni/cog/issues/2408).
5. **Once a mesh is drawn moved,** side by side: [mesh_anim: more moved vertices than a frame takes, and what the profiler tells of them](https://github.com/dvoyni/cog/issues/2405) and [mesh_anim: a skinned mesh moved by its targets, then bent by its joints](https://github.com/dvoyni/cog/issues/2406).
6. **Once a motion moves targets:** [mesh_anim: a face played over a body, by `COG_BODY_PART_MORPHS`](https://github.com/dvoyni/cog/issues/2409); then [mesh_anim: the box of a character whose motion moves its targets](https://github.com/dvoyni/cog/issues/2410), once boxes grow too.
7. **The loader:** once a mesh with targets is made in code, [gltf: a file's targets, their names and their default weights](https://github.com/dvoyni/cog/issues/2411); then, once motions move targets, [gltf: a clip's weights as tracks of its motion](https://github.com/dvoyni/cog/issues/2413); then [gltf: clips that move targets alone, on a model with no skeleton](https://github.com/dvoyni/cog/issues/2414).
8. **Shown and measured,** last:
   - [mesh_anim: the `faces` example, the checklist's items and Zig's passage](https://github.com/dvoyni/cog/issues/2416), once a skinned mesh is moved, boxes grow, a face plays over a body and clips are read;
   - [gltf: Khronos' samples with targets on `examples/models`' pages, compared by eye](https://github.com/dvoyni/cog/issues/2417), once a mesh is drawn moved and clips move targets alone;
   - [gltf: the real files with targets gone through once, and a face compared with Blender](https://github.com/dvoyni/cog/issues/2418), once a skinned mesh is moved, motions' boxes, a file's targets and clips of targets alone are there;
   - [mesh_anim: `bench-faces`, what targets cost the GPU, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2419), once the limit, the metrics and a skinned mesh are;
   - [mesh_anim: what weights and boxes cost the processor, in `bench-characters`](https://github.com/dvoyni/cog/issues/2420), once motions' boxes and a file's targets are;
   - [mesh_anim: what morph targets weigh on the web, and the owner's phone](https://github.com/dvoyni/cog/issues/2421), after all of those.

For levels of detail, on the map's branch, after morph targets:

1. **The docs,** [lod: the decisions in architecture.md, spec-v0.3.0.md and the Roadmap](https://github.com/dvoyni/cog/issues/2450).
2. **With the docs alone,** side by side: the lists, [scene: `cog_mesh_lods`, a list of meshes that an entity holds in place of its mesh](https://github.com/dvoyni/cog/issues/2451); cards, [scene: a card turned to the camera, by `FACE_CAMERA`](https://github.com/dvoyni/cog/issues/2461); the metric, [gfx: `cog.gfx.triangles`, how many were drawn](https://github.com/dvoyni/cog/issues/2462); and [mesh_anim: targets that move less than a pixel are not moved](https://github.com/dvoyni/cog/issues/2464). Beside them, outside the map, [scene: each look found once a frame, however many kinds of mesh and material a scene mixes](https://github.com/dvoyni/cog/issues/2442).
3. **Once there is a list:** [scene: each view draws the level for how large a thing stands in it](https://github.com/dvoyni/cog/issues/2452), once a frame finds each look once too; and [scene: meshes that share one pair of buffers](https://github.com/dvoyni/cog/issues/2465).
4. **Once a view picks,** side by side: [scene: `cog_material_lods`, a level with a material of its own](https://github.com/dvoyni/cog/issues/2453); [scene: what stands under a pixel large is not drawn, and how a game says otherwise](https://github.com/dvoyni/cog/issues/2454), then [scene: no flicker where levels switch at once](https://github.com/dvoyni/cog/issues/2455); and [gltf: an artist's own levels, told by their objects' names](https://github.com/dvoyni/cog/issues/2470).
5. **The fade,** [scene: one level fades into the next, in lit and in unlit](https://github.com/dvoyni/cog/issues/2456), once what switches does not flicker.
6. **Once it fades,** side by side: [scene: a shadow's pass takes its camera's level, or the simplest](https://github.com/dvoyni/cog/issues/2457), [scene: a fade whose shader is not ready, and a shader that does not fade](https://github.com/dvoyni/cog/issues/2458), [scene: what becomes too small fades out](https://github.com/dvoyni/cog/issues/2459), [scene: a plugin's own drawings of a thing that fades](https://github.com/dvoyni/cog/issues/2460) and [mesh_anim: characters and faces drawn at the level each view shows](https://github.com/dvoyni/cog/issues/2463).
7. **Levels cog makes:** [lod: `cog_mesh_lods_make`, levels made for a mesh built in code](https://github.com/dvoyni/cog/issues/2466), once meshes share buffers; then [gltf: a model's meshes get simpler levels as it loads](https://github.com/dvoyni/cog/issues/2467), once a view picks; then, once characters are drawn by level, [gltf: simpler levels for skinned meshes](https://github.com/dvoyni/cog/issues/2468) and [mesh_anim: simpler levels for meshes with targets](https://github.com/dvoyni/cog/issues/2469) side by side.
8. **An artist's:** [gltf: an artist's level of several parts, and a card in their place](https://github.com/dvoyni/cog/issues/2471), once materials have lists and cards turn; then [gltf: `lod_pixels`, and an artist's level with a skin of its own](https://github.com/dvoyni/cog/issues/2472), once characters are drawn by level.
9. **Shown and measured,** last:
   - [lod: the `lods` example, the checklist's items and Zig's passage](https://github.com/dvoyni/cog/issues/2473), once shadows, shaders that are not ready, what fades out, cards, skinned levels and an artist's are there;
   - [lod: `bench-lods`, what levels save and cost, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2474), once shadows, shaders that are not ready, what fades out, the metric, and skinned levels and those with targets are;
   - [gltf: the real files gone through once with levels, and Khronos' samples again](https://github.com/dvoyni/cog/issues/2475), once levels with targets and an artist's are;
   - [lod: levels measured on the owner's phone](https://github.com/dvoyni/cog/issues/2476), after the benchmark;
   - [lod: what levels weigh on the web, and the owner's look at them](https://github.com/dvoyni/cog/issues/2477), after all of those.

For shadows, on the map's branch, after levels of detail:

1. **The docs,** [shadows: the decisions in architecture.md, spec-v0.3.0.md and the Roadmap](https://github.com/dvoyni/cog/issues/2494); and beside them [scene: a point outside a spot light's cone is skipped](https://github.com/dvoyni/cog/issues/2495), which stands by itself.
2. **With the docs alone,** side by side: [scene: the pass `depth`, in lit, in unlit and in a shader of the game's own](https://github.com/dvoyni/cog/issues/2496) and [scene: a shadowed variant of each shader, and shadows linked apart](https://github.com/dvoyni/cog/issues/2497).
3. **The first shadow,** [scene: the sun casts shadows, by one map](https://github.com/dvoyni/cog/issues/2498), once both are there.
4. **Once the sun casts,** side by side: [scene: `cog_shadow_settings`, a game's shadows set and read](https://github.com/dvoyni/cog/issues/2499) and [scene: `cog_no_shadow`, a thing that casts none](https://github.com/dvoyni/cog/issues/2500).
5. **Once there are settings,** side by side: [scene: cascades, sharp shadows near and coarse ones far off](https://github.com/dvoyni/cog/issues/2501), [scene: the level of detail that casts, and a smallest size for shadows](https://github.com/dvoyni/cog/issues/2507) and [scene: spot lights cast shadows](https://github.com/dvoyni/cog/issues/2508).
6. **Once there are cascades,** side by side: [scene: each cascade draws only what can darken its slice](https://github.com/dvoyni/cog/issues/2502), [scene: shadows under an orthographic camera](https://github.com/dvoyni/cog/issues/2503), [scene: `cog_camera_shadows`, and a scene of several cameras](https://github.com/dvoyni/cog/issues/2504) and [scene: more than one sun casts](https://github.com/dvoyni/cog/issues/2505).
7. **Then:**
   - [terrain: land casts and receives shadows](https://github.com/dvoyni/cog/issues/2506), once a cascade draws only what it needs;
   - [scene: which spot lights cast, where more ask than may](https://github.com/dvoyni/cog/issues/2509), once cameras have their own and spot lights cast, and then [scene: shadow maps let go of, and settings changed while the game runs](https://github.com/dvoyni/cog/issues/2510), once several suns do too;
   - [scene: `draw_shadows` and `cog_shadow`, for a pipeline and a shader of the game's own](https://github.com/dvoyni/cog/issues/2511), once cameras have their own and spot lights cast.
8. **Maps kept,** [scene: a shadow map kept while nothing in it changes](https://github.com/dvoyni/cog/issues/2512), once cascades are cut, terrain casts, the level is a setting and maps are let go of.
9. **Shown and measured,** last:
   - [shadows: the `shadows` example, the checklist's items and Zig's passage](https://github.com/dvoyni/cog/issues/2513), once terrain, levels, the choice of spot lights and `draw_shadows` are there;
   - [shadows: `bench-shadows`, what they cost, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2514), once orthographic cameras have shadows and maps are kept;
   - [shadows: measured on the owner's phone](https://github.com/dvoyni/cog/issues/2515), after the benchmark;
   - [shadows: what they weigh on the web, and the owner's look at them](https://github.com/dvoyni/cog/issues/2516), after all of those and `cog_no_shadow`.

For settings, after shadows:

1. **The docs,** [settings: the decisions in architecture.md, spec-v0.3.0.md and AGENTS.md, done first](https://github.com/dvoyni/cog/issues/2526).
2. **With the docs alone,** side by side: [scene: levels of detail set by one struct, which can be read back](https://github.com/dvoyni/cog/issues/2527); [scene, mesh_anim: how the levels cog makes of a mesh are made, chosen by the game](https://github.com/dvoyni/cog/issues/2528); [terrain: how fine land is drawn and where its colour picture begins, set by the game](https://github.com/dvoyni/cog/issues/2531); [terrain: how sharply grounds meet, and from which sides they are laid, as vars of the material](https://github.com/dvoyni/cog/issues/2532); [mesh_anim: how the boxes of moving characters are made, and which morph targets are too small to show, set by the game](https://github.com/dvoyni/cog/issues/2533); and [scene: a card that faces the camera fully, from above and below too](https://github.com/dvoyni/cog/issues/2534).
3. **Once how levels are made can be given:** [gltf: one struct for how models load, and how their levels are made, for one model too](https://github.com/dvoyni/cog/issues/2529), then [gltf: lamps with no range, clear glass, light's scale and curves, set for the game or one model](https://github.com/dvoyni/cog/issues/2530).

For fog, on the map's branch, after settings:

1. **The docs,** [fog: the decisions in architecture.md, spec-v0.3.0.md and the Roadmap](https://github.com/dvoyni/cog/issues/2535).
2. **The first fog,** [scene: a camera's fog, over lit and unlit](https://github.com/dvoyni/cog/issues/2536), with the docs alone.
3. **Once there is fog,** side by side: [scene: the background takes the fog, in the forward pipeline and in a game's own](https://github.com/dvoyni/cog/issues/2537) and [scene: sprites and texts in fog, and each blending fading in its own way](https://github.com/dvoyni/cog/issues/2538).
4. **Then,** side by side: [scene: fog by height](https://github.com/dvoyni/cog/issues/2539), once the background and the blendings are there, and [scene: `out_of_fog` and `NO_FOG`, things that take less fog or none](https://github.com/dvoyni/cog/issues/2540), once sprites and texts are.
5. **Once there is height and a thing can take less,** side by side: [scene: a sky and a game's own shader in fog, by the docs' two shaders](https://github.com/dvoyni/cog/issues/2541) and [terrain: land in fog](https://github.com/dvoyni/cog/issues/2542).
6. **Once land takes it,** side by side: [terrain: the example's `Fog` button, haze, mist and none, and the fog under the sea](https://github.com/dvoyni/cog/issues/2543) and [fog: rows in `bench-terrain`, what it costs, natively, on the web and on Android](https://github.com/dvoyni/cog/issues/2544).
7. **Last,** [fog: on the owner's phone, its weight on the web, and the owner's look](https://github.com/dvoyni/cog/issues/2545), after all of those.

### The proof

What proves each part, beside its tests. For prefabs:

- **The example,** `examples/prefabs`, small and in 2D, run with the others on every platform:
  - turrets from `turret.prefab.json`, a base, a barrel and a label, a click placing a copy with its transform given in the call;
  - bullets, which a turret's component names by their prefab, loaded ahead by `prefabs_load` and copied as it fires;
  - a tower whose file holds two turrets, one barrel recoloured;
  - a key that puts in 1000 copies at once, and another that writes a prefab made in code out by `cog_prefab_serialize`.
- **The benchmark,** `bench/prefabs/`, `zig build bench-prefabs`, run by hand outside the suite: 1000 copies of 50 entities and one of 5000, natively, and on the web with `-Dtarget=wasm32-wasi`. For the 1000, the aims and, as built, the least of several runs:

  | | Native | Web |
  |---|---|---|
  | Copies recorded and drained | about 0.5 ms: 0.42 | about 0.7 ms: 0.63 |
  | scene's first update after | about 5 ms: 4.1 | about 8 ms: 8.2 |

  They are aims and no test.
- **The weight on the web,** measured as built, part by part, in [Prefabs](architecture.md#prefabs): 14.4 KB in gzip for a game with scene and ui and no prefab's file, 6.9 more with their loader, and 3.2 more with `cog_prefab_serialize`. It has no limit, being core, and is kept small.
- **`wickwalk`** stays as it is. Prefabs in a real game are the small 3D one's, [cog: v0.3.0 proved, a small 3D game and a 3D benchmark](https://github.com/dvoyni/cog/issues/2126).

For glTF:

- **Khronos' sample models,** all 157 at one commit, fetched by a script, never committed, and loaded by `zig build check-models` by hand. Each is compared once by eye with its own picture, and those that look different are listed with why.
- **The example,** `examples/models`, a small level of cog's own, run with the others on every platform: a sun, a lamp, a camera marked for the game, spawn points by a custom property, a material on a shader of its own by the traits, a click placing a tinted copy, and the loading's progress. On a desktop the arrow keys page through Khronos' models, where they were fetched, each beside its picture.
- **An export from Blender,** made once by a script, checked, and its light compared with Blender's own render.
- **Broken files:** an hour of `zig build fuzz-gltf`.
- **Speed on the web,** once, with the research's level of 54 MB: ready no later than 0.9 to 1.1 s, and no frame held longer than 20 ms. As built it is short of both, 1.7 s and 30 to 38 ms, as [Models](architecture.md#models) has it, and the owner took it so: a game may raise the background budget behind its loading screen. No benchmark is kept: a 3D one comes with [cog: v0.3.0 proved, a small 3D game and a 3D benchmark](https://github.com/dvoyni/cog/issues/2126).
- **The weight on the web,** measured as built, part by part, in [Models](architecture.md#models): 28.4 KB in gzip for a game that registers the loader, before skeletons and clips, and nothing for one that does not, but the 1.4 `lit` grew by. It has no limit.

For a world's save:

- **The example,** `examples/prefabs`: a key writes its world into a file in its save folder, with a count of its own beside it, and another empties the world and loads it. Something is left out by a tag, and a save cut off is refused with the world as it was. The checklist has the item, and a game in Zig does the same.
- **The cost,** measured once as built and written into [A world's save](architecture.md#a-worlds-save): the time to write and to read 1000 and 10 000 entities, natively and on the web, and what each call adds to a web game, in gzip too. As built 10 000 are 2.45 MB, written in 9.7 ms and read in 12 natively, and in 17 and 21 on the web, and the two calls add 6.4 KB in gzip to a game with every builtin. They are no test and no limit.

For an agent's tools over a world:

- **`wickwalk`** describes its five components, and by hand a real agent, in the game built with `-Dmcp`, finds its lanterns, changes a value, puts in a prefab, of a file written for the check, and destroys a thing.
- **The guide,** `docs/mcp.md`, shows how to describe a component so that an agent sees it.
- **The weight** of MCP in a game, measured again as built, in [What a game without it carries](architecture.md#what-a-game-without-it-carries). It has no limit.

For skeletal animation:

- **The example,** `examples/characters`, its files small, cog's own and written by a script beside it, a figure of boxes of some 15 joints, a sword and a chest, run with the others on every platform:
  - from standing to a walk to a run by a slider, a mix in step;
  - a click makes it shoot from the spine up while its legs run on;
  - its head turns to the pointer, and the sword stays in its hand;
  - a click on the chest opens and shuts it;
  - a key or a button brings a crowd, 100 on phones and the web and 1000 on a desktop.
- **Khronos' samples** that have clips, 28 of them, play on the pages of `examples/models`, one clip at a time, Space for the next, each compared once by eye with its picture.
- **Real files,** once, by hand, none committed: the free packs' 156 files with skins and 62 with clips alone, loaded and played, each warning and each broken pose looked into; and a clip exported from Blender, its joints within 1 mm of where Blender has them.
- **The benchmark,** `bench/characters/`, `zig build bench-characters`, run by hand outside the suite, natively and on the web with `-Dtarget=wasm32-wasi`. `mesh_anim`'s time in a frame, on one thread:

  | | At most |
  |---|---|
  | 1000 characters of 50 joints in view, each playing one motion, on the owner's desktop | 1.5 ms |
  | 100 on the web, in Chromium on the same | 0.3 ms |
  | the same out of view, or standing still | next to nothing |

  It prints too, with no limit set, 1000 that each hold a sword, 1000 windmills, 1000 shut chests, which write nothing, and a motion's first play, where its box is made. What is well over goes back to the owner. What it gave is in [What skeletal animation costs](architecture.md#what-skeletal-animation-costs): both crowds are within the limits.
- **The weight on the web,** measured as built, part by part in gzip, into [What skeletal animation costs](architecture.md#what-skeletal-animation-costs). It has no limit.
- **By hand,** a section of the checklist, the example's steps with what should appear, for each system and browser. The Android phone's has the crowd of 100 with profiling on, to hold 60 frames a second, and the pose's time written down: no phone has been measured, and that item is the owner's to run.
- **Zig** gets a short passage in its guide that plays a motion, and Pop stays as it is.

For terrain:

- **The example,** `examples/terrain`, an island of 512 × 512 m, 257 heights a side 2 m apart, cut into 2 × 2 terrains by `cogtool cut-landscape` as it is built, its heights, splat maps and six grounds written by a script beside it, some 300 KB, nothing downloaded; run with the others on every platform:
  - it is walked or flown over, by touch too;
  - a click digs a crater and another button paints a path, both across the edges;
  - a hole leads into a cave made of a mesh, and trees and stones stand on the ground by `get_points`;
  - summer turns to winter by another material, `TRIPLANAR` and `HIDE_REPEATS` are switched, and two sliders set the detail and where the colour picture begins.
- **The benchmark,** `bench/terrain/`, `zig build bench-terrain`, run by hand outside the suite, natively, on the web with `-Dtarget=wasm32-wasi` and on an Android device: 4 × 4 km with a height every metre, made in code, from the air and from the ground. At 1080p under one sun with three maps a ground:

  | | At most |
  |---|---|
  | a whole frame with 4 grounds, on the small Radeon | 6 ms |
  | the same with 8 | 8 ms |
  | 4 and 8 grounds in Chromium on the same | 7 and 9 ms |
  | terrain's own work in a frame, one thread | 0.1 ms, 0.3 on the web |

  It prints too, with no limit set: 16 and 256 terrains in the place of one; `TRIPLANAR` and `HIDE_REPEATS`, each and both, on a cliff that fills the screen; 4 and 8 point lights; a change of 256 × 256 with its upload; 1000 points and 1000 rays; and 12 grounds loaded, from PNG and from KTX2. What is well over goes back to the owner. The numbers go into [What terrain costs](architecture.md#what-terrain-costs).
- **The owner's Android phone,** once, with 4 grounds and with 8. Where 4 do not hold 60 frames a second it goes back to the owner with what costs the most, before the map's build counts as done.
- **A real landscape,** once, by hand, none of it committed: an export from World Creator, cut and drawn with real rock and grass, looked at for seams, stretching, repeats and the lines where steep ground changes direction.
- **The weight on the web,** terrain's own part by part in gzip, with no limit; and what a 2D game gains from what gfx and scene learned, 10 KB at most over the whole map, which the owner raised from 1 KB once the first parts were measured, or it goes back to the owner.
- **What scene learned costs others nothing they would notice,** by `zig build bench-sprites` and `zig build bench-characters`, before and after.
- **By hand,** a section of the checklist, the example's steps with what should appear, for each system and browser, and one for Safari alone, a splat map read exactly where its fourth weight is 0. They are the owner's to run.
- **Zig** gets a short passage in its guide that makes a terrain, and Pop stays as it is. An agent gets no new tools, since ecs's show a terrain's entity.

For morph targets:

- **The example,** `examples/faces`, its model written by a script beside it, nothing downloaded: a rounded head on a joint at the neck, with teeth, brows and a hat as meshes of their own, and about ten targets; run with the others on every platform:
  - sliders for `Smile`, `JawOpen`, `Blink` and `Size`, each set once, on the character: the teeth follow the jaw, and the hat follows `Size`;
  - a clip, `Talk`, on `COG_BODY_PART_MORPHS`, over a nod of the neck;
  - a slider moved while it talks takes that target over, and a button lets it go again;
  - a flag beside it, made in code by `morph_mesh_create`, on a shader of the game's own that calls `cog_morph`.
- **Khronos' samples** with targets, AnimatedMorphCube, MorphPrimitivesTest, MorphStressTest and SimpleMorph, on the pages of `examples/models`, each compared once by eye with its picture.
- **Real files,** once, by hand, none committed: each that the research gathered, its targets turned on and its clips played, each warning and each broken shape looked into; and a face out of the owner's Blender, its moved vertices within 0.1 mm of Blender's own.
- **The benchmarks,** run by hand outside the suite. The GPU's time is `bench/faces/`'s, `zig build bench-faces`, natively, on the web with `-Dtarget=wasm32-wasi` and on an Android device; the processor's is in new rows of `bench/characters/`, on one thread, with no device. What targets **add** to a frame:

  | | At most |
  |---|---|
  | GPU: 10 faces of about 7000 vertices, 30 of 52 targets on, on the small Radeon, natively and in Chromium | 0.6 ms |
  | GPU: 100 skinned characters of 3000 vertices, 2 targets on, on the same | 1.2 ms |
  | GPU: 1000 of those, on the GeForce | 0.5 ms |
  | processor: 10 faces, each playing a clip of 52 tracks, on the owner's desktop, and in Chromium on the same | 0.1 ms, 0.2 on the web |
  | processor: 1000 characters on the desktop and 100 on the web, 2 weights of each changed at every update, boxes among it | 0.6 ms, 0.15 on the web |

  The processor's limits are estimates, from what skeletons cost. They print too, with no limit set: the same faces with every weight at 0, and a scene of skinned meshes, sprites and texts beside moved ones, for the buffer they share; a thousand with targets that stand still; the first play of a motion that moves targets; and a face of 60 targets packed as it loads on the web, with the longest frame meanwhile. What is well over goes back to the owner. The processor's part is within both its limits. The numbers go into [What morph targets cost](architecture.md#what-morph-targets-cost).
- **The owner's Android phone,** once, by `bench/faces/`. Where the ten faces or the crowd of 100 do not hold 60 frames a second it goes back to the owner with what costs the most, before the map's build counts as done. A moto g06 holds neither, with targets or without, and the owner accepted that on 2026-12-30.
- **The weight on the web:** at most 2 KB in gzip over the whole map for a game with scene that does not make the 3D call, which the owner raised from 1 KB once the first parts were measured, or it goes back to the owner, and no time in a frame that `zig build bench-sprites` can measure. What `mesh_anim` and the loader gain is measured part by part, with no limit. It is within the limit, and `bench-sprites` tells no difference. The parts are in [What morph targets cost](architecture.md#what-morph-targets-cost).
- **By hand,** a section of the checklist, the example's steps with what should appear, for each system and browser. They are the owner's to run.
- **Zig** gets a short passage in its guide that sets a weight and plays a face.

For levels of detail:

- **The example,** `examples/lods`, walked or flown over, by touch too, its models written by a script beside it with names as Blender writes them, nothing downloaded; run with the others on every platform:
  - a field of trees with an artist's levels, the last a card that turns, and one tree with two crossed cards beside it;
  - rocks and a statue with levels made by cog, and a walking character;
  - sliders for the detail, the length of the fade and the smallest size, and a button for the crowded field, 10,000 things on a desktop and 2000 on phones and the web.
- **The benchmark,** `bench/lods/`, `zig build bench-lods`, run by hand outside the suite, natively, on the web with `-Dtarget=wasm32-wasi` and on an Android device. Its models are made in code after the counts of real ones, a fifth of the props dense, with one camera and three shadow views at 1080p and every default. A whole frame takes at most:

  | | GPU | Processor |
  |---|---|---|
  | 10,000 props, on the small Radeon | 14 ms | 4 ms |
  | 2000 props, in Chromium on the same | 6 ms | 2 ms |
  | 1000 characters, on the small Radeon | 10 ms | |
  | 100 characters, in Chromium on the same | 5 ms | |

  - Choosing takes at most 0.3 ms more than before for 10,000 things in four views on one thread of the owner's desktop, and 0.2 for 2000 on the phone. Choosing alone stays within the 0.3, at 0.21, and with all the draws that levels add it is 0.5, which the owner accepted on 2027-01-01, as the phone's 0.4.
  - It prints too, with no limit: the same with no levels and with no fade, how many things fade, and how many fade out at one pixel. It can look for how many props hold 60 frames a second, and sort opaque things by mesh in place of front to back.
  - Loading 100,000 triangles takes at most 0.6 s longer in Chromium with levels made. Slower, and levels made ahead by `cogtool` become a ticket of their own.
  - `bench-faces` and `bench-characters` are run once with levels.
  - What is over a limit goes back to the owner. The numbers go into [What levels cost](architecture.md#what-levels-cost).
- **The owner's Android phone,** a moto g06, is not held to 60 frames a second with 2000 props. Levels at least halve the GPU's time there, or it goes back to the owner. How many props it carries at 60, by the defaults and by a phone's settings, goes into architecture.md as advice. Measured there too, and brought to the owner only where it changes what was settled: opaque things sorted by mesh, the copy of the vertices that levels share, and how long a frame stops as a variant that fades is first made.
- **Real models,** once, by hand, none committed: the free packs the researches gathered, loaded with levels on, each warning looked into and the pictures at each change compared. The rule of 8 pixels a triangle is tried on them, and what packs gain is measured.
- **The owner's eye,** once, on the desktop and the phone: the fade with noise of 32 × 32 and of 64 × 64, the far edge of dense grass, and the parts of a wide object seen close.
- **The weight on the web:** at most 8 KB in gzip over the whole map, raised from 4 by the owner while it was built, for a 2D game with scene, and no time that `zig build bench-sprites` and `zig build bench-ui` can show, or it goes back to the owner. It gained 8183 bytes of the 8192, by `minimal`; the owner accepted 8196 on 2027-01-01, as it was first counted. The two benchmarks' updates are as they were, but their frames take 3 to 5 % longer, at most 0.08 ms, which the owner accepted. What the loader of models and `mesh_anim` gained, 27.4 KB, 9.3 of it the simplifier, has no limit and is told part by part in [What levels cost](architecture.md#what-levels-cost).
- **By hand,** a section of the checklist, the example's steps with what should appear, for each system and browser. They are the owner's to run.
- **Zig** gets a short passage in its guide.

For shadows:

- **The example,** `examples/shadows`, `zig build run-shadows`, after the prototype of [shadows: hard and soft edges, cascades and bias, judged by eye](https://github.com/dvoyni/cog/issues/2484), all of it cog's own or made by a script beside it, nothing downloaded; run with the others on every platform:
  - a yard under a sun whose height can be turned, a street by night with its lamps, and a room with walls of one side;
  - the main settings to try, of the edge, the distance, the cascades, the sizes and the level;
  - a shader of its own that uses `cog_shadow`.
- **The benchmark,** `bench/shadows/`, `zig build bench-shadows`, run by hand outside the suite, natively, on the web with `-Dtarget=wasm32-wasi` and on an Android device, with the props of `bench/lods`, a fifth of them dense. A whole frame, its median, takes at most:

  | | GPU | Processor |
  |---|---|---|
  | 10,000 props, a sun and two spot lights, 1080p, by the defaults, on the small Radeon | 16.6 ms | 4.5 ms |
  | 2000 props, the same, in Chromium on it | 10 ms | 2 ms |
  | about 300 things on plain `lit` ground, a sun and one spot light, 1230 × 540, by a phone's settings, on the phone | 16.6 ms by the clock | |
  | any scene where no light asks | nothing that can be measured | the same |

  - The last is told by `bench-lods`, `bench-sprites` and `bench-ui`, run before and after.
  - It measures too, with no limit: both faces casting against the material's own; what keeping maps saves with eight lamps, what finding it out costs the processor, and how often a lamp's map is drawn again while the camera walks; how long the longest frame is, for each material, as the first light asks in the middle of a game; and each setting that saves, alone.
  - What is over a limit goes back to the owner. The numbers go into [What shadows cost](architecture.md#what-shadows-cost).
- **The owner's Android phone,** a moto g06: the line above, which leaves next to nothing for the game itself; the same by the defaults, and at 1640 × 720 and 820 × 360, with no limit. A painted terrain misses 60 frames a second there with no shadow at all, which is [terrain: a painted terrain fast enough for a phone, the cause found first](https://github.com/dvoyni/cog/issues/2489)'s.
- **The weight on the web,** in ReleaseSmall by `gzip -9`: 2 KB for a 2D game with scene and 16 for one that calls `cog_plugin_register_builtins_3d`, over the whole map, are aims and no limits. The owner settled on 2027-01-01 that the weight is kept as small as it can be, and that growth which is needed is accepted. As built it is 1.75 for the `minimal` example, 2.2 for the 2D one that grew the most, and 17.7 for `characters`, part by part in [What shadows cost](architecture.md#what-shadows-cost).
- **By eye:** pictures of the example on Linux, in Chromium, on macOS and in the Windows machine, by who builds it; the owner once on a desktop and once on the phone. Safari, Firefox and iPhones are written down as not seen.
- **By hand,** a section of the checklist, the example's steps with what should appear.
- **Zig** has nothing new to call by itself, and its guide says so.

For settings:

- **With nothing set everything is as it was,** to the pixel for terrain where the shader's arithmetic allows it, but for the size of a level given none, a hundredth smaller.
- **The benchmarks there are,** before and after, and no new one: `bench-lods` for choosing levels, `bench-terrain` within its limits, natively and in Chromium, `bench-characters` and `bench-faces`. What is over a limit goes back to the owner.
- **Khronos' models and the damaged files,** by `zig build check-models` and `zig build fuzz-gltf`, with the tickets of the loader.
- **The `terrain` example** lets the colour picture's distances be tried.

For fog:

- **The benchmark,** rows in `bench/terrain/`, `zig build bench-terrain`, run by hand outside the suite, natively, on the web with `-Dtarget=wasm32-wasi` and on an Android device. What fog adds to the GPU's time, the median, at 1920 × 1080, is at most:

  | | Fog | Fog by height |
  |---|---|---|
  | The land from the air, on the small Radeon, and in Chromium on it | 0.3 ms | 0.7 ms |
  | The land from the ground, the same two | 0.3 ms | 0.5 ms |
  | 40 sprites over the whole screen, the same two | 3 ms | 3 ms |
  | The land with no textures, on the phone | 2.5 ms | 3.5 ms |
  | 16 sprites over the whole screen, on the phone | 4 ms | 4 ms |
  | No fog | nothing | |

  - The phone's are worked out by the count of pixels from what the research measured at other sizes. Its land has no textures, since with them it takes 146 ms at 1640 × 720, and fog is lost in it.
  - The last is told by the other rows of `bench-terrain` and by `bench-sprites`, run before and after, and by a test that compares the shaders' text.
  - It measures too, with no limit, how long a frame stops for each material, and for terrain, as fog comes on in the middle of a game.
  - What is over a limit goes back to the owner with its numbers. They go into [What fog costs](architecture.md#what-fog-costs).
- **The example,** `examples/terrain`, `zig build run-terrain`, gains a button, `Fog`, with three looks:

  | | |
  |---|---|
  | Haze, from the start | thin fog in the sky's colour, half hidden at about 900 m, which hides the line where the sea ends. The default 250 m would hide most of the island, of 512 m, from the air |
  | Mist | by height, on the sea and the beach, the mountain standing out of it |
  | None | as it looks today |

  Under the sea the camera's fog becomes the water's, and back. All of fog's shaders are compiled by the time the land is shown.
- **The owner's Android phone,** a moto g06: the lines above, and whether a `most_cover` of 0 from the start keeps its frames from stopping.
- **The weight on the web,** in ReleaseSmall by `gzip -9`: at most 2.5 KB for every game with scene, 2D and 3D, over the whole map, or it goes back to the owner. It came to 3.5, the mean of the examples, and the owner accepted what is needed: see [What fog costs](architecture.md#what-fog-costs).
- **By eye:** pictures of the example on Linux, in Chromium, on macOS and in the Windows machine, by who builds it; the owner once on a desktop and once on the phone. Safari, Firefox and iPhones are written down as not seen.
- **By hand,** items in the checklist's part on terrain.
- **Zig** has nothing new to call by itself.

## Testing Decisions

As [Testing](architecture.md#testing), and AGENTS.md for which tests a change runs.

- **A good test** checks what a game would see, through the api, on headless where it can, and lasts well under a second. A lower seam is used only where the higher one cannot see.
- **The seams** for prefabs and JSON, highest first:
  1. **The api, driven by `cog/test.h`:** `tests/ecs/` with components and loaders of the test's own; `tests/scene/` for a copy drawn, its animation and its label; `tests/ui/` for an input's string; `tests/core/` for a loader's wait and kept strings. All natively and on the web.
  2. **ecs's private header:** that a prefab's values are packed, that a component's rows move once, and that no string is lost or freed twice.
  3. **`tests/json/`,** over the plain functions with no engine.
  4. **`zig build check-plugins`:** a program that registers no loader of prefabs' files and calls no `cog_prefab_serialize` holds neither, nor by them JSON.
  5. **`zig build check-headers`:** the macros, in C11 and C++, refusing a wrong type in both, and Zig's `describeComponent` refusing what it cannot describe.
  6. **The `prefabs` example's smoke runs,** and Pop's.
  7. **The benchmark:** measured, not asserted.
- **What is not tested:** cog's own tables row by row. One test writes and reads back every described component through its table.

- **The seams** for glTF, highest first:
  1. **The api, driven by `cog/test.h`,** in `tests/gltf/`, on models that are small texts in the source: a file loaded, its prefab asked for its parts, their components and what they name. On headless, but for what only pixels tell. Natively and on the web.
  2. **`tests/scene/`** for what `lit` gains, by pixels, and that a texture not set adds nothing, by scene's private header; the tint, and what it uploads. **`tests/core/`** for a loader's pieces: their order free, a failure, an unload midway, the progress. **`tests/gfx/`** for the budget of uploads and the images' limit.
  3. **`cogtool`'s tests** for `write-traits`.
  4. **The fuzz program,** half a second from a fixed seed in `test-gltf` on the host.
  5. **`zig build check-plugins`:** a program that registers no loader of models holds none of it, nor of meshoptimizer, and one that registers it alone holds no loader of prefabs' files.
  6. **The `models` example's smoke runs.**
- **What is not tested** of glTF by the suite: Khronos' models, Blender's export, and any time.

- **The seams** for a world's save, highest first:
  1. **The api, driven by `cog/test.h`:** `tests/ecs/` with components and claims of the test's own; `tests/scene/` and `tests/ui/` for what each claims, and for a world of theirs written, read into another and drawn the same. All natively and on the web.
  2. **`zig build check-plugins`:** a program that calls neither function holds neither.
  3. **`zig build check-headers`:** the next sibling's macro, as the others.
  4. **`zig build test-zig`,** a world written and read through the binding, and **the `prefabs` example's smoke runs.**
- **What is not tested** of a save: any time.

- **The seams** for an agent's tools over a world, highest first:
  1. **MCP's own client,** in `tests/mcp/`: the six tools over components of the test's own, short tests along a few worlds, each refusal among them, and what the game's queries see; and the two kinds of parameter in a tool of the test's own. On headless.
  2. **The api, driven by `cog/test.h`,** in `tests/ecs/`: the worlds listed, and a component written and read back over its default, every kind of field among them.
  3. **`tests/wickwalk/`:** its first level played through MCP alone, as before.
  4. **`zig build check-plugins`:** a program that registers no MCP and does not call `cog_component_write_json` holds neither the tools nor it.
- **What is not tested** of the tools: any time, and an agent.

- **The seams** for skeletal animation, highest first:
  1. **The api, driven by `cog/test.h`,** in `tests/mesh_anim/`, on headless, on skeletons and motions made in code: what is played, by joints' places; things hung, turns, other proportions, saves and boxes. Natively and on the web.
  2. **`tests/gltf/`** for what the loader makes of skins, bones, clips and plain nodes, on small texts in the source; its fuzz program covers them too.
  3. **`tests/scene/`** for the two hooks, by a plugin of the test's own, for `cog_local_bounds`, and by pixels for a mesh bent by matrices the test gives. **`tests/core/`** for hooks alone. **`tests/gfx/`** for a buffer of one value for all vertices.
  4. **A few that read pixels** in `tests/mesh_anim/`: a character's mesh in its pose, and after a lost device.
  5. **`zig build check-plugins`:** a program that does not make the 3D call holds none of `mesh_anim`.
  6. **The `characters` example's smoke runs.**
- **What is not tested** of it by the suite: Khronos' models, the packs, Blender's export, and any time.

- **The seams** for terrain and what it brought, highest first:
  1. **The api, driven by `cog/test.h`,** in `tests/terrain/`, on headless, on terrains made in code and files that are small texts in the source: points, rays, changes, files. Natively and on the web.
  2. **By pixels,** in `tests/terrain/`: no colour of the sky below the horizon, for cracks, with patches of 16 beside 64 and slides over more than one level; one land drawn as one terrain and as four, for seams, again with a crater and a path across the corner; and one picture for each thing that shows.
  3. **`tests/scene/`** for variants, features, vars, materials' files, detail and lights out of range, and, by a plugin of the test's own, for an entity drawn several times and what it is given. **`tests/gfx/`** for arrays, cubes, fields and flags. **`tests/decoder/`** for a PNG's exact bytes. **`tests/gltf/`** for a material's keys in a model's traits. **`tests/cogtool/`** for `cut-landscape`.
  4. **`zig build check-plugins`:** a program that registers no terrain holds none of it, one that does not make the 3D call holds no loader of materials' files, and one that does not read an exact PNG holds none of that.
  5. **The `terrain` example's smoke runs.**
- **What is not tested** of it by the suite: a shadow's view by its camera's measure, which the map of [shadows](https://github.com/dvoyni/cog/issues/2119) tests, Safari, a real landscape, and any time.

- **The seams** for morph targets, highest first:
  1. **The api, driven by `cog/test.h`,** in `tests/mesh_anim/`, on headless, on meshes made in code: which weight a mesh takes, with clothes put on later, a rider and its horse, letting go and a save; what plays over what, a face over a walk and a blink over speech; boxes; and each refusal. Natively and on the web.
  2. **`tests/gltf/`** for what the loader makes of a file's targets, their names, their defaults and the clips that move them, on small texts in the source, odd ones among them; its fuzz program damages them too.
  3. **`tests/scene/`** for a mesh's flag and another module's data, let go of in each way, and, by pixels, for vertices the test itself writes at `cog.scene.move_vertices`: a game's own shader on a mesh with targets and on one without, a draw where some instances have moved vertices and some none, one whose first instance is not 0, and a moved mesh, a skinned one, a sprite and a text in one view.
  4. **A few that read pixels** in `tests/mesh_anim/`: a mesh where the sum of its targets puts it, in `lit` and in a pass of depth alone; one with a skin too; a target that cancels a normal; and all after a lost device.
  5. **`mesh_anim`'s private header:** that a target read back is off by no more than its form allows.
  6. **`zig build check-plugins`:** a program that does not make the 3D call holds none of it.
  7. **The `faces` example's smoke runs.**
- **What is not tested** of it by the suite: Khronos' models, real faces, Blender's export, and any time.

- **The seams** for levels of detail, highest first. Each test is under a second, and most need no GPU:
  1. **`tests/scene/`** through the api: a list made and refused, both components on one entity, a list taken off, a save that leaves the derived mesh out; and, by a plugin of the test's own that reads `cog_scene_draw_data`, which mesh each view picks at which size, two cameras, a level that is not ready, the smallest size, the margin at a border, a shadow's view beside its camera's, and an entity's two rows.
  2. **A few that read pixels** there: a fade has no hole and no pixel drawn by both levels, with multisampling too; a light's view shows its camera's level; a card faces the camera from every side.
  3. **`tests/gltf/`** for levels made, by their counts, sizes and shared buffers, and for an artist's, on small texts in the source, each warning among them; its fuzz program damages those too.
  4. **`tests/mesh_anim/`** for joints and moved vertices made once a frame for each entity and mesh, and, by pixels, a skinned mesh in the midst of a fade.
  5. **`tests/gfx/`** for the triangles counted.
  6. **`zig build check-plugins`:** a program that makes no levels and loads no model holds no simplifier, `mesh_anim` among its plugins or not.
  7. **The `lods` example's smoke runs.**
- **What is not tested** of it by the suite: how a fade looks in motion, real models, shadows that fade, and any time.

- **The seams** for shadows, highest first. Each test is under a second, all run on the web too, and most need no GPU:
  1. **`tests/scene/` with no GPU,** through the api and scene's private header: where cascades end and that each holds its slice as the camera turns; what the swept slice takes in; which spot lights cast, that two alike do not change places and that one seen by two cameras has one map; each setting refused and read back; and one test for each thing that has a kept map drawn again, by the two counts.
  2. **By pixels** there, few: a shadow where it should be, from the sun and from a lamp; a leaf's holes in `lit`, in `unlit` and in a game's own shader, and one that moves its vertices; something outside the picture that casts into it; no stripes under a low sun, and no light through a wall of one side; a shadow that goes on over the border of two cascades; two cameras on one target; each setting changed with no frame without its shadows; a pipeline of the test's own; and the docs' shader, run as it stands on the page.
  3. **`tests/terrain/`** for a hill's shadow, a hole that lets the sun through, no stripes on a slope, and an edit. **`tests/mesh_anim/`** for a pose and a face in a shadow. **`tests/gltf/`** for a file's light that casts where it says so and nowhere else.
  4. **`zig build check-plugins`:** a program that calls neither `cog_plugin_register_builtins_3d` nor `cog_shadows_register` holds none of the shadows' code, nor the text of their shader.
  5. **The `shadows` example's smoke runs.**
- **What is not tested** of it by the suite: how an edge looks as the sun turns, real scenes, and any time.

- **The seams** for settings, highest first. Each test is under a second:
  1. **The api, with no GPU,** in each feature's tests: the defaults read before anything is set, what was set read back, a struct refused whole for a field out of its range, one not finite and NULL, and what each number changes: which level is picked and when, how many levels a mesh gets and where they take over, a lamp's range, a curve's keys, a character's box. In `tests/gltf/` a model's key over the game's, field by field, a wrong one and an unknown one, and a model's levels after a lost device with other settings.
  2. **By pixels,** few: terrain with no crack at the smallest and the largest `slide` and with `square_pixels` small and large, where its colour picture begins and is alone, each of the ground's vars changed from a file and from code, a target kept and skipped, and a card fully turned seen from above, from below, from the side and by a camera that is rolled.
  3. **`zig build check-plugins`:** a program that calls neither function that makes levels, and loads no model, holds nothing of what makes them.
- **What is not tested** of it by the suite: the defaults' table written out again, and any time.

- **The seams** for fog, highest first. Each test is well under a second, all run on the web too:
  1. **`tests/scene/` with no GPU,** through the api and scene's private header: each shader's text with no fog is what it was; a prefab's file with none of `cog_fog`'s fields gives the same as `get_default_fog`; a number out of its range and one not finite; the sum by height against one added up in small steps; and which variant is drawn while others are not ready, or fail, with shadows and a fade beside it.
  2. **By a few pixels each,** there: every form at known distances, `start`, `most_cover` and a `cog_fog` of all zeros, which gives none; every blending; height from above, from below and from inside; an orthographic camera; two cameras over one world, one with fog; `out_of_fog` at 0, a half and 1 and the feature `NO_FOG`; sprites and texts; the background, and a sky, meeting the land at the far plane with no line, with height on; a thing drawn without fog until its shader is ready; a pipeline of the test's own with `fogs_background`, and a pass with matrices of its own, which has none; and the docs' two shaders, run as they stand on the page.
  3. **`tests/terrain/`** for land, by cog's shader and by one of a game's own.
  4. **The `terrain` example's smoke runs.**
- **What is not tested** of it by the suite: how it looks over a real landscape, and any time.

## Out of Scope

- **For prefabs,** as the map [cog: prefabs, a set of entities kept as a value and put into a world as often as a game asks](https://github.com/dvoyni/cog/issues/2116) rules out:
  - a copy that follows its prefab's later changes: a prefab is a mould;
  - a prefab made from entities of a living world;
  - an editor;
  - files reloaded as they change, which the [Roadmap](architecture.md#roadmap) keeps for later, for every resource at once;
  - scene's links and derived components kept in a prefab: scene is made faster for every entity instead;
  - a kind of field for a `char` array, a count of who uses a kept string, and a call from cog as a copy is made.
- **For a world's save,** as [ecs: a world saved and loaded](https://github.com/dvoyni/cog/issues/2150) settled:
  - a file, a list of saves, a store's cloud and a player's preferences: the game's, or the [Roadmap](architecture.md#roadmap)'s v0.4.0;
  - a form in bytes, until a real game's save proves too slow or too big;
  - a copy kept as its prefab and what changed in it;
  - entities picked by a query, which would miss the children a prefab made;
  - a field renamed or converted, and a version number of cog's;
  - the old world emptied by a load, and voices;
  - a hook called as a load goes on, since a loader makes what a game makes in code and a query converts the rest.
- **For an agent's tools over a world,** as [mcp: an agent's tools over a world, its entities and components read and changed](https://github.com/dvoyni/cog/issues/2151) settled:
  - a part of a world saved to a file and loaded back: a save is the game's, and an agent writes a prefab's file by itself;
  - entities found by a field's value, and a name for a world;
  - a component's fields known without a description;
  - an entity destroyed with its children left;
  - a text made by a change taken back once nothing shows it;
  - JSON packed in a string as an argument.
- **For JSON,** as [json: one reader for glTF, prefabs, localization and MCP, vendored or cog's own, and where it lives](https://github.com/dvoyni/cog/issues/2131) settled: comments, trailing commas and any other form than RFC 8259's; a tree of a file kept in memory; and a third-party reader.
- Everything the [Roadmap](architecture.md#roadmap) places in v0.4.0 or later: physics, the deferred pipeline and the rest.

- **For glTF,** as the map [cog: glTF models, a file's meshes, materials and nodes loaded and put into a world](https://github.com/dvoyni/cog/issues/2115) rules out:
  - skins and clips, which skeletal animation brings, and [cog: morph targets, a mesh's shape moved between the ones its model holds](https://github.com/dvoyni/cog/issues/2118), each a map of its own;
  - a converted format of cog's own, made by a tool and put in a glTF's place by a resource set: after v0.3.0;
  - glass beyond plain alpha blending, clearcoat, sheen and what else glTF's core material lacks: until their own tickets, which the [Roadmap](architecture.md#roadmap) lists, a game's own shader draws them;
  - Draco, and Basis Universal's KTX2;
  - writing glTF, and any other format of models;
  - downloading: its progress, resuming and versions.

- **For skeletal animation,** as the map [cog: skeletal animation, a model's skins and clips played, blended and asked for a joint's place](https://github.com/dvoyni/cog/issues/2117) rules out:
  - inverse kinematics, ragdolls, retargeting between joints of other names, and an animation state machine, which is a game's code over the calls that play;
  - additive clips: a motion on a body part covers most of what they are for;
  - root motion, and events in a clip: a game compares the time into a motion with its own;
  - clips that move a colour, a light's strength or visibility, glTF's `KHR_animation_pointer`;
  - joints moved or scaled by the game, and body parts by lists of joints;
  - characters far away animated less often;
  - the hitch as a character is first drawn, which is every shader's: [scene: a material made ready before it is first drawn, with no stall and no missing mesh](https://github.com/dvoyni/cog/issues/2300);
  - lifetimes made of hooks: [core: a plugin's lifetime made of hooks, one mechanism and not two](https://github.com/dvoyni/cog/issues/2299);
  - 2D skeletons from tools such as Spine or DragonBones;
  - ordinary transforms animated from the game's update, which is tween's or the game's.

- **For terrain,** as the map [cog: terrain, a large landscape in seamless chunks, simpler with distance and painted with blended materials](https://github.com/dvoyni/cog/issues/2332) rules out:
  - land made of volumes, with caves and overhangs in itself, dug in any direction;
  - streaming: a game makes and destroys terrains as it does any object, and loading a world by pieces is to come later for all objects at once;
  - grass, trees and stones scattered over it, a map of their own; water and roads;
  - an editor, brushes, and a generator of noise or erosion;
  - physics, which is v0.4.0's;
  - terrains of several sizes or steps in one scene, turned or scaled, and heights averaged where edges differ;
  - more than 8 grounds on a terrain, splat maps compressed or made from slope and height, and triplanar mapping everywhere;
  - heights from any file but `.r16` in a game, and a height's texture filtered on the GPU;
  - changes kept in a world's save;
  - a level chosen by the error of a patch, and many small terrains joined far away;
  - one place for a game's graphics quality: [cog: one place for a game's graphics quality, which holds every value where graphics are reduced](https://github.com/dvoyni/cog/issues/2438).
- **For materials and textures,** as [scene: a material's file, and variants for every shader](https://github.com/dvoyni/cog/issues/2348) and [terrain: what gfx gains, a texture array made from several image files](https://github.com/dvoyni/cog/issues/2347) settled:
  - matrices, structs within structs and storage buffers set from a material's file;
  - a limit to how many variants there are;
  - an image resized or converted to fit an array, one KTX2 that holds a whole array or cube, and an image file put into one layer of a texture that is there.
- **For morph targets,** as the map [cog: morph targets, a mesh's shape moved between the ones its model holds](https://github.com/dvoyni/cog/issues/2118) rules out:
  - cloth and other simulation of vertices;
  - targets that move UVs or colours, which a file's log tells of;
  - targets driven by a joint's angle, such as an elbow that bulges, lip sync from a sound, and face capture: a game's code over the same weights;
  - a target's vertices changed while the game runs;
  - whole animations baked into vertices, for crowds or cloth;
  - sprites and UI bent out of shape;
  - the order of a file's triangles, which makes a GPU repeat work on every model: [gltf: a file's triangles put in an order that a GPU repeats less work for](https://github.com/dvoyni/cog/issues/2396).
- **For levels of detail,** as the map [cog: levels of detail, a mesh drawn simpler the smaller it stands on the screen](https://github.com/dvoyni/cog/issues/2123) rules out:
  - a mesh simplified continuously, or cut into clusters that the GPU picks among;
  - a whole group of things far away made into one mesh, and pictures for cards baked by cog, from one side or several;
  - skeletons with fewer joints far away, and characters animated less often there;
  - levels loaded and let go of while a game runs;
  - one place for a game's graphics quality: [cog: one place for a game's graphics quality, which holds every value where graphics are reduced](https://github.com/dvoyni/cog/issues/2438);
  - sprites turned to the camera, which the [Roadmap](architecture.md#roadmap) keeps for later;
  - `MSFT_lod`, which Blender does not write, and a list written out in a prefab's file.
- **For shadows,** as the map [cog: shadows in the forward pipeline, from the sun and from spot lights](https://github.com/dvoyni/cog/issues/2119) rules out:
  - a point light's shadows, which would be six layers of the spot lights' array, and edges that widen with the distance from what casts, both of which the [Roadmap](architecture.md#roadmap) keeps for later;
  - shadows cast by sprites and texts: a flat mesh with a cutoff stands in;
  - the deferred pipeline.
- **And left out** by its decisions, until a game asks:
  - a thing that receives no shadow, and a surface of cog's that shows a shadow alone: a game's shader of a few lines does it, and the docs have one;
  - casting by the material's own faces alone, unless the proof finds both dear;
  - a setting or a priority for one light;
  - still things kept in a map under those that move, and far cascades drawn every second frame;
  - things of different materials drawn together in the pass `depth`;
  - one array for the sun's maps and the spot lights', and an atlas in place of either;
  - a file and an agent's tool for the game's settings, a picture of a map on the screen, and low, medium and high, which are [one place for a game's graphics quality](https://github.com/dvoyni/cog/issues/2438)'s.
- **For settings,** as [cog: what v0.3.0's 3D decides by a number, as settings a game can change](https://github.com/dvoyni/cog/issues/2525) rules out:
  - limits of WebGPU and of files: 4096 squares a terrain, 128 MiB of moved vertices, what is refused in a damaged file, and the 31 keys between two of a curve's;
  - the sizes of arrays in components, 8 motions, 8 turned joints and 64 weights, and 8 levels in a list: more would cost every entity memory;
  - how work is split over threads, which changes no result;
  - a struct for a scene's clock, ambient light, listener and debug layers, the window, vsync, the memory for decoding images and the background budget, which keep a call each;
  - what metals reflect with no environment, which is [environment light](https://github.com/dvoyni/cog/issues/2121)'s;
  - the angle at which ground is laid from the side, and how repeats are hidden: [terrain: no torn triangles near 45°, and far land that keeps its shine](https://github.com/dvoyni/cog/issues/2422) and [terrain: repeats hidden for each ground by itself](https://github.com/dvoyni/cog/issues/2424).
- **For fog,** as the map [cog: fog, a scene fading into a colour with distance](https://github.com/dvoyni/cog/issues/2122) rules out:
  - a glow in the fog toward the sun, and noise against rings in a slow gradient, both dropped by the owner on 2027-01-02;
  - fog with a shape, a cloud or a bank of it in one place, and shafts of light;
  - fog's colour taken from a sky or an environment's image, which is left to [environment light](https://github.com/dvoyni/cog/issues/2121);
  - settings of fog for a scene or for the whole game beside the camera's, distance along the view for a perspective camera, and fog on debug shapes.

## Further Notes

- **Prior art,** in the research: [how other engines make, copy, change and file theirs](https://github.com/dvoyni/cog/issues/2145), Unity's Entities, flecs, Godot, Defold and O3DE among them; [how a component's fields can be described](https://github.com/dvoyni/cog/issues/2143); [what copies cost](https://github.com/dvoyni/cog/issues/2144), whose sketch keeps a prefab's values packed; and [what scene's first update can cost](https://github.com/dvoyni/cog/issues/2152).
- **The words** are in [CONTEXT.md](../CONTEXT.md): prefab, copy, part, described component, inspected field, kept string, spawn time, save, derived component; hook, skeleton, joint, skin, motion, body part, mix, character, joint bind, turn and pose; terrain, landscape, ground, splat map, patch, grid step, hole, neighbour, detail, material, var, feature and variant; morph target, weight and moved vertex; level of detail, full mesh, share, smallest size and card; shadow map, cascade, soft edge, bias, swept slice and kept map; fog.
- **For glTF:** [what Blender's exporter and the free packs write](https://github.com/dvoyni/cog/issues/2129) and [what loading a large file costs](https://github.com/dvoyni/cog/issues/2130).
- **For skeletal animation:** [how other engines hold a skeleton, play on part of a body and hang a thing on a joint](https://github.com/dvoyni/cog/issues/2285), [what skins and clips hold in the free packs and from Blender](https://github.com/dvoyni/cog/issues/2284) and [what poses cost on the GPU and on the CPU](https://github.com/dvoyni/cog/issues/2283).
- **For terrain,** the researches are [terrain: what the terrain of other engines does, how each cuts, joins and paints it, and what level with them means](https://github.com/dvoyni/cog/issues/2333), [terrain: what files hold heights, weights and ground materials, how exact each is, and what cog can read of them](https://github.com/dvoyni/cog/issues/2334) and [terrain: what drawing and painting it costs in each way, on a weak GPU and in the browser](https://github.com/dvoyni/cog/issues/2335).
- **For morph targets:** [morph: how other engines store, weigh and name targets, and what their users complain of](https://github.com/dvoyni/cog/issues/2388), [morph: what targets files hold, what Blender writes, and how small and how exact each form of them is](https://github.com/dvoyni/cog/issues/2387) and [morph: what each way of moving vertices costs, on a weak GPU and in the browser](https://github.com/dvoyni/cog/issues/2386).
- **For levels of detail:** [lod: how other engines hold, choose, fade and make levels, and what their users complain of](https://github.com/dvoyni/cog/issues/2426), [lod: what simplifying real models gives, how good, how small and how fast, and which come out badly](https://github.com/dvoyni/cog/issues/2427) and [lod: what levels save and cost, on a desktop, a phone and in the browser](https://github.com/dvoyni/cog/issues/2428).
- **For shadows:** [shadows: how other engines draw them from the sun and from spot lights, and what their users complain of](https://github.com/dvoyni/cog/issues/2478), [shadows: what drawing and reading them costs, on a desktop, a phone and in the browser](https://github.com/dvoyni/cog/issues/2479) and [shadows: what WebGPU and cog's gfx allow, and what is missing](https://github.com/dvoyni/cog/issues/2480).
- **For fog:** [fog: what it costs, on and off, on a desktop, a phone and in the browser](https://github.com/dvoyni/cog/issues/2518).
- **The prefabs map stays open** as the umbrella its tickets hang from, and its Decisions-so-far is the design.
