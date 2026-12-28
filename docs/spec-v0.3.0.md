# cog v0.3.0 spec

What v0.3.0 builds, framed for implementation: 3D, so that a small 3D game can ship on cog, and what it stands on.
- Behaviour is in [architecture.md](architecture.md). For prefabs and JSON that is [Described components](architecture.md#described-components), [Prefabs](architecture.md#prefabs) and [A prefab's file](architecture.md#a-prefabs-file) in its ECS, [JSON](architecture.md#json), and what [Resources](architecture.md#resources), [Scene](architecture.md#scene), [UI](architecture.md#ui) and [The binding](architecture.md#the-binding) say of them. For glTF it is [Models](architecture.md#models), and what [Composition](architecture.md#composition), [Jobs](architecture.md#jobs), [Graphics](architecture.md#graphics-gfx), [Scene](architecture.md#scene) and [Resources](architecture.md#resources) say of it. For a world's save it is [A world's save](architecture.md#a-worlds-save) and, for what a module derived, the next sibling and the spawn time, [Described components](architecture.md#described-components). For an agent's tools over a world it is [cog's tools](architecture.md#cogs-tools), under A world, [Offering a tool](architecture.md#offering-a-tool) and, for one component read or written by itself, [A prefab's file](architecture.md#a-prefabs-file).
- The public contract is [api.md](api.md). It changes with the headers, ticket by ticket, as the build lands. The [API surface](#the-api-surface) below is what each map adds to it, and until a map's tickets land, what api.md will hold. That of prefabs and JSON, that of glTF and that of saves are built, and api.md has them; that of an agent's tools over a world is not yet.
- v0.3.0 is made of maps, one a feature, as the [Roadmap](architecture.md#roadmap) lists them. Each map's docs ticket adds its part under every heading below, beside those there, and its stories go on from the last number. Here so far:
  - **prefabs and JSON,** every decision of the map [cog: prefabs, a set of entities kept as a value and put into a world as often as a game asks](https://github.com/dvoyni/cog/issues/2116) and of [json: one reader for glTF, prefabs, localization and MCP, vendored or cog's own, and where it lives](https://github.com/dvoyni/cog/issues/2131).
  - **glTF models,** every decision of the map [cog: glTF models, a file's meshes, materials and nodes loaded and put into a world](https://github.com/dvoyni/cog/issues/2115).
  - **a world's save,** every decision of [ecs: a world saved and loaded](https://github.com/dvoyni/cog/issues/2150), which stands alone, under no map.
  - **an agent's tools over a world,** every decision of [mcp: an agent's tools over a world, its entities and components read and changed](https://github.com/dvoyni/cog/issues/2151), which stands alone too.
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

## Implementation Decisions

architecture.md holds every decision. The list below frames the build and says where to read.

- **The contract:**
  - [api.md](api.md) is the headers under `include/cog/`, a section each. Each ticket changes api.md, the headers and the stubs together, for the functions it adds, as AGENTS.md requires and `zig build check-headers` checks.
  - [architecture.md](architecture.md) is the behaviour each function's tests check.
- **Modules:** none is added. Descriptions and prefabs are ecs's, and part of every game with ecs. The code of prefabs' files is ecs's too, each of its three functions in an object file of its own, and so is that of a world's save, with its two, and `cog_component_write_json`. An agent's tools over a world are in `src/ecs/mcp.c`, as each module's are in its own. JSON stays plain functions, `src/json/`.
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
- **The weight on the web,** measured as built, part by part, in [Models](architecture.md#models): 28.4 KB in gzip for a game that registers the loader, and nothing for one that does not, but the 1.4 `lit` grew by. It has no limit.

For a world's save:

- **The example,** `examples/prefabs`: a key writes its world into a file in its save folder, with a count of its own beside it, and another empties the world and loads it. Something is left out by a tag, and a save cut off is refused with the world as it was. The checklist has the item, and a game in Zig does the same.
- **The cost,** measured once as built and written into [A world's save](architecture.md#a-worlds-save): the time to write and to read 1000 and 10 000 entities, natively and on the web, and what each call adds to a web game, in gzip too. As built 10 000 are 2.45 MB, written in 9.7 ms and read in 12 natively, and in 17 and 21 on the web, and the two calls add 6.4 KB in gzip to a game with every builtin. They are no test and no limit.

For an agent's tools over a world:

- **`wickwalk`** describes its five components, and by hand a real agent, in the game built with `-Dmcp`, finds its lanterns, changes a value, puts in a prefab, of a file written for the check, and destroys a thing.
- **The guide,** `docs/mcp.md`, shows how to describe a component so that an agent sees it.
- **The weight** of MCP in a game, measured again as built, in [What a game without it carries](architecture.md#what-a-game-without-it-carries). It has no limit.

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
  - skins and clips, [cog: skeletal animation, a model's skins and clips played, blended and asked for a joint's place](https://github.com/dvoyni/cog/issues/2117), and [cog: morph targets, a mesh's shape moved between the ones its model holds](https://github.com/dvoyni/cog/issues/2118), each a map of its own;
  - a converted format of cog's own, made by a tool and put in a glTF's place by a resource set: after v0.3.0;
  - glass beyond plain alpha blending, clearcoat, sheen and what else glTF's core material lacks: until their own tickets, which the [Roadmap](architecture.md#roadmap) lists, a game's own shader draws them;
  - Draco, and Basis Universal's KTX2;
  - writing glTF, and any other format of models;
  - downloading: its progress, resuming and versions.

## Further Notes

- **Prior art,** in the research: [how other engines make, copy, change and file theirs](https://github.com/dvoyni/cog/blob/research/prefabs-elsewhere/docs/research/prefabs-elsewhere.md), Unity's Entities, flecs, Godot, Defold and O3DE among them; [how a component's fields can be described](https://github.com/dvoyni/cog/blob/research/component-fields/docs/research/component-fields.md); [what copies cost](https://github.com/dvoyni/cog/blob/research/prefab-copies-cost/docs/research/prefab-copies-cost.md), whose sketch keeps a prefab's values packed; and [what scene's first update can cost](https://github.com/dvoyni/cog/blob/research/scene-first-update/docs/research/scene-first-update.md).
- **The words** are in [CONTEXT.md](../CONTEXT.md): prefab, copy, part, described component, inspected field, kept string, spawn time, save, derived component.
- **For glTF:** [what Blender's exporter and the free packs write](https://github.com/dvoyni/cog/blob/research/gltf-files/docs/research/gltf-files.md) and [what loading a large file costs](https://github.com/dvoyni/cog/blob/research/gltf-loading-cost/docs/research/gltf-loading-cost.md).
- **The prefabs map stays open** as the umbrella its tickets hang from, and its Decisions-so-far is the design.
