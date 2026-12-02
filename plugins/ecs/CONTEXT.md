# ECS

The ECS is Cog's entity component system: worlds of entities whose data lives in plain, pointer-free components, worked on by systems that run as kernel tasks. It knows nothing about networking, rendering or any other consumer. This glossary records its domain language; the kernel's own terms (resource, task, job, lock set) are in [kernel/CONTEXT.md](../../kernel/CONTEXT.md).

## Worlds and entities

**World**:
One set of entities and their components inside a kernel, named by its world ID. A kernel may hold several worlds.
_Avoid_: Scene, registry, kernel

**World ID**:
A type that names a world, such as `type Game [2]uint64`. Its values are the world's component masks, one per entity, so its size bounds how many component types the world holds.
_Avoid_: World tag, mask type

**World name**:
The short name of a world's ID type, `Game` for `type Game [2]uint64`, by which an agent's tools name the world.

**Entity**:
An identity in one world: an index and a generation. It holds no data itself.
_Avoid_: Object, actor, handle

**Allocation range**:
The span of indices a world hands out to new entities, or refs to new refs. Indices outside it are only ever placed, as a mirror places the server's.

**Shrink**:
Giving back the memory a world holds past what is in use, after its working size has dropped. It ends the observation window first in a world that observes.
_Avoid_: Compact, trim, garbage collect

**Reservation**:
An entity taken from the world for a later spawn. It is not alive until a commit spawns it.

## Data

**Component**:
A pointer-free value type attached to entities. Each component type has one store per world.
_Avoid_: Property, field, attribute

**Component name**:
The name a component type is known by in its world, which saves use. It stays when the Go type is renamed or moved.

**Marker**:
An empty struct embedded in a component to say what it is rather than what it holds, such as transient or replicated.
_Avoid_: Tag, attribute, annotation

**Schema**:
What a world holds, described without its types: each component's name, markers and fields, and each refs' name.
_Avoid_: Reflection, metadata

**Store**:
All values of one component type in one world, and the unit a system locks.
_Avoid_: Pool, table, column, archetype

**Ref**:
A pointer-free, stable handle to a value of any type kept outside the stores: text, a list, a mesh, anything a component cannot hold. Many components may hold one ref; setting its value keeps the handle, so none of them changes. Once released, every copy reads nothing.
_Avoid_: Pointer, reference, asset

**Refs**:
All refs to values of one type in one world, and the unit a system locks for them.
_Avoid_: Arena, heap, blob store

**Keyed refs**:
Refs found by a key their values give, at most one per key, such as meshes by asset path or texts by themselves. Putting a value returns the ref of its key, or makes one.
_Avoid_: Interned refs, auto refs, cache

## Saves

**Save**:
A world's entities, their components and its refs, written as JSON. Loading a save adds them to a world, under new indices.
_Avoid_: Snapshot, dump

**Transient**:
A component or refs left out of saves.

## Systems

**System**:
A function of a fixed form (kernel, arg, then parameters, returning a result) that is registered as a kernel task.
_Avoid_: Handler, job, behaviour

**System parameter**:
A value a system takes whose type declares, at registration, the locks it needs: a query, a delta query, a store, commands, the world, or a kernel resource handle.

**Query**:
A system parameter that walks every entity holding a set of components. A pointer term writes its component, a value term reads a copy.
_Avoid_: View, filter, iterator

**Optional term**:
A query component an entity may lack: the entity matches either way, and the query tells whether it has one.
_Avoid_: Maybe, nullable term

**Delta query**:
A system parameter that walks the entities with a delta in one of its components this observation window, among those that have or had every one of them, giving each component's value now, its value as of the reset, and its delta.

**Barrier**:
A write on a world, which excludes every other system of that world while it runs. Structural and type-erased work happens under it.

## Change detection

**Observed store**:
A store a delta query reads. Only observed stores pay for change detection.

**Delta**:
What happened to one entity's component since the last observation reset: none, added, changed or removed. A component written back to its value as of the reset has none.
_Avoid_: Change, event, diff, dirty mark

**Ref delta**:
What happened to one ref since the last observation reset: added, changed or released, with its value. Refs keep no shadow, so a set to the same value is a change.

**Shadow**:
An observed store's copy of each value as of the last observation reset, which a delta query's previous values come from.

**Observation window**:
What an observer can see: deltas made by systems that ran before it since the last observation reset.

**Observation reset**:
The system that ends an observation window: it brings every shadow up to date and frees despawned indices. Its first run turns observation on; a world it never runs in observes nothing. The user decides where it runs.
_Avoid_: Flush, clear, frame end

## Commands

**Command buffer**:
A resource holding recorded changes to a world, its entities, components and refs, to be applied together later. A world may have several, each a distinct type.
_Avoid_: Queue, deferred list

**Lane**:
One producing system's own part of a command buffer, which it appends to without contention.

**Commit**:
Applying a command buffer's records to its world, then emptying its lanes. It runs in a system the user writes.
_Avoid_: Drain, flush, apply
