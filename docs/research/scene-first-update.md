# What scene's first update of new entities can cost

For [scene: a new entity's first update made cheaper, moved once and sorted faster](https://github.com/dvoyni/cog/issues/2152), 2026-12-26, at cog b7e7384e with Zig 0.17.1. It follows [what copies of a prefab cost](https://github.com/dvoyni/cog/blob/research/prefab-copies-cost/docs/research/prefab-copies-cost.md) and uses its benchmark. The choice it serves was made in [how a game makes copies](https://github.com/dvoyni/cog/issues/2147): scene is made faster for every entity, not for a prefab's copies alone.

Every number is measured here, unless marked **read**, with its source. Times are milliseconds on one thread, *least / median* where two are given, else medians. *Native* is ReleaseFast on Linux; *web* is ReleaseSmall in Chromium.

## In short

- **The two ideas halve it.** After 1000 copies of 50, so 50,000 new entities, scene's first update falls from 13.3 ms to 6.5 natively, and from 29.0 to 11.7 on the web.
- **A third, small one closes most of the rest.** With each new node's neighbours looked up once while it is linked, it is 4.9 and 8.2. Links and derived components stored in the prefab reach 3.7 and 6.5 here, so what is left between them is 1.2 ms and 1.7.
- **It holds for every new entity.** Entities made by ordinary creations, one for each, gain as much as copies do.
- **The update after is almost free too:** 1.70 ms becomes 0.02, and 2.69 becomes 0.05, since what scene adds is now given before the tree settles.
- **A frame with nothing new costs what it did.**
- **ecs needs one new call,** an addition of several components at once. Ordering and linking need nothing of ecs.
- **Code:** 7.1 KB more WebAssembly for all three, 2.1 KB compressed.
- **Every result is the same** as the unpatched build's, and all tests run pass.

## The ways

| | |
|---|---|
| **Today** | scene as it is. |
| **Merge** | *Idea 2.* New nodes come as a few runs already in order, one for each table. The runs are merged, two at a time. One run is left as it is. |
| **Slots** | *Idea 2, another way.* Each new node is put in a slot by its generation, since no two share one. Falls back to `qsort` where the generations are more than four times as many as the nodes. |
| **One move** | *Idea 1.* `cog_scene_entity`, `cog_world_transform` and, where the mesh is ready, `cog_bounds` are given in one command. Each entity still moves by itself. |
| **Whole tables** | *Idea 1.* The same, but where the entities are all the rows of a table, they are copied column by column, and the table's chunks go to the pool. |
| **Early** | *Idea 1.* The same, done before the tree settles instead of after. |
| **Linked directly** | *A third, small one.* While linking, a new node's value is kept at hand, and its parent and the sibling before it are each looked up once. Its parents are not walked where it has no child yet. |
| **Asked once** | *Beyond the ticket, a probe.* Whether a mesh is ready, and its bounds, are asked once for a run of rows with one mesh. |
| **Linked prefab** | *The yardstick, not proposed.* The prefab holds the derived components and all five links. |

## 1000 copies of 50

The first update, and the one after it, in which nothing changed.

| | Native | The next | Web | The next |
|---|---|---|---|---|
| Today | 13.1 / **13.3** | 1.70 | 28.8 / **29.0** | 2.69 |
| Merge alone | 11.7 / 11.9 | 1.70 | 21.2 / 21.4 | 2.70 |
| Slots alone | 11.5 / 11.7 | 1.71 | 20.9 / 21.2 | 2.70 |
| One move alone | 9.4 / 9.5 | 0.22 | 22.2 / 22.4 | 0.64 |
| Whole tables alone | 7.8 / 7.9 | 0.23 | 19.0 / 19.2 | 0.64 |
| Whole tables, early | 7.8 / 7.9 | 0.02 | 19.1 / 19.3 | 0.05 |
| **Merge, whole tables, early** | 6.4 / **6.5** | 0.02 | 11.5 / **11.7** | 0.05 |
| **And linked directly** | 4.9 / **4.9** | 0.02 | 8.1 / **8.2** | 0.05 |
| The same with slots for merge | 4.6 / 4.7 | 0.02 | 7.8 / 7.9 | 0.05 |
| And asked once | 4.0 / 4.1 | 0.02 | 7.5 / 7.6 | 0.05 |
| Linked prefab, scene as today | 3.6 / 3.7 | 0.02 | 6.4 / 6.5 | 0.05 |

The entities of all rows but the last are made by a creation each. Made as copies, by ecs' own path, the first update takes the same: 13.4 and 4.9 natively, 28.9 and 8.2 on the web. With recording and draining, 1000 copies of 50 then take 5.4 ms natively and 8.9 on the web, against 4.4 and 7.4 for the linked prefab, whose copies hold more.

### Where it goes

| | Native | | | | Web | | | |
|---|---|---|---|---|---|---|---|---|
| | Today | Two ideas | Linked directly | Linked prefab | Today | Two ideas | Linked directly | Linked prefab |
| **Ordering and linking nodes** (`tree.c`) | 4.04 | 2.67 | 1.07 | 0.26 | 12.68 | 5.11 | 1.64 | 0.68 |
| **Giving what scene adds** | 5.80 | 0.40 | 0.41 | 0 | 10.54 | 0.80 | 0.76 | 0 |
| **Finding changed meshes** (`transform.c`) | 0.49 | 0.49 | 0.49 | 0.49 | 0.66 | 0.66 | 0.66 | 0.67 |
| **Deriving transforms and bounds** | 2.63 | 2.65 | 2.64 | 2.65 | 4.80 | 4.85 | 4.84 | 4.84 |
| **Filling `cog_scene_entity`** | 0.29 | 0.29 | 0.29 | 0.29 | 0.30 | 0.29 | 0.29 | 0.29 |

*Two ideas* is merge, whole tables and early. Today's giving and finding are timed as one, 6.29 and 11.20: the finding is taken to be what it is in the other columns, and the giving is the rest.

- **Ordering** is 1.4 ms of today's native time and 7.5 of the web's: that is what merging saves. On the web the C library's `qsort` is slow on runs it finds out of order.
- **Giving** falls 14 times, from three moves of an entity to one copy of its table's columns.
- **What is left is the deriving,** over half, and it is the same in every way, the linked prefab's too.

## The other cases

The first update, medians.

| Native | 1000 of 1 | 1000 of 10 | One of 5000 | 10,000 sprites |
|---|---|---|---|---|
| Today | 0.276 | 2.50 | 1.45 | 6.0 |
| Merge, whole tables, early | 0.119 | 1.20 | 0.76 | 3.9 |
| And linked directly | 0.101 | 0.95 | 0.49 | 3.7 |
| Linked prefab, scene as today | 0.131 | 0.76 | 0.36 | |

| Web | 1000 of 1 | 1000 of 10 | One of 5000 | 10,000 sprites |
|---|---|---|---|---|
| Today | 0.465 | 5.37 | 3.30 | 10.0 |
| Merge, whole tables, early | 0.225 | 2.22 | 1.34 | 6.7 |
| And linked directly | 0.180 | 1.59 | 0.83 | 6.2 |
| Linked prefab, scene as today | 0.210 | 1.31 | 0.64 | |

- **Single entities** end faster than the linked prefab does today, since a single root is still linked by scene.
- **Sprites** are entities with `cog_sprite` alone, each made by itself. 2.5 ms of what is left natively, and 4.1 on the web, is `sprite.c`, which these ideas do not touch: see below.

**Some meshes not ready.** 1000 copies of 50 where one entity in seven, if it has a mesh, has none that is ready. The two kinds share a table, so its entities move one by one, once each: 13.4 to 6.6 natively and 28.0 to 11.6 on the web, all three ideas in. The next update is free here too.

**Nodes in no order.** 50,000 entities given `cog_node` in a shuffled order, the worst for merging:

| Ordering and linking | Native | Web |
|---|---|---|
| Today | 6.2 | 9.8 |
| Merge | 5.4 | 6.6 |
| Slots | 1.7 | 3.8 |

So merging is never slower than today in what was tried. Slots win here by far, and by 0.25 ms in the ordinary case.

**A frame with nothing new.** The mean of 20 updates, in a world of the 50,000: 0.013 ms natively and 0.032 on the web, the same before and after. In a world of 1000: 0.001 and 0.003. scene asks as many queries as it did.

**Ten new entities in a frame,** each made by itself, in a world of the 50,000: 2.1 ms natively and 5.2 on the web, before and after. This is not the cost of new entities: see below.

## What needs changing

**In ecs' api,** one call, for idea 1. Its name is a sketch's:

```c
// command_buffer_add of several components, each entity moved once.
void (*command_buffer_add_components)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                                      const cog_component *components, const void *const *values, uint32_t component_count);
```

- It could also be `command_buffer_add` itself, given an array of components.
- **It names nothing of scene's,** and a game that adds several components to an entity gains by it too.
- **Whole tables need no call of their own.** The drain compares a table's ids with the ids given, and where they are the same, in order, moves the table. Every new entity of one set of components is in one table with only new ones, so scene's always are.
- Unity's Entities has the same kind of call, `AddComponent` with a `ComponentTypeSet` (**read**, [its manual](https://docs.unity3d.com/Packages/com.unity.entities@1.3/api/Unity.Entities.EntityManager.AddComponent.html)).

**In scene,** for idea 1: two queries in `transform.c` in place of one there and one in `entity.c`, and the giving moved before the tree's settle, after sprites and texts. For idea 2 and the linking, `tree.c` alone.

**What behaves otherwise:**

- **An entity whose row has room for one of the three but not all** gets none, where today it gets those that fit. Not tried.
- **Errors of an update** come in another order: a sprite's before a node's.
- **Fewer empty tables** are left behind: a world of the 50,000 has 8 tables in place of 12. Its chunks are as many, 771.

**What stays:** siblings in the order of their generations, `cog_bounds` only where a mesh is ready, and what a game's own queries see. A `CHANGED` query on each of `cog_transform`, `cog_node`, `cog_world_transform` and `cog_bounds`, and a `REMOVED` one on `cog_transform` and `cog_world_transform`, hand out as many rows as before, after the first two updates and after a third.

**Code size,** of the benchmark on the web, 622.0 KB before, 217.2 compressed with gzip:

| | More | Compressed |
|---|---|---|
| Merge, whole tables, early | 6.3 KB | 1.9 |
| And linked directly | 7.1 KB | 2.1 |
| Slots in place of merge | 6.9 KB | 2.1 |

Merging itself is 0.7 KB and linking directly 0.8. The sketch keeps a little code its changes leave unused, so the real one should be somewhat smaller.

## What else the profile shows

None of these is built, but for the second, as a probe.

- **A child added to a node derives everything below that node again.** Ten new entities under the parent of the 50,000 cost 2.1 ms natively and 5.2 on the web, nearly all of it deriving. The same ten as roots cost about 0.12 and 0.30. Linking stamps the parent's `cog_node`, and the update takes a stamped node for a moved one (**read**, `attach` in `src/scene/builtin/tree.c`, `scene_derived_update` in `transform.c`). A game that keeps its level under one node and makes a bullet a frame there pays it every frame. This is worth more than what is left of the first update.
- **A mesh is asked about row by row,** under a lock, twice an entity. Asking once for a run of one mesh saves 0.8 ms natively and 0.6 on the web of the first update. All meshes here are one and the same, the best case for it.
- **A sprite moves its entity four times** before this work starts, for its data, mesh, material and atlas, one entity at a time. The new call takes values, so one move would do. It is 2.5 of the 3.7 ms of 10,000 sprites. Texts do likewise (**read**, `src/scene/builtin/text.c`).
- **Components given at the creation itself,** by one component naming others it needs, as Bevy has it (**read**, [its documentation](https://docs.rs/bevy/latest/bevy/ecs/component/trait.Component.html)), would save at most the giving that is left: 0.4 ms natively and 0.8 on the web.

## How it was measured

- **Machine:** Ryzen 9 7950X3D, Linux, pinned with `taskset` to cores 0 to 3, one of them used. Load was about 1.5 of 32 threads, the benchmark's own among it; nothing else heavy ran.
- **Builds:** cog's own `zig build`, from a copy of the sources outside the repository, `-Doptimize=ReleaseFast`, and `-Dtarget=wasm32-wasi -Doptimize=ReleaseSmall`. One library holds every way, chosen by a switch as it runs, so the ways take turns in one process. *Today* is the unpatched code but for the switch: it gives the earlier work's 13.3 ms natively, and 29.0 on the web against its 28.2.
- **The web:** Playwright's Chromium, with a window on a virtual display, its page cross-origin isolated, so its clock steps by 5 µs.
- **Runs:** headless platform and gfx, on the real ecs and scene. In each new world a wave is spawned four times and destroyed after each; the tables are of the second to fourth. Three runs of about 25 s natively, three of about 35 s on the web: 27 samples a row natively and 18 on the web for the 50,000, more for the smaller cases. The unready and shuffled cases have two runs, 12 and 6 samples. The least is over all runs, the median that of the runs' medians.
- **The entities:** the earlier work's trees. Inner nodes have `cog_transform` and `cog_node`; leaves `cog_mesh` and `cog_material` too; every tenth entity also a component of the game's.
- **Code size:** the earlier work's benchmark linked with a library of each way alone, stripped.
- **The check:** the earlier work's digest of every entity's components and links, after the first update, for every way, in a new world and in a used one, natively and on the web, with entities made by creations, as copies, bare and then added to, with reserved ids, and with some meshes not ready. All are the same as *today*'s.
- **The tests,** on the copy with the two ideas and the linking on: ecs' 96, scene's 283, ui's 570, mcp's 40 and wickwalk's 31 pass in ReleaseFast and in Debug. On the web in ReleaseSmall, ecs', scene's and ui's pass, one of ecs' skipped. With a fault put into the whole tables' move on purpose, those of scene's tests about bounds did not end, so they do go through it. `check-headers` was not run, since `api.md` was not changed.
- **Not measured:** the first spawn in a new process or page, phones, other browsers, Windows, macOS, SIMD, a real GPU, texts, many different meshes, and entities placed by several buffers from several threads, whose generations interleave.

## The sketch

Ordering, in `tree.c`:

```c
// Orders arrivals by merging the runs they come in, two at a time: a table's new rows are one run most often. The
// ordered array, arrivals itself or one of the arena's.
static arrival *merge_runs(arrival *arrivals, uint32_t count) {
    uint32_t first = run_end(arrivals, 0, count);
    if (first == count) return arrivals;
    arrival *merged = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), arrival, count);
    while (first < count) {
        uint32_t to = 0;
        for (uint32_t start = 0; start < count;) {
            uint32_t a = start, middle = start ? run_end(arrivals, start, count) : first, b = middle;
            uint32_t end = run_end(arrivals, middle, count);
            while (a < middle && b < end)
                merged[to++] = arrives_after(&arrivals[a], &arrivals[b]) ? arrivals[b++] : arrivals[a++];
            memcpy(merged + to, arrivals + a, (middle - a) * sizeof *arrivals);
            to += middle - a;
            memcpy(merged + to, arrivals + b, (end - b) * sizeof *arrivals);
            to += end - b;
            start = end;
        }
        arrival *swapped = arrivals;
        arrivals = merged;
        merged = swapped;
        first = run_end(arrivals, 0, count);
    }
    return arrivals;
}
```

Linking, in `tree.c`, over arrivals cleared and in order, each holding its `cog_node`. The chunks new nodes are in are stamped once each as they are gathered:

```c
for (uint32_t i = 0; i < count; i++) {
    cog_entity entity = arrivals[i].entity, parent = arrivals[i].parent;
    const cog_record *record = parent.index ? cog_world_record(world, parent) : nullptr;
    cog_node *above = cog_record_value(record, scene_components.node);
    const char *refusal = nullptr;
    if (parent.index && !above) refusal = "is no node";
    // Only nodes this loop linked are below a new one, so with no child none is.
    else if (arrivals[i].node->first_child.index || cog_entity_equal(entity, parent))
        refusal = parent_refusal(world, entity, parent);
    if (refusal) { /* as today: a root */ }
    if (above) cog_record_stamp(record, scene_components.node, version);
    cog_entity *last = above ? &above->last_child : &tree->last_root;
    arrivals[i].node->parent = parent;
    arrivals[i].node->prev_sibling = *last;
    if (last->index) {
        const cog_record *before = cog_world_record(world, *last);
        cog_record_stamp(before, scene_components.node, version);
        ((cog_node *)cog_record_value(before, scene_components.node))->next_sibling = entity;
    } else {
        *(above ? &above->first_child : &tree->first_root) = entity;
    }
    *last = entity;
}
```

Moving a table, in ecs' `storage.c`. `rows_copy` copies rows column by column, and fills the columns only the target has from the values given or with zeros:

```c
void ecs_table_move(ecs_world *world, ecs_table *source, ecs_table *target, const ecs_given *given) {
    uint32_t given_row = given->row;
    for (uint32_t i = 0; i < source->chunk_count; i++) {
        ecs_chunk *from = source->chunks[i];
        for (uint32_t done = 0; done < from->count;) {
            ecs_chunk *to = ecs_chunk_with_room(world, target);
            uint32_t at = to->count, rows = target->layout.capacity - at;
            if (rows > from->count - done) rows = from->count - done;
            rows_copy(source, from, done, target, to, at, rows, given, given_row);
            for (uint32_t row = 0; row < rows; row++)
                ecs_entity_place(world, ecs_chunk_ids(to)[at + row], target, to, at + row);
            to->count += rows;
            done += rows;
            given_row += rows;
        }
        chunk_pool(world, from);
    }
    source->chunk_count = 0;
}
```

No removal is buffered: the target has every component the source has, so nothing is lost.

## A recommendation

Not a decision:

- **Both ideas, and the linking with them:** merge, whole tables given early, and nodes linked directly. Together they take 13.3 ms to 4.9 and 29.0 to 8.2, for every entity a game makes.
- **Merge rather than slots.** Slots are 0.25 ms faster in the ordinary case and much faster in a shuffled one, but need the generations close together and something else beside them where they are not. Merging alone is one way for all.
- **Links in the prefab need no second look for now.** They would save another 1.2 ms natively and 1.7 on the web for 50,000 entities at once, and copies alone would have it.
- **Next, a child added to a node should not derive all that is below it.** It is a ticket of its own, and it costs a game every frame it makes something, not once.
