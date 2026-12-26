// The GPU mirror of the chunks that draw (architecture.md, Scene, Instancing; api.md, scene): per-entity data in a
// storage buffer per column render reads, copied at a frame's first draw only for the chunks stamped since.
//
// A kept query, of read-only terms, finds the chunks whose entities carry cog_world_transform and cog_mesh. Each such
// chunk has a range of its table's capacity of slots, the same in every column's buffer, given from the free ranges,
// first fit, or past the last one, and given back when the chunk no longer draws, its neighbours merged. A sync matches
// the query's chunks with those of the last by their blocks, sorted, so a chunk moved to another table, or a block
// freed and allocated again for another, takes a range of its own.
//
// A chunk new to its range copies every column. After that, its world transforms are copied where its
// cog_world_transform was stamped since its last copy, its entity rows where its cog_scene_entity was, which the update
// stamps only where a row changed (entity.c), and its sprites' cog_sprite_data, or else its texts' cog_text_data, as it
// is, where it was stamped, in the chunks carrying it. A still entity thus uploads nothing after its first frame. A
// device loss, or the buffers outgrown, makes the buffers again and copies every chunk. Chunks copied whose rows follow
// one another in a buffer go to gfx gathered in one update: on the web each update costs the browser's answers to its
// error scopes, about 30 us, which for thousands of moving entities a chunk at a time was most of a frame.
//
// Each instance component a material names has a buffer too, of its size per slot, which a sync copies a chunk's into
// where the chunk is new to its range or its value was stamped since: the chunk's column of the component, else zeros,
// which only a row arriving or leaving changes. A component named for the first time makes the buffers again, so every
// chunk is copied into its buffer as into the others'.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

// Each column's slot size.
static const uint32_t slot_sizes[SCENE_COLUMN_COUNT] = {
    [SCENE_COLUMN_WORLD] = sizeof(cog_mat4),
    [SCENE_COLUMN_ENTITY] = sizeof(scene_gpu_entity),
    [SCENE_COLUMN_SPRITE_OR_TEXT] = sizeof(cog_sprite_data),
};

static_assert(sizeof(scene_gpu_animations) == 48);
static_assert(sizeof(scene_gpu_entity) == 80 && offsetof(scene_gpu_entity, animations) == 16 &&
              offsetof(scene_gpu_entity, layers) == 64, "CogEntity's layout");
static_assert(sizeof(cog_text_data) == sizeof(cog_sprite_data), "texts share the sprites' binding");

// A chunk's range: its block, the table it was given for and its capacity, its first slot, and the world's version at
// its last copy, 0 for none yet.
typedef struct range {
    cog_chunk_head *chunk;
    const cog_table *table;
    uint32_t start, capacity;
    uint64_t copied;
} range;

// A free run of slots.
typedef struct run {
    uint32_t start, count;
} run;

// The buffer of an instance component, of its size per slot, and what the last sync uploaded to it.
typedef struct instance_column {
    cog_component component;
    uint32_t size;
    cog_gfx_buffer buffer;
    scene_upload upload;
} instance_column;

// A chunk the query gave, by its block, with its place in the query's order.
typedef struct found {
    cog_chunk_head *chunk;
    uint32_t at;
} found;

struct scene_mirror {
    cog_world world;
    cog_query query;
    cog_gfx_buffer buffers[SCENE_COLUMN_COUNT];
    uint32_t capacity; // slots each buffer holds
    uint32_t end;      // the first slot never given
    uint64_t losses;   // the device losses taken at the last sync
    // The ranges, sorted by block, and a second array the next sync's are sorted into.
    range *ranges, *next;
    uint32_t range_count, range_capacity;
    run *free; // sorted by start, none touching another
    uint32_t free_count, free_capacity;
    // The last sync's chunks, each one's first slot, and what it uploaded.
    const cog_chunk *chunks;
    uint32_t *starts;
    found *found;
    uint32_t chunk_count, chunk_capacity;
    scene_upload uploads[SCENE_COLUMN_COUNT];
    instance_column *instances; // in the order materials first named their components
    uint32_t instance_count, instance_capacity;
    char *gathered; // the rows of the update being copied
    size_t gathered_capacity;
};

scene_mirror *scene_mirror_make(cog_world world) {
    const cog_term terms[] = {
        [SCENE_MIRROR_WORLD] = {scene_components.world_transform, COG_TERM_READONLY},
        [SCENE_MIRROR_MESH] = {scene_components.mesh, COG_TERM_READONLY},
        [SCENE_MIRROR_ENTITY] = {scene_components.entity, COG_TERM_READONLY},
        [SCENE_MIRROR_MATERIAL] = {scene_components.material, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [SCENE_MIRROR_BOUNDS] = {scene_components.bounds, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [SCENE_MIRROR_ANIMATION] = {scene_components.animation_state, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [SCENE_MIRROR_SPRITE] = {scene_components.sprite_data, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [SCENE_MIRROR_TEXT] = {scene_components.text_data, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [SCENE_MIRROR_DRAW_ORDER] = {scene_components.draw_order, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [SCENE_MIRROR_ATLAS] = {scene_components.atlas, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    };

    scene_mirror *mirror = core_api->alloc_zero(sizeof *mirror);
    mirror->world = world;
    mirror->query = ecs_api->query_create(world, terms, sizeof terms / sizeof *terms);
    return mirror;
}

static void destroy_buffers(scene_mirror *mirror) {
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) gfx_api->buffer_destroy(mirror->buffers[i]);
    memset(mirror->buffers, 0, sizeof mirror->buffers);
    for (uint32_t i = 0; i < mirror->instance_count; i++) {
        gfx_api->buffer_destroy(mirror->instances[i].buffer);
        mirror->instances[i].buffer = (cog_gfx_buffer){};
    }
}

void scene_mirror_free(scene_mirror *mirror) {
    scene_query_destroy(mirror->world, mirror->query);
    destroy_buffers(mirror);
    core_api->free(mirror->ranges);
    core_api->free(mirror->next);
    core_api->free(mirror->free);
    core_api->free(mirror->starts);
    core_api->free(mirror->found);
    core_api->free(mirror->instances);
    core_api->free(mirror->gathered);
    core_api->free(mirror);
}

// Ranges.

// count slots: the first free run that holds them, else past the last range.
static uint32_t take(scene_mirror *mirror, uint32_t count) {
    for (uint32_t i = 0; i < mirror->free_count; i++) {
        run *r = &mirror->free[i];
        if (r->count < count) continue;
        uint32_t start = r->start;
        r->start += count;
        r->count -= count;
        if (!r->count) memmove(r, r + 1, (--mirror->free_count - i) * sizeof *r);
        return start;
    }
    uint32_t start = mirror->end;
    mirror->end += count;
    return start;
}

// Gives count slots from start back, merged with the free runs they touch.
static void give_back(scene_mirror *mirror, uint32_t start, uint32_t count) {
    uint32_t i = 0;
    while (i < mirror->free_count && mirror->free[i].start < start) i++;
    bool after = i > 0 && mirror->free[i - 1].start + mirror->free[i - 1].count == start;
    bool before = i < mirror->free_count && start + count == mirror->free[i].start;
    if (after && before) {
        mirror->free[i - 1].count += count + mirror->free[i].count;
        memmove(&mirror->free[i], &mirror->free[i + 1], (--mirror->free_count - i) * sizeof *mirror->free);
    } else if (after) {
        mirror->free[i - 1].count += count;
    } else if (before) {
        mirror->free[i].start = start;
        mirror->free[i].count += count;
    } else {
        if (mirror->free_count == mirror->free_capacity) {
            mirror->free_capacity = mirror->free_capacity ? mirror->free_capacity * 2 : 16;
            mirror->free = core_api->realloc(mirror->free, mirror->free_capacity * sizeof *mirror->free);
        }
        memmove(&mirror->free[i + 1], &mirror->free[i], (mirror->free_count++ - i) * sizeof *mirror->free);
        mirror->free[i] = (run){start, count};
    }
}

static int by_block(const void *a_, const void *b_) {
    const found *a = a_, *b = b_;
    return a->chunk < b->chunk ? -1 : a->chunk > b->chunk;
}

// The table holding chunk, through its first row's entity.
static const cog_table *table_of(const cog_world_head *world, const cog_chunk *chunk) {
    return cog_world_record(world, cog_chunk_ids(chunk)[0])->table;
}

// Matches the query's count chunks with the last sync's ranges, by block, into mirror->next, then mirror->ranges: a
// chunk the last sync had under the same table keeps its range, the others' are given back, and each chunk new to a
// range gets one. After, mirror->ranges[i] is the range of the query's chunk mirror->found[i].at.
static void match(scene_mirror *mirror, const cog_world_head *world, const cog_chunk *chunks, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) mirror->found[i] = (found){chunks[i].base, i};
    if (count) qsort(mirror->found, count, sizeof *mirror->found, by_block);
    if (count > mirror->range_capacity) {
        mirror->range_capacity = count;
        mirror->ranges = core_api->realloc(mirror->ranges, count * sizeof *mirror->ranges);
        mirror->next = core_api->realloc(mirror->next, count * sizeof *mirror->next);
    }
    uint32_t kept = 0, old = 0;
    for (uint32_t i = 0; i < count; i++) {
        cog_chunk_head *chunk = mirror->found[i].chunk;
        const cog_table *table = table_of(world, &chunks[mirror->found[i].at]);
        for (; old < mirror->range_count && mirror->ranges[old].chunk < chunk; old++)
            give_back(mirror, mirror->ranges[old].start, mirror->ranges[old].capacity);
        range *r = &mirror->next[kept++];
        if (old < mirror->range_count && mirror->ranges[old].chunk == chunk && mirror->ranges[old].table == table &&
            mirror->ranges[old].capacity == table->capacity) {
            *r = mirror->ranges[old++];
        } else {
            if (old < mirror->range_count && mirror->ranges[old].chunk == chunk) {
                give_back(mirror, mirror->ranges[old].start, mirror->ranges[old].capacity);
                old++;
            }
            // Given once every range let go is back.
            *r = (range){.chunk = chunk, .table = table, .capacity = table->capacity, .start = UINT32_MAX};
        }
    }
    for (; old < mirror->range_count; old++) give_back(mirror, mirror->ranges[old].start, mirror->ranges[old].capacity);
    range *swap = mirror->ranges;
    mirror->ranges = mirror->next;
    mirror->next = swap;
    mirror->range_count = count;
    for (uint32_t i = 0; i < count; i++)
        if (mirror->ranges[i].start == UINT32_MAX) mirror->ranges[i].start = take(mirror, mirror->ranges[i].capacity);
}

// Makes the buffers, of room for every range, where there are none or they are outgrown, and then copies every chunk.
static void make_buffers(scene_mirror *mirror) {
    if (mirror->buffers[0].id && mirror->end <= mirror->capacity) return;
    uint32_t capacity = mirror->capacity ? mirror->capacity : 256;
    while (capacity < mirror->end) capacity *= 2;
    destroy_buffers(mirror);
    mirror->capacity = capacity;
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++)
        mirror->buffers[i] = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE,
                                               (cog_bytes){nullptr, (size_t)capacity * slot_sizes[i]});
    for (uint32_t i = 0; i < mirror->instance_count; i++)
        mirror->instances[i].buffer = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE,
                                                             (cog_bytes){nullptr, (size_t)capacity * mirror->instances[i].size});
    for (uint32_t i = 0; i < mirror->range_count; i++) mirror->ranges[i].copied = 0;
}

// Copying.

// The most bytes one update copies, unless a single chunk's rows are more.
constexpr uint32_t most_copied = 256 * 1024;

// A buffer being synced: a column's, or an instance component's.
typedef struct target {
    cog_gfx_buffer buffer;
    uint32_t size; // a slot's
    scene_upload *upload;
    cog_component component;         // whose stamps tell a change
    const instance_column *instance; // NULL for a column
    scene_column column;
} target;

// Where a chunk's rows of a target are read, stride bytes apart; zeros for NULL.
typedef struct source {
    const char *rows;
    size_t stride;
} source;

// Whether chunk, r's, holds rows of to that changed since r's last copy, and where they are.
static bool find_changed(const target *to, const range *r, const cog_chunk *chunk, source *from) {
    cog_component component = to->component;
    if (to->instance) {
        // A chunk without the component is told by its meshes, and its rows are zeros.
        *from = (source){cog_table_column(r->table, chunk->base, component), to->size};
        if (!from->rows) component = scene_components.mesh;
    } else if (to->column == SCENE_COLUMN_WORLD) {
        const cog_world_transform *worlds = cog_chunk_column(chunk, SCENE_MIRROR_WORLD);
        *from = (source){(const char *)&worlds->matrix, sizeof *worlds};
    } else if (to->column == SCENE_COLUMN_ENTITY) {
        *from = (source){cog_chunk_column(chunk, SCENE_MIRROR_ENTITY), to->size};
    } else {
        // Only chunks that carry cog_sprite_data, or else cog_text_data, copy it, read as the C struct lays it out.
        *from = (source){cog_chunk_column(chunk, SCENE_MIRROR_SPRITE), to->size};
        if (!from->rows) {
            *from = (source){cog_chunk_column(chunk, SCENE_MIRROR_TEXT), to->size};
            component = scene_components.text_data;
        }
        if (!from->rows) return false;
    }
    return !r->copied || cog_chunk_version(r->table, chunk->base, component) > r->copied;
}

// Copies count rows of from, each size bytes, into bytes.
static void gather(char *bytes, source from, uint32_t count, uint32_t size) {
    if (!from.rows)
        memset(bytes, 0, (size_t)count * size);
    else if (from.stride == size)
        memcpy(bytes, from.rows, (size_t)count * size);
    else
        for (uint32_t row = 0; row < count; row++)
            memcpy(bytes + (size_t)row * size, from.rows + row * from.stride, size);
}

// Copies what changed of a target in every chunk, chunks whose rows follow one another in the buffer as one update: an
// update costs far more than its bytes on the web, whose browser is asked and answers for each.
static void sync_target(scene_mirror *mirror, const target *to, const cog_chunk *chunks) {
    uint32_t most = most_copied / to->size, count = mirror->range_count;
    for (uint32_t i = 0; i < count;) {
        const range *first = &mirror->ranges[i];
        const cog_chunk *chunk = &chunks[mirror->found[i].at];
        source from;
        if (!find_changed(to, first, chunk, &from)) {
            i++;
            continue;
        }
        uint32_t held = chunk->count > most ? chunk->count : most, rows = 0;
        if (mirror->gathered_capacity < (size_t)held * to->size) {
            mirror->gathered_capacity = (size_t)held * to->size;
            core_api->free(mirror->gathered);
            mirror->gathered = core_api->alloc(mirror->gathered_capacity);
        }
        do {
            gather(mirror->gathered + (size_t)rows * to->size, from, chunk->count, to->size);
            rows += chunk->count;
            to->upload->chunks++;
            if (++i == count) break;
            chunk = &chunks[mirror->found[i].at];
        } while (mirror->ranges[i].start == first->start + rows && rows + chunk->count <= held &&
                 find_changed(to, &mirror->ranges[i], chunk, &from));
        size_t size = (size_t)rows * to->size;
        gfx_api->buffer_update(to->buffer, (uint64_t)first->start * to->size, (cog_bytes){mirror->gathered, size});
        to->upload->updates++;
        to->upload->entities += rows;
        to->upload->bytes += size;
    }
}

// Keeps a column of each instance component materials name that mirror has none of yet, of its size, and lets go of
// the buffers where it took one, so they are made again with its own.
static void keep_instance_columns(scene_mirror *mirror) {
    uint32_t count = scene_instance_components(nullptr, 0);
    if (count == mirror->instance_count) return;
    if (count > mirror->instance_capacity) {
        mirror->instances = core_api->realloc(mirror->instances, count * sizeof *mirror->instances);
        mirror->instance_capacity = count;
    }
    // Those named since the count was taken wait for the next sync.
    cog_component *named = core_api->alloc(count * sizeof *named);
    scene_instance_components(named, count);
    destroy_buffers(mirror);
    for (uint32_t i = mirror->instance_count; i < count; i++) {
        mirror->instances[i] = (instance_column){.component = named[i]};
        ecs_api->component_info(named[i], nullptr, &mirror->instances[i].size);
    }
    mirror->instance_count = count;
    core_api->free(named);
}

void scene_mirror_sync(scene_mirror *mirror, const char *call) {
    memset(mirror->uploads, 0, sizeof mirror->uploads);
    for (uint32_t i = 0; i < mirror->instance_count; i++) mirror->instances[i].upload = (scene_upload){};
    const cog_world_head *world = ecs_api->world_head(mirror->world, call);
    if (!world) return;
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(mirror->query, &count);
    if (count > mirror->chunk_capacity) {
        mirror->chunk_capacity = count;
        mirror->starts = core_api->realloc(mirror->starts, count * sizeof *mirror->starts);
        mirror->found = core_api->realloc(mirror->found, count * sizeof *mirror->found);
    }
    match(mirror, world, chunks, count);
    // Those made before a device loss went with it.
    if (gfx_api->lost_since(&mirror->losses)) destroy_buffers(mirror);
    keep_instance_columns(mirror);
    make_buffers(mirror);
    const cog_component stamped[] = {
        [SCENE_COLUMN_WORLD] = scene_components.world_transform,
        [SCENE_COLUMN_ENTITY] = scene_components.entity,
        [SCENE_COLUMN_SPRITE_OR_TEXT] = scene_components.sprite_data,
    };
    for (int c = 0; c < SCENE_COLUMN_COUNT; c++)
        sync_target(mirror, &(target){.buffer = mirror->buffers[c], .size = slot_sizes[c],
                                      .upload = &mirror->uploads[c], .component = stamped[c], .column = c}, chunks);
    for (uint32_t c = 0; c < mirror->instance_count; c++) {
        instance_column *column = &mirror->instances[c];
        sync_target(mirror, &(target){.buffer = column->buffer, .size = column->size, .upload = &column->upload,
                                      .component = column->component, .instance = column}, chunks);
    }
    for (uint32_t i = 0; i < count; i++) {
        mirror->ranges[i].copied = cog_world_version(world);
        mirror->starts[mirror->found[i].at] = mirror->ranges[i].start;
    }
    mirror->chunks = chunks;
    mirror->chunk_count = count;
}

const cog_chunk *scene_mirror_chunks(const scene_mirror *mirror, const uint32_t **starts, uint32_t *count) {
    *starts = mirror->starts;
    *count = mirror->chunk_count;
    return mirror->chunks;
}

cog_gfx_bind scene_mirror_binding(const scene_mirror *mirror, scene_column column) {
    return (cog_gfx_bind){.buffer = mirror->buffers[column], .size = (uint64_t)mirror->capacity * slot_sizes[column]};
}

cog_gfx_bind scene_mirror_instance_binding(const scene_mirror *mirror, cog_component component) {
    for (uint32_t i = 0; component && i < mirror->instance_count; i++) {
        const instance_column *column = &mirror->instances[i];
        if (column->component == component && column->buffer.id)
            return (cog_gfx_bind){.buffer = column->buffer, .size = (uint64_t)mirror->capacity * column->size};
    }
    return scene_mirror_binding(mirror, SCENE_COLUMN_WORLD);
}

const scene_upload *scene_mirror_uploads(const scene_mirror *mirror) {
    return mirror->uploads;
}

scene_upload scene_mirror_instance_uploads(const scene_mirror *mirror, cog_component component) {
    for (uint32_t i = 0; i < mirror->instance_count; i++)
        if (mirror->instances[i].component == component) return mirror->instances[i].upload;
    return (scene_upload){};
}
