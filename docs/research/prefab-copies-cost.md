# What copies of a prefab cost

For [prefab: what copies cost, by the hundred, through command buffers as they are and by a path of ecs' own](https://github.com/dvoyni/cog/issues/2144), 2026-12-26, at cog b7e7384e with Zig 0.17.1. The choices are made in [what a prefab is](https://github.com/dvoyni/cog/issues/2146) and [how a game makes copies](https://github.com/dvoyni/cog/issues/2147).

Every number is measured here, unless marked **read**, with its source. Times are milliseconds on one thread, medians unless two are given, *least / median*. KB are of 1000 bytes. *Native* is ReleaseFast on Linux; *web* is ReleaseSmall in Chromium.

## In short

- **Most of the time is scene's first update, not the copying.** 1000 copies of 50, so 50,000 entities, take 4.2 ms to record and drain one entity at a time, 1.1 grouped by component set, and 0.5 by a path of ecs' own. The update after takes 13.3 ms whichever way they came. On the web: 6.9, 1.9 and 0.7, then 21 to 28.
- **So ecs' own path alone saves a fifth of the whole,** 17.4 to 13.7 ms, against one creation for each entity, and next to nothing, 14.3 to 13.7, against grouped creations.
- **Command buffers as they are cannot make grouped copies right.** A creation copies its values before it gives its ids, so a link between two entities needs a second command, and siblings of different component sets come out in the wrong order under their parent. A creation for each entity has neither fault.
- **A small addition mends both:** ids reserved ahead, in the prefab's order, and creations that take them. It drains fastest of all and records about twice as slowly as ecs' own: 0.6 ms in all.
- **What cuts the update is what the copies carry.** With the components scene adds to every node already in the prefab, it falls from 13.3 to 7.5 ms; with each node's sibling and child links filled in too, to 3.6, and on the web from 28.2 to 6.5. The links need a change of a few lines in scene's tree.
- **Memory:** ecs' own path records 0.45 MB for the 50,000, the others 5 to 7.6 MB, which the world's pool of buffers keeps. A prefab's values are best kept packed: in whole 16 KiB chunks one of 10 entities would take 49 KB in place of 1.8.

## The ways

| | |
|---|---|
| **Each** | One creation for each entity, parents before children. A link to an entity not made yet is set by a command after. |
| **Grouped** | One creation for each set of components, its values gathered for all copies. Its ids come back only then, so `cog_node` and the game's links follow in a `set` for each set. |
| **Bare, then added** | All entities made empty in one creation, in the prefab's order, then each component added. A grouped way with today's calls that keeps siblings in order. |
| **Reserved** | *Changes ecs.* Ids reserved first, in the prefab's order, then grouped creations given them, their links already right. |
| **Own** | *Changes ecs.* One command holds the prefab, the count, the ids and what the roots are given. The drain writes rows straight into chunks. |
| **Own, derived in it** | The same, the prefab also carrying `cog_world_transform`, and on meshes `cog_bounds` and scene's private `cog_scene_entity`, zeroed. |
| **Own, linked too** | *Changes scene.* The same, with all five links of `cog_node` filled in, as scene would link them. |

## 1000 copies of 50

50,000 entities in three sets of components.

| Native | Record | Drain | First update | All three | The next update |
|---|---|---|---|---|---|
| Each | 2.94 / 3.04 | 1.13 / 1.15 | 13.1 / 13.3 | **17.4** | 1.70 |
| Grouped, siblings out of order | 0.40 / 0.42 | 0.66 / 0.67 | 12.9 / 13.2 | **14.3** | 1.71 |
| Bare, then added | 0.39 / 0.41 | 5.05 / 5.16 | 13.1 / 13.3 | **18.8** | 1.70 |
| Reserved | 0.37 / 0.38 | 0.21 / 0.21 | 13.1 / 13.3 | **13.8** | 1.69 |
| Own | 0.17 / 0.17 | 0.29 / 0.31 | 13.1 / 13.3 | **13.7** | 1.69 |
| Own, derived in it | 0.17 / 0.17 | 0.41 / 0.42 | 7.40 / 7.52 | **8.1** | 0.02 |
| Own, linked too | 0.17 / 0.17 | 0.53 / 0.55 | 3.58 / 3.61 | **4.3** | 0.02 |

| Web | Record | Drain | First update | All three | The next update |
|---|---|---|---|---|---|
| Each | 4.67 / 4.69 | 2.18 / 2.20 | 28.1 / 28.2 | **35.1** | 2.62 |
| Grouped, siblings out of order | 0.56 / 0.58 | 1.27 / 1.30 | 21.1 / 21.3 | **23.1** | 2.62 |
| Bare, then added | 0.56 / 0.57 | 9.42 / 9.50 | 28.1 / 28.3 | **38.3** | 2.62 |
| Reserved | 0.52 / 0.54 | 0.23 / 0.24 | 28.1 / 28.2 | **29.0** | 2.62 |
| Own | 0.29 / 0.29 | 0.35 / 0.37 | 28.1 / 28.2 | **28.9** | 2.61 |
| Own, derived in it | 0.29 / 0.29 | 0.51 / 0.53 | 17.6 / 17.8 | **18.6** | 0.05 |
| Own, linked too | 0.29 / 0.29 | 0.66 / 0.67 | 6.43 / 6.47 | **7.4** | 0.05 |

*Record* includes gathering the values, *drain* the submit. *The next update* is of a world where nothing moved: rows that gained components read as changed once more.

- **Grouped is faster on the web only because its order is wrong:** its ids come out sorted as the chunks are, so the sort in scene's tree finds its work done. That is read from the code and the two times, not measured apart.
- **One call for each copy** in place of one for all, by ecs' own path: 0.58 ms in place of 0.48 natively, 0.84 in place of 0.66 on the web. For 1000 copies of one entity, 0.070 in place of 0.013.

## The other cases

Record and drain together, then the first update.

| Native | 1000 of 1 | 1000 of 10 | One of 5000 |
|---|---|---|---|
| Each | 0.086 + 0.27 | 0.82 + 2.47 | 0.45 + 1.44 |
| Grouped | 0.027 + 0.27 | 0.23 + 2.47 | 0.11 + 1.38 |
| Bare, then added | 0.127 + 0.27 | 1.10 + 2.48 | 0.57 + 1.44 |
| Reserved | 0.018 + 0.27 | 0.13 + 2.48 | 0.059 + 1.44 |
| Own | 0.013 + 0.27 | 0.096 + 2.48 | 0.047 + 1.44 |
| Own, derived in it | 0.016 + 0.13 | 0.12 + 1.35 | 0.066 + 0.83 |
| Own, linked too | 0.016 + 0.13 | 0.15 + 0.74 | 0.080 + 0.36 |

| Web | 1000 of 1 | 1000 of 10 | One of 5000 |
|---|---|---|---|
| Each | 0.140 + 0.46 | 1.34 + 5.24 | 0.70 + 3.22 |
| Grouped | 0.048 + 0.46 | 0.40 + 4.03 | 0.19 + 2.25 |
| Bare, then added | 0.227 + 0.46 | 1.97 + 5.24 | 1.03 + 3.22 |
| Reserved | 0.025 + 0.46 | 0.18 + 5.24 | 0.075 + 3.23 |
| Own | 0.020 + 0.46 | 0.14 + 5.24 | 0.065 + 3.21 |
| Own, derived in it | 0.025 + 0.21 | 0.17 + 3.23 | 0.085 + 2.13 |
| Own, linked too | 0.025 + 0.21 | 0.20 + 1.32 | 0.105 + 0.64 |

One copy of 10 takes 1 µs each way and 3 µs of update natively, too little to tell the ways apart.

## Where the first update goes

1000 copies of 50.

| | Native | | | Web | | |
|---|---|---|---|---|---|---|
| | Own | Derived in it | Linked too | Own | Derived in it | Linked too |
| **Linking the nodes** (`tree.c`) | 4.12 | 4.15 | 0.27 | 11.96 | 12.03 | 0.75 |
| **Rows gaining `cog_scene_entity`** (`entity.c`) | 1.59 | 0 | 0 | 2.89 | 0 | 0 |
| **Rows gaining `cog_world_transform`, then `cog_bounds`** (`transform.c`) | 4.64 | 0.46 | 0.46 | 8.27 | 0.53 | 0.54 |
| **Deriving transforms and bounds** | 2.59 | 2.61 | 2.59 | 4.84 | 4.93 | 4.89 |
| **Filling `cog_scene_entity`** | 0.30 | 0.29 | 0.29 | 0.29 | 0.29 | 0.28 |

- **Linking** sorts the new nodes by their ids' generations, clears them, and links each under its parent. On the web the C library's `qsort` makes it 12 ms, but 4.9 where they come sorted.
- **A mesh's row moves three times** in its first update, once for each component it gains, entity by entity. A plain node's moves once.
- **Uploads** are 144 bytes for each entity with a mesh, the same for every way. For the 37,000 meshes of the 50,000: 0.28 ms native and 0.34 web as far as the device, with headless gfx; 1.9 ms with a real GPU, and 5.6 to 5.8 in Chromium with WebGPU in software.

## The first time

The first spawn in a new process or page, whose memory is new to it and whose WebAssembly the browser has not optimised yet: medians of 10 processes, or of 5 pages.

| 1000 copies of 50 | Native: record | Drain | Update | All | Web: record | Drain | Update | All |
|---|---|---|---|---|---|---|---|---|
| Each | 6.0 | 3.0 | 19.2 | **28.3** | 15.2 | 5.8 | 47.2 | **68.4** |
| Grouped | 3.3 | 2.5 | 18.7 | **24.5** | 7.2 | 4.3 | 41.9 | **53.4** |
| Reserved | 2.4 | 1.9 | 19.2 | **23.4** | 6.1 | 2.8 | 51.4 | **60.3** |
| Own | 0.7 | 1.9 | 18.7 | **21.4** | 1.0 | 3.1 | 51.5 | **55.7** |
| Own, derived in it | 0.7 | 4.7 | 8.6 | **14.0** | 1.0 | 7.3 | 29.7 | **38.0** |
| Own, linked too | 0.7 | 4.9 | 4.4 | **10.1** | 0.9 | 7.7 | 15.5 | **24.1** |

| One level of 5000 | Native, all | Web, all |
|---|---|---|
| Each | 2.7 | 9.4 |
| Grouped | 2.3 | 6.5 |
| Reserved | 2.2 | 7.5 |
| Own | 2.0 | 7.1 |
| Own, derived in it | 1.3 | 5.2 |
| Own, linked too | 0.7 | 2.9 |

## Memory

**What a prefab's values take,** in bytes, for the sets of components a game gives:

| Entities | Values alone | The sketch's, packed by component | With derived components | In whole 16 KiB chunks | As one creation for each entity |
|---|---|---|---|---|---|
| 1 | 96 | 368 | 588 | 16,384 | 144 |
| 10 | 928 | 1,764 | 3,284 | 49,152 | 1,392 |
| 50 | 4,672 | 6,004 | 13,364 | 49,152 | 7,008 |
| 5000 | 469,872 | 532,584 | 1,274,864 | 540,672 | 704,808 |

The sketch's holds, beyond the values, each row's entity, which entity each link names, and where each entity's subtree ends. These are native; the web's are 80 to 240 bytes less.

**What a buffer records for 50,000 entities:** each 7.1 MB, grouped 7.6, bare 6.5, reserved 5.1, own 0.45. A buffer grows by doubling and goes back to its world's pool as large as it got, and `world_shrink` frees chunks and tables, not buffers (**read**, `src/ecs/builtin/command.c` and `storage.c`).

**The world** takes 12.6 MB in chunks for the 50,000 after their first update, the same for every way. The rows' moves leave 6 empty tables behind, which the prefabs with derived components do not.

**Code:** the own path, a prefab made and freed included, is about 5 KB of WebAssembly before compression, the reserved way's part in it.

## What it takes, for the tickets after

- **An id that names a prefab's own entity** can be `{n + 1, 0}`. No living entity has generation 0, and every lookup already refuses it (**read**, `src/ecs/builtin/world.c`, `cog_world_record`), so it cannot be taken for a live id. The sketch uses it, and leaves every other id as it is.
- **ecs needs no tree.** With a prefab's entities in pre-order, an entity and all below it are a run of indices, and in each set a run of rows. The sketch copies a part so, by one number for each entity, where its subtree ends. Links to what is left out become `{0}`.
- **What the roots are given** has to be a field, not a whole component: `cog_node`'s parent alone, or the call would wipe the links below it. The sketch takes component, offset and size, so ecs still names nothing of scene's.
- **A command that names a prefab** must keep it until the drain, even if it is unloaded meanwhile. The sketch does not.
- **Ids come back copy by copy,** each copy's in the prefab's order, so entity `i` of copy `c` is `ids[c * n + i]`. Grouped gives them set by set.
- **A prefab with derived components** needs `cog_scene_entity`, which is private. Where a mesh is not ready at the first update, scene takes `cog_bounds` away again (**read**, `sort_meshes` in `src/scene/builtin/transform.c`), so that saving waits for the meshes. This was not measured: every mesh here was ready.
- **A copy linked ahead** goes against what `scene.h` says today, that a buffer gives a node "with its parent alone filled".

## How it was measured

- **Machine:** Ryzen 9 7950X3D, Linux, pinned with `taskset` to cores 0 to 3, one of them used, with another job on the machine.
- **Builds:** cog's own `zig build`, from a copy of the sources outside the repository, `-Doptimize=ReleaseFast`, and `-Dtarget=wasm32-wasi -Doptimize=ReleaseSmall`. The copy adds the own path to ecs, the change to scene's tree, and clock reads between the parts of `scene_api->update`. The other ways' code is as it was.
- **The web:** Playwright's Chromium, with a window on a virtual display. The page is cross-origin isolated, so its clock steps by 5 µs; without that it steps by 100.
- **Runs:** headless platform and gfx, on the real ecs and scene. In each new world a wave is spawned four times and destroyed after each; the tables are of the second to fourth. The ways take turns. Three runs of 14 s natively, two of 17 s on the web. For the 50,000 that is 63 samples a row natively and 24 on the web, and more for the smaller cases. The least is over all runs, the median that of the runs' medians.
- **The uploads with a device:** the same program on the builtin gfx, offscreen on the machine's GPU, and in Chromium on SwiftShader.
- **The prefabs:** a tree of up to four children a node. Inner nodes have `cog_transform` and `cog_node`; leaves `cog_mesh` and `cog_material` too; every tenth entity also a component of the game's of two ids, one of another entity in the copy, one of an entity outside. Sets of 13, 32 and 5 in the 50, and 1133, 3367 and 500 in the 5000. The one entity is a leaf. All copies go under one node.
- **The check:** before any timing, a digest of every copy's entities, all their components' bytes, with ids replaced by whom they name, after the first update. Every way gives the same as *each*, natively and on the web, in a new world and in a used one, but for *grouped*, whose siblings are out of order in the copies of 50 and of 5000. A part of a prefab, 21 of 50, was checked value by value, natively and on the web. With both changes, ecs' 96 tests and scene's 283 pass in ReleaseFast.
- **Not measured:** phones, other browsers, Windows, macOS, SIMD, copies recorded by several threads, entities that carry sprites or texts.

## The sketch

What ecs offers, in a private header:

```c
// A field holding an entity id, in a component. A value {n + 1, 0} in it names the prefab's own entity n.
typedef struct ecs_prefab_field { cog_component component; uint32_t offset; } ecs_prefab_field;

// The entities of one set of components: their indices in the prefab, ascending, and each component's values, packed.
typedef struct ecs_prefab_rows {
    uint32_t count, component_count;
    const uint32_t *entities;
    const cog_component *components;
    const void *const *values;
} ecs_prefab_rows;

// entities in pre-order, so an entity and all below it are a run: ends[n] is the first index past n's.
ecs_prefab *ecs_prefab_make(uint32_t count, const uint32_t *ends, const ecs_prefab_rows *sets, uint32_t set_count,
                            const ecs_prefab_field *fields, uint32_t field_count);

// What the copies' roots are given over the prefab's: size bytes at offset of a component the root has, values holding
// one for each copy, packed.
typedef struct ecs_prefab_given { cog_component component; uint32_t offset, size; const void *values; } ecs_prefab_given;

// Records copies of prefab's entity first and all below it, their roots given given's. entities: copies runs of
// ends[first] - first ids, each in the prefab's order.
void ecs_command_buffer_copy_prefab(cog_command_buffer buffer, const ecs_prefab *prefab, uint32_t first, uint32_t copies,
                                    const ecs_prefab_given *given, uint32_t given_count, cog_entity *entities);
```

The drain's part. `ecs_chunk_with_room` is `storage.c`'s `chunk_with_room`, made visible.

```c
// Fills count rows of to with the period rows of from over and over, starting at its row phase: one or two copies of
// from, then what is filled already copied after itself, twice as much each time.
static void fill(uint8_t *to, const uint8_t *from, size_t size, uint32_t period, uint32_t phase, uint32_t count) {
    uint32_t head = period - phase < count ? period - phase : count;
    memcpy(to, from + phase * size, head * size);
    uint32_t filled = period < count ? period : count;
    memcpy(to + head * size, from, (filled - head) * size);
    while (filled < count) {
        uint32_t more = filled < count - filled ? filled : count - filled;
        memcpy(to + filled * size, to, more * size);
        filled += more;
    }
}

void ecs_prefab_place(ecs_world *world, const ecs_prefab *prefab, uint32_t first, uint32_t copies,
                      const ecs_prefab_given *given, uint32_t given_count, const cog_entity *ids) {
    uint32_t end = prefab->ends[first], entities = end - first;
    for (uint32_t s = 0; s < prefab->set_count; s++) {
        const prefab_set *set = &prefab->sets[s];
        uint32_t low = row_from(set, first), rows = row_from(set, end) - low;
        if (!rows) continue;
        const uint32_t *members = set->entities + low;
        bool holds_root = members[0] == first;
        ecs_table *table = ecs_table_get(world, set->components, set->component_count);
        uint32_t total = rows * copies;
        for (uint32_t done = 0; done < total;) {
            ecs_chunk *chunk = ecs_chunk_with_room(world, table);
            uint32_t at = chunk->count, count = table->layout.capacity - at;
            if (count > total - done) count = total - done;
            uint32_t copy = done / rows, phase = done % rows;

            for (uint32_t i = 0; i < set->component_count; i++) {
                size_t size = set->sizes[i];
                if (!size) continue;
                fill((uint8_t *)chunk + table->layout.offsets[i] + at * size, set->columns[i] + low * size, size, rows,
                     phase, count);
            }
            cog_entity *own = ecs_chunk_ids(chunk) + at;
            const cog_entity *copy_ids = ids + (size_t)copy * entities;
            for (uint32_t i = 0, row = phase; i < count; i++) {
                own[i] = copy_ids[members[row] - first];
                ecs_entity_place(world, own[i], table, chunk, at + i);
                if (++row == rows) row = 0, copy_ids += entities;
            }
            for (uint32_t r = 0; r < set->ref_count; r++) {
                const prefab_ref *ref = &set->refs[r];
                const uint32_t *targets = ref->targets + low;
                size_t size = set->sizes[ref->column];
                uint8_t *field = (uint8_t *)chunk + table->layout.offsets[ref->column] + at * size + ref->offset;
                copy_ids = ids + (size_t)copy * entities;
                for (uint32_t i = 0, row = phase; i < count; i++, field += size) {
                    if (targets[row]) {
                        uint32_t target = targets[row] - 1;
                        // Below first, or first itself: the copy's own; a part of the prefab left out: none.
                        cog_entity named = target >= first && target < end ? copy_ids[target - first] : (cog_entity){};
                        memcpy(field, &named, sizeof named);
                    }
                    if (++row == rows) row = 0, copy_ids += entities;
                }
            }
            // What the roots are given, over the prefab's.
            for (uint32_t i = 0; holds_root && i < given_count; i++) {
                uint32_t column = ecs_column_of(table, given[i].component);
                size_t size = set->sizes[column], part = given[i].size;
                uint8_t *to = (uint8_t *)chunk + table->layout.offsets[column] + at * size + given[i].offset;
                const uint8_t *from = (const uint8_t *)given[i].values + (size_t)(phase ? copy + 1 : copy) * part;
                for (uint32_t row = phase ? rows - phase : 0; row < count; row += rows, from += part)
                    memcpy(to + row * size, from, part);
            }
            chunk->count += count;
            done += count;
        }
    }
}
```

The change to scene's tree, in `link_arrivals`, where every new node's links were cleared:

```c
    // A new node keeps its children where they name it already, as a prefab's copy's do.
    for (uint32_t i = 0; i < count; i++) {
        cog_node *node = node_of(world, arrivals[i].entity), cleared = {};
        const cog_node *child = node->first_child.index ? node_of(world, node->first_child) : nullptr;
        if (child && cog_entity_equal(child->parent, arrivals[i].entity))
            cleared.first_child = node->first_child, cleared.last_child = node->last_child;
        *node = cleared;
    }
```

The nodes below a copy's root name each other already, so the settle finds them linked and passes them by; only the roots are left to link.

## A recommendation

Not a decision:

- **A command of ecs' own,** not grouped creations. Not for its speed alone, which is little beside the update's, but because today's commands cannot give the ids and the order right in one pass, and it records a sixteenth of the bytes.
- **All five links of `cog_node` filled in the prefab,** with the change to scene's tree. It is the largest single saving, and most of all on the web.
- **The derived components** are the next one. Whether the prefab carries them, or scene adds the three in one move, is worth its own look: the second would help every entity a game makes, not copies alone.
