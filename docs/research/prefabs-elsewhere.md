# Prefabs in other engines

For [prefab: how other engines make, copy, change and file theirs](https://github.com/dvoyni/cog/issues/2145), 2026-12-26, at cog 2e2b33c6. The choices are made in the tickets it serves, [#2146](https://github.com/dvoyni/cog/issues/2146), [#2147](https://github.com/dvoyni/cog/issues/2147), [#2148](https://github.com/dvoyni/cog/issues/2148) and [#2149](https://github.com/dvoyni/cog/issues/2149).

Read at these versions: flecs 4.2.0, Bevy 0.20.1, Unity's Entities package (its docs of 6.7, its source of 1.5.0) and its GameObjects (6000.3), Godot 4.8, Defold 1.14.2, O3DE's development branch at c72d584e. What was run and not only read is marked **run**.

## In short

- **A prefab is one of two things.** In flecs and Unity Entities it is ordinary entities in the world under a tag that queries skip. In Godot, Defold, O3DE and Bevy's new scenes it is data outside the world, which is what the map settles for cog. The first kind pays for it: every query, delete and command has to keep stepping round the prefab's own entities.
- **"Inside is pointed at the copy, outside stays" is Unity Entities' rule, word for word.** It works for a game's components because Unity knows, for each component type, at which offsets its entity ids lie. Bevy and O3DE know it too, from a derive and from reflection. flecs does not ask, and points nothing but the parent at the copy: an id in a field, or in a pair, stays the prefab's (**run**). No engine that keeps ids does it without a description of the component's fields; Godot and Defold keep paths instead.
- **A reference to a part that was left out becomes none in no engine here.** In Unity it stays the prefab's entity, in O3DE it goes to the last such entity spawned, or the first to come, and in Bevy it becomes an id that is never alive.
- **Two prefabs that name each other are the sorest spot outside a world.** In Godot such scenes fail to load, reported in 2018 and still open. Defold's loader refuses the loop, unless the reference is marked to be loaded at use, when only its path is kept. Unity Entities and flecs have no such trouble, their prefabs being entities already there.
- **Change at the copy is mostly after it is made.** Defold passes changes in the call, by the object's name in the file. Bevy layers changes over the scene before it is spawned. The rest hand back a root, or a list, and the caller changes that. Godot's request for arguments in the call is among its most voted, open since 2020.
- **An entity in a copy is found by name or by its place, and both break.** Godot's names broke outer scenes at every rename until 4.6 gave nodes numbers as well, and those change when a model is imported again. Unity hands back roots alone and leaves the list on each.
- **The link from a copy to its prefab is where most of the trouble is,** and it is nearly all the editor's: overrides, variants, patches that no longer fit. The copies a running game makes have no link in Unity, Godot, Defold and O3DE. flecs keeps one, and in v4 went from sharing by default to copying.
- **Files differ most on what they do not know.** Bevy fails the load on an unknown component or field, Godot puts a plain node in its place and warns, and ignores an unknown property in silence, O3DE skips a field it does not know and reports it, flecs skips or fails by a flag.

## The engines side by side

Unity's GameObjects are left out, their links and overrides being the editor's; they have a section below.

| | flecs | Unity Entities | Bevy | Godot | Defold | O3DE |
|---|---|---|---|---|---|---|
| **A prefab is** | entities in the world, tagged | entities in the world, tagged, and a list on the root | old: an asset with entities of its own; new: a description in code | a resource outside the tree, one root | a file, held by a factory component | an asset outside the world, built from JSON |
| **Ids inside go to the copy** | the parent alone | every entity field, by its offsets | old: fields marked in the type; new: names in the scene | node paths, resolved at the end | addresses, relative to the copy | every entity field, by reflection |
| **Ids outside** | stay | stay | file: a dead id; entity cloning: stay | none, a path leaves the scene | absolute addresses stay | stay |
| **A copy shares** | what each component's trait says; copies by default | nothing but shared components and assets | nothing but assets | every resource not marked local to the scene | resources | assets |
| **Changed as made** | after | after | patches over the scene, before | after, before it enters the tree | in the call, script properties by id | a callback before it goes live |
| **The call gives** | the root | roots alone | the root; the old one a number for the copy | the root | a table, id in the file to id of the copy | all of them, in the file's order |
| **An entity in a copy** | by name, or by the prefab's child | by place in the root's list | by name | by path, or `%Name` | by id in the file | by place |
| **One inside another** | child instances, or variant by `IsA` | copied in when baked | patched in | kept as a reference with changes | flattened at build | flattened at build |
| **Two that name each other** | no trouble; a loop of `IsA` asserts | no trouble | not looked at | fails to load | refused, but for a dynamic factory | a loop of nesting is refused |
| **A part copied** | any child is an entity | an entity alone, without its children | any entity, by cloning | no | no | a list of places |
| **File** | flecs script, JSON | baked binary | `.scn.ron`; `.bsn` not released | `.tscn` text, `.scn` binary | text protobuf, built to binary | JSON, built to binary |
| **Unknown component** | skipped, or fails when strict | throws | fails the load | a plain node and a warning | not looked at | not run; an unknown field is skipped |

## flecs 4.2.0

- A prefab is an entity with the `Prefab` tag, in the same world, which queries skip unless asked; a copy is made by adding `(IsA, prefab)` ([manual](https://github.com/SanderMertens/flecs/blob/v4.2.0/docs/PrefabsManual.md)).
- Each component's `OnInstantiate` trait says whether a copy gets its own, `Copy`, reads the prefab's, `Inherit`, or goes without, `DontInherit`. An inherited value changes in every copy as the prefab's does. v3 shared by default; v4 copies ([migration guide](https://github.com/SanderMertens/flecs/blob/v4.2.0/docs/MigrationGuide.md)). `Copy` was called `Override` until 4.2, and was renamed since the name confused ([release discussion](https://github.com/SanderMertens/flecs/discussions/466#discussioncomment-19223914)).
- **An id in a component is not pointed at the copy** ([instantiate.c](https://github.com/SanderMertens/flecs/blob/v4.2.0/src/addons/prefab/instantiate.c), [tree_spawner.c](https://github.com/SanderMertens/flecs/blob/v4.2.0/src/addons/prefab/tree_spawner.c)). **Run**, a prefab whose root names its child and whose child names the root, by a field and by a pair: in the copy the root still names the prefab's child, the child the prefab's root, and the pair the prefab's child.
- A child of a copy is found by its name. With the newer `Parent` hierarchies names are not copied, and it is asked for by the prefab's child: `ecs_get_target(world, copy, prefab_child, 0)` ([hierarchies](https://github.com/SanderMertens/flecs/blob/v4.2.0/docs/HierarchiesManual.md)). An earlier way, `SlotOf`, was removed in 4.2.
- With the older hierarchy, `ChildOf`, each copy with children makes a table of its own; the `Parent` hierarchy and a cached spawner came in for that, and scripts' prefabs use them by default since 4.2, as `ChildOf` "would cause lots of table fragmentation" ([release discussion](https://github.com/SanderMertens/flecs/discussions/466#discussioncomment-19229330)).
- Went wrong: a prefab's children may not change once it has been copied, which a debug build checks since 4.1.6; deletes by query took prefabs too until 4.1.5; adding a component to a copy of a prefab with slots broke its JSON ([#1907](https://github.com/SanderMertens/flecs/issues/1907)). Nearly every release from 4.0.2 to 4.2.0 fixes something in instantiation ([releases](https://github.com/SanderMertens/flecs/releases)).
- Its JSON reader skips a component it has no description of, or fails when strict ([deserialize.c](https://github.com/SanderMertens/flecs/blob/v4.2.0/src/addons/json/deserialize.c)).

## Unity Entities

- A prefab is entities with the `Prefab` tag, which queries skip, and on its root a buffer, `LinkedEntityGroup`, a flat list of them all, the root first ([prefabs](https://docs.unity3d.com/Packages/com.unity.entities@6.7/manual/baking-prefabs.html), [the group](https://docs.unity3d.com/Packages/com.unity.entities@6.7/manual/linked-entity-group.html)). It is baked from a GameObject in the editor into a binary file; none is written by hand.
- `Instantiate` copies all the list names. "Internal references are remapped… And external references are kept", says [EntityRemapUtility.cs](https://github.com/needle-mirror/com.unity.entities/blob/4630ff54/Unity.Entities/EntityRemapUtility.cs). Each type's entity fields are found once, by reflection, as offsets; a copy patches those offsets a chunk's column at a time, in buffers too. A game's component needs nothing written for it.
- Many copies are made in one call, each source entity copied N times by column, and the call [returns the roots alone](https://docs.unity3d.com/Packages/com.unity.entities@6.7/api/Unity.Entities.EntityManager.Instantiate.html). In a command buffer "only the root is allocated at record time"; the children are known [after playback](https://docs.unity3d.com/Packages/com.unity.entities@6.7/api/Unity.Entities.EntityCommandBuffer.Instantiate.html), from the root's list.
- Only the root has the list, so a child copied alone comes without its children, and what it names in the prefab stays the prefab's (read in the source).
- Changed later ([changelog](https://docs.unity3d.com/Packages/com.unity.entities@6.7/changelog/CHANGELOG.html)):
  - 1.4: an entity without a list that names itself now names its copy. Before, it kept the original, "inconsistent and surprising".
  - 1.0: a command buffer may no longer change a prefab's entities, and says so at playback.
  - 1.0: `EntityPrefabReference`, a reference loaded when asked for, so that a prefab is not baked again into each scene that uses it.
- A file with a component the program does not have [throws](https://github.com/needle-mirror/com.unity.entities/blob/4630ff54/Unity.Entities/Serialization/SerializeUtility.cs), "Cannot find TypeIndex for type hash". The hash changes with the component's layout.

## Unity GameObjects

- `Object.Instantiate` copies any object with its children, from an asset or from a living scene, and ["doesn't create a prefab connection"](https://docs.unity3d.com/6000.3/Documentation/ScriptReference/Object.Instantiate.html). Overloads take the position, rotation and parent. Overrides, variants and nesting are the editor's.
- **Its best-known trap is a prefab that names itself.** A spawner's field that holds its own prefab holds, in the copy, the copy: "all local references you've set inside the prefab will be adjusted to match the new clone" ([forum, 2010](https://discussions.unity.com/t/reference-to-prefab-changing-to-clone-self-reference/420496)). The prefab and its root entity are one thing there, so the rule for ids catches the reference to the prefab too. The way round is to keep the reference in another object.
- Materials are shared, but reading `Renderer.material` quietly makes the object its own, which the game must [destroy itself](https://docs.unity3d.com/6000.3/Documentation/ScriptReference/Renderer-material.html).
- Nesting and variants came in 2018.3, and [changed the workflow and the editor's API](https://docs.unity3d.com/2018.3/Documentation/Manual/UpgradeGuide20183.html). An override whose field was since renamed stays in the file as [unused](https://docs.unity3d.com/6000.3/Documentation/Manual/UnusedOverrides.html); [`FormerlySerializedAs`](https://docs.unity3d.com/6000.3/Documentation/ScriptReference/Serialization.FormerlySerializedAsAttribute.html) names a field's old name.

## Bevy 0.20.1

It has two systems, and is moving from the first to the second.

**The old one**, [`bevy_world_serialization`](https://github.com/bevyengine/bevy/blob/v0.20.1/crates/bevy_world_serialization/src/dynamic_world.rs), called scenes [until 0.19](https://bevy.org/learn/migration-guides/0-18-to-0-19/), is an asset that holds a world, or a list of entities, and is still what glTF loads into.

- A component says which of its fields are entities with `#[entities]`, or with a `map_entities` of its own ([map_entities.rs](https://github.com/bevyengine/bevy/blob/v0.20.1/crates/bevy_ecs/src/entity/map_entities.rs)).
- An id that is not in the scene becomes a new id that is never alive. It was left as it was until 0.11, and then could name "some random entity" of the world it was loaded into ([#4793](https://github.com/bevyengine/bevy/issues/4793), [#7335](https://github.com/bevyengine/bevy/pull/7335)).
- Went wrong: a refactor stopped the mapping being called at all, with no error ([#18956](https://github.com/bevyengine/bevy/issues/18956)); entities inside a map in a component come out wrong ([#10995](https://github.com/bevyengine/bevy/issues/10995), open); writing a scene into a world skips the parent's hook, so its children list is missing ([#23258](https://github.com/bevyengine/bevy/issues/23258), open).
- An unregistered component, or an unknown field, [fails the load](https://github.com/bevyengine/bevy/blob/v0.20.1/crates/bevy_reflect/src/serde/de/registrations.rs) with the names it expected.

**The new one**, BSN, [came in 0.19](https://bevy.org/news/bevy-0-19/), June 2026 ([#23413](https://github.com/bevyengine/bevy/pull/23413)). A scene is a description outside the world, written in code with the `bsn!` macro.

- Entities are named with `#Name`, and a component's field takes a name of the scene, a living entity or none, three things kept apart in the type ([template.rs](https://github.com/bevyengine/bevy/blob/v0.20.1/crates/bevy_ecs/src/template.rs)).
- A change is a patch: the scene, then the fields that differ, `@enemy() Health { max: 200 }`. One scene goes inside another the same way.
- It spawns at once and errors if something it needs is not loaded, or is queued until it is. An event for "this copy and all its children are there" came only [in 0.20](https://bevy.org/news/bevy-0-20/).
- Its file format, `.bsn`, is in no release: the parser was [merged in October 2026](https://github.com/bevyengine/bevy/pull/26043), the loader is to follow.

## Godot 4.8

- [`PackedScene`](https://github.com/godotengine/godot/blob/4.8-stable/doc/classes/PackedScene.xml) is a resource outside the tree with one root: arrays of names, values and nodes, each with its parent's place ([packed_scene.cpp](https://github.com/godotengine/godot/blob/4.8-stable/scene/resources/packed_scene.cpp)). `instantiate()` makes the nodes and gives the root. Of all here it is the nearest to cog's settled shape, though it can also be packed from living nodes.
- A reference is a path from node to node. A property typed as a node is kept as a path and resolved after all the nodes are made, in arrays and dictionaries too; a path that leads nowhere becomes null.
- **Sharing.** Resources are shared by every copy unless marked [`resource_local_to_scene`](https://github.com/godotengine/godot/blob/4.8-stable/doc/classes/Resource.xml), when each copy gets its own. The flag is called [counter-intuitive](https://github.com/godotengine/godot-proposals/issues/1848), was ignored in arrays and dictionaries [until 2024](https://github.com/godotengine/godot/issues/71243), and in part [still is](https://github.com/godotengine/godot/issues/97400).
- **Arguments.** Copies are changed by setting properties before the root goes into the tree. [Passing arguments in the call](https://github.com/godotengine/godot-proposals/issues/1513) has 129 votes, open since 2020.
- **Two scenes that name each other** ([#24146](https://github.com/godotengine/godot/issues/24146), open since 2018). The file fails to load as one that names something missing, and the scenes then do not open in the editor. The same in [#80981](https://github.com/godotengine/godot/issues/80981), [#84037](https://github.com/godotengine/godot/issues/84037), [#109771](https://github.com/godotengine/godot/issues/109771) and, as references that come out null, [#104769](https://github.com/godotengine/godot/issues/104769). [Allowing it](https://github.com/godotengine/godot-proposals/issues/7363) has 87 votes. Users keep the path as a string and load it at use.
- **Names.** An outer scene keeps its changes to an inner one by path, so a rename inside lost them ([#19520](https://github.com/godotengine/godot/issues/19520), 2018) until 4.6 wrote a number for each node as well ([#106837](https://github.com/godotengine/godot/pull/106837)). Exported references are [still dropped](https://github.com/godotengine/godot/issues/120820) on a rename, and the numbers [change when a GLB is imported again](https://github.com/godotengine/godot/issues/117605). In code, [`%Name`](https://docs.godotengine.org/en/4.7/tutorials/scripting/scene_unique_nodes.html) finds a node wherever it was moved within its scene.
- **File.** [`.tscn`](https://docs.godotengine.org/en/4.7/engine_details/file_formats/tscn.html) is text of its own form, with defaults left out, or `.scn`, binary. An unknown node type gives a plain node and a warning; the editor keeps what it did not know and writes it back, since 2022, to ["no longer cause data loss"](https://github.com/godotengine/godot/pull/60597). An unknown property is ignored in silence.

## Defold 1.14.2

- A prefab is a file, of one object or of a collection of them, and a [factory](https://defold.com/manuals/factory/) component in the world holds it. The collection is only the file's: a copy is so many separate objects ([collection factory](https://defold.com/manuals/collection-factory/)).
- **References are addresses, not ids.** Every object of a copy gets the copy's own prefix, and a relative address, `gun`, leads within the copy, an absolute one, `/manager`, outside ([addressing](https://defold.com/manuals/addressing/)). So nothing is remapped.
- `collectionfactory.create(url, position, rotation, properties, scale)` returns a table from each object's id in the file to its id in the copy, and `properties` is a table by the same ids. Only scripts' properties can be changed this way; [changing any](https://github.com/defold/defold/issues/3908) has been asked for since 2019.
- A prefab that spawns itself, or two that spawn each other: the [loader refuses the loop](https://github.com/defold/defold/blob/1.14.2/engine/resource/src/resource_preloader.cpp), unless the factory is marked *Load Dynamically*, when [it keeps the path alone](https://github.com/defold/defold/blob/1.14.2/engine/gamesys/src/gamesys/resources/res_factory.cpp) and what it names is loaded later, when asked for or at the first copy. The refusal's message was once [unreadable](https://github.com/defold/defold/issues/5909).
- Went wrong: the prefix clashed with [collections placed by hand](https://github.com/defold/defold/issues/3805), reported in 2019 and [fixed this month](https://github.com/defold/defold/pull/14024), after 1.14.2; a sprite spawned in an update is [drawn a frame late](https://github.com/defold/defold/issues/10244).

## O3DE

- **Its file is the nearest to [#2149](https://github.com/dvoyni/cog/issues/2149)'s:** JSON with one `ContainerEntity`, `Entities` by alias, and `Instances`, each with the `Source` file of a prefab inside and `Patches` to it, in JSON Patch's form ([docs](https://docs.o3de.org/docs/engine-dev/architecture/prefabs/)). A component has its `$type`, a reference is an alias, `"Parent Entity": "ContainerEntity"`, and defaults are left out.
- The build turns it into a flat binary, the "spawnable", with prefabs inside copied in.
- A game spawns [all of it, or a list of places in it](https://github.com/o3de/o3de/blob/c72d584e1bf0124cbaa91a8604c72a88fcfdd2fa/Code/Framework/AzFramework/AzFramework/Spawnable/SpawnableEntitiesInterface.h). The call is queued; one callback gets the entities before they go live, to change them, another after.
- All the new ids are made first, so that a reference forward works, and then every entity field that reflection finds is replaced ([SpawnableEntitiesManager.cpp](https://github.com/o3de/o3de/blob/c72d584e1bf0124cbaa91a8604c72a88fcfdd2fa/Code/Framework/AzFramework/AzFramework/Spawnable/SpawnableEntitiesManager.cpp)). A reference to an entity not in this call goes to the last one spawned from that place, or to the first that will be.
- A prefab inside itself, by any way round, is [refused with its path](https://github.com/o3de/o3de/blob/c72d584e1bf0124cbaa91a8604c72a88fcfdd2fa/Code/Framework/AzToolsFramework/AzToolsFramework/Prefab/PrefabLoader.cpp).
- A field with no match in the component is [skipped and reported](https://github.com/o3de/o3de/blob/c72d584e1bf0124cbaa91a8604c72a88fcfdd2fa/Code/Framework/AzCore/AzCore/Serialization/Json/JsonDeserializer.cpp).
- Went wrong: these prefabs replaced an older system, slices, last of them outside the UI converted in 2025, and the UI [is still on it](https://github.com/o3de/o3de/issues/19910). Components were first keyed in the file by number, `Component_[1438000288113878947]`, and later [by type name](https://github.com/o3de/o3de/pull/15256), so that patches can be read.

## EnTT 4.0.0

It has no prefabs. Its loader into a living registry keeps a map from the file's ids to the world's, and the game [replaces the ids in its components itself](https://github.com/skypjack/entt/blob/v4.0.0/docs/md/entity.md).

## What bears on what is settled

- **"A component may hold a prefab" and "a dependency cycle fails the load"** ([architecture.md, Resources](../architecture.md)) meet where a prefab names itself, or two name each other: an asteroid that splits, a spawner that spawns spawners. Where they come from files, by the rule as it stands, the load that closes the loop fails, as in Godot and Defold.
- **A prefab as a handle, not an entity,** keeps clear of Unity's trap: the rule for ids never touches a handle, so a component that holds its own prefab still holds it in the copy.
- **Pointing ids at the copy in a game's own components** needs to know where in the component they lie. A component in cog is so many bytes, and flecs, where that is so too, points none.
- **A left-out part's reference becomes none** is cog's own rule. The others have no none here because their prefab's entity exists, or because they allow parts to be spawned one after another.
- **An id inside a prefab must not pass for a living one.** Bevy changed twice for this.

## A recommendation

Marked as such; the choices are the owner's.

1. Describe a component's entity fields when it is registered, as offsets, and let that one description serve the copy, the file and saves.
2. Keep "a prefab of a prefab" as a reference that does not make the load wait or fail: a component's prefab as a path loaded beside, not a dependency that can close a cycle. Nesting, which copies one into the other, may go on refusing a cycle, with the path round it in the message.
3. Give the copy's ids as a list in the prefab's order, with a way to find an entity's place by its name, once, outside the loop.
4. In the file, name components and fields, never number them, and fail on an unknown one with its name.
