// The GPU mirror of the chunks that draw (architecture.md, Scene, Instancing; api.md, scene): per-entity data in a
// storage buffer per column render reads, copied at a frame's first draw only for the chunks stamped since.
//
// A kept query, of read-only terms, finds the chunks whose entities carry cog_world_transform and COG_MESH. Each such
// chunk has a range of its table's capacity of slots, the same in every column's buffer, given from the free ranges,
// first fit, or past the last one, and given back when the chunk no longer draws, its neighbours merged. A sync matches
// the query's chunks with those of the last by their blocks, sorted, so a chunk moved to another table, or a block
// freed and allocated again for another, takes a range of its own.
//
// A chunk new to its range copies every column. After that, its world transforms are copied where its
// cog_world_transform was stamped since its last copy, and its layers where its cog_visibility was, or, without one,
// where its COG_MESH was, as a row arriving or leaving stamps every column, and its sprites' cog_sprite_data, or else
// its texts' cog_text_data, as it is, where it was stamped, in the chunks carrying it. An entity's animations are
// packed into the frame's animation data, which moves their data offsets as what plays changes, so each sync computes
// every chunk's, keeps a copy of what it uploaded, and copies a chunk's where they differ. A still entity thus uploads
// nothing after its first frame. A device loss, or the buffers outgrown, makes the buffers again and copies every
// chunk.
//
// Each instance component a material names has a buffer too, of its size per slot, which a sync copies a chunk's into
// where the chunk is new to its range or its value was stamped since: the chunk's column of the component, else the
// first bytes of its column of the legacy instance data's stand-in, where its stamp counts instead, else zeros, which
// only a row arriving or leaving changes. A component named for the first time makes the buffers again, so every chunk
// is copied into its buffer as into the others'.

#include "core/core.h"
#include "ecs/ecs.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

#include <stdlib.h>
#include <string.h>

// Each column's slot size.
static const uint32_t slot_sizes[COG_SCENE_COLUMN_COUNT] = {
    [COG_SCENE_COLUMN_WORLD] = sizeof(cog_mat4),
    [COG_SCENE_COLUMN_LAYERS] = sizeof(uint32_t),
    [COG_SCENE_COLUMN_ANIMATION] = sizeof(cog_scene_gpu_animations),
    [COG_SCENE_COLUMN_SPRITE_OR_TEXT] = sizeof(cog_sprite_data),
};

static_assert(sizeof(cog_scene_gpu_animations) == 48);
static_assert(sizeof(cog_text_data) == sizeof(cog_sprite_data), "texts share the sprites' binding");

// A chunk's range: its block, the table it was given for and its capacity, its first slot, the world's version at its
// last copy, 0 for none yet, and the rows of its range whose animations on the GPU are the copy's.
typedef struct range {
    ecs_chunk *chunk;
    ecs_table *table;
    uint32_t start, capacity;
    uint64_t copied;
    uint32_t animated;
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
    cog_scene_upload upload;
} instance_column;

// A chunk the query gave, by its block, with its place in the query's order.
typedef struct found {
    ecs_chunk *chunk;
    uint32_t at;
} found;

struct cog_scene_mirror {
    cog_world world;
    cog_query query;
    cog_gfx_buffer buffers[COG_SCENE_COLUMN_COUNT];
    uint32_t capacity; // slots each buffer holds
    uint32_t end;      // the first slot never given
    uint64_t losses;   // the device losses taken at the last sync
    // The ranges, sorted by block, and a second array the next sync's are sorted into.
    range *ranges, *next;
    uint32_t range_count, range_capacity;
    run *free; // sorted by start, none touching another
    uint32_t free_count, free_capacity;
    cog_scene_gpu_animations *animations; // by slot: what the GPU holds where a range's animated rows say so
    // The last sync's chunks, each one's first slot, and what it uploaded.
    const cog_chunk *chunks;
    uint32_t *starts;
    found *found;
    uint32_t chunk_count, chunk_capacity;
    cog_scene_upload uploads[COG_SCENE_COLUMN_COUNT];
    instance_column *instances; // in the order materials first named their components
    uint32_t instance_count, instance_capacity;
};

static const cog_term terms[] = {
    [COG_SCENE_MIRROR_WORLD] = {COG_WORLD_TRANSFORM, COG_TERM_READONLY},
    [COG_SCENE_MIRROR_MESH] = {COG_MESH, COG_TERM_READONLY},
    [COG_SCENE_MIRROR_MATERIAL] = {COG_MATERIAL, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    [COG_SCENE_MIRROR_VISIBILITY] = {COG_VISIBILITY, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    [COG_SCENE_MIRROR_BOUNDS] = {COG_BOUNDS, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    [COG_SCENE_MIRROR_ANIMATION] = {COG_ANIMATION_STATE, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    [COG_SCENE_MIRROR_SPRITE] = {COG_SPRITE_DATA, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    [COG_SCENE_MIRROR_TEXT] = {COG_TEXT_DATA, COG_TERM_READONLY | COG_TERM_OPTIONAL},
};

cog_scene_mirror *cog_scene_mirror_make(cog_world world) {
    cog_scene_mirror *mirror = cog_alloc_zero(sizeof *mirror);
    mirror->world = world;
    mirror->query = cog_query_create(world, terms, sizeof terms / sizeof *terms);
    return mirror;
}

static void destroy_buffers(cog_scene_mirror *mirror) {
    for (int i = 0; i < COG_SCENE_COLUMN_COUNT; i++) cog_gfx_buffer_destroy(mirror->buffers[i]);
    memset(mirror->buffers, 0, sizeof mirror->buffers);
    for (uint32_t i = 0; i < mirror->instance_count; i++) {
        cog_gfx_buffer_destroy(mirror->instances[i].buffer);
        mirror->instances[i].buffer = (cog_gfx_buffer){};
    }
}

void cog_scene_mirror_free(cog_scene_mirror *mirror) {
    cog_query_destroy(mirror->query);
    destroy_buffers(mirror);
    cog_free(mirror->ranges);
    cog_free(mirror->next);
    cog_free(mirror->free);
    cog_free(mirror->animations);
    cog_free(mirror->starts);
    cog_free(mirror->found);
    cog_free(mirror->instances);
    cog_free(mirror);
}

// Ranges.

// count slots: the first free run that holds them, else past the last range.
static uint32_t take(cog_scene_mirror *mirror, uint32_t count) {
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
static void give_back(cog_scene_mirror *mirror, uint32_t start, uint32_t count) {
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
            mirror->free = cog_realloc(mirror->free, mirror->free_capacity * sizeof *mirror->free);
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
static ecs_table *table_of(ecs_world *world, const cog_chunk *chunk) {
    return ecs_entity_record(world, ecs_chunk_ids(chunk->base)[0])->table;
}

// Matches the query's count chunks with the last sync's ranges, by block, into mirror->next, then mirror->ranges: a
// chunk the last sync had under the same table keeps its range, the others' are given back, and each chunk new to a
// range gets one. After, mirror->ranges[i] is the range of the query's chunk mirror->found[i].at.
static void match(cog_scene_mirror *mirror, ecs_world *world, const cog_chunk *chunks, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) mirror->found[i] = (found){chunks[i].base, i};
    if (count) qsort(mirror->found, count, sizeof *mirror->found, by_block);
    if (count > mirror->range_capacity) {
        mirror->range_capacity = count;
        mirror->ranges = cog_realloc(mirror->ranges, count * sizeof *mirror->ranges);
        mirror->next = cog_realloc(mirror->next, count * sizeof *mirror->next);
    }
    uint32_t kept = 0, old = 0;
    for (uint32_t i = 0; i < count; i++) {
        ecs_chunk *chunk = mirror->found[i].chunk;
        ecs_table *table = table_of(world, &chunks[mirror->found[i].at]);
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
static void make_buffers(cog_scene_mirror *mirror) {
    if (mirror->buffers[0].id && mirror->end <= mirror->capacity) return;
    uint32_t capacity = mirror->capacity ? mirror->capacity : 256;
    while (capacity < mirror->end) capacity *= 2;
    destroy_buffers(mirror);
    mirror->animations = cog_realloc(mirror->animations, capacity * sizeof *mirror->animations);
    mirror->capacity = capacity;
    for (int i = 0; i < COG_SCENE_COLUMN_COUNT; i++)
        mirror->buffers[i] = cog_gfx_buffer_create(cog_new_resource_id(), COG_GFX_BUFFER_STORAGE,
                                              (cog_bytes){nullptr, (size_t)capacity * slot_sizes[i]});
    for (uint32_t i = 0; i < mirror->instance_count; i++)
        mirror->instances[i].buffer = cog_gfx_buffer_create(cog_new_resource_id(), COG_GFX_BUFFER_STORAGE,
                                                            (cog_bytes){nullptr, (size_t)capacity * mirror->instances[i].size});
    for (uint32_t i = 0; i < mirror->range_count; i++) mirror->ranges[i].copied = mirror->ranges[i].animated = 0;
}

// Copying.

// The version table's chunk last stamped component with, 0 where table lacks it.
static uint64_t stamped(const ecs_table *table, const ecs_chunk *chunk, cog_component component) {
    for (uint32_t i = 0; i < table->component_count; i++)
        if (table->components[i] == component) return chunk->versions[i];
    return 0;
}

// Copies count slots of slot_size bytes from bytes into r's range of buffer, adding them to upload.
static void copy_into(cog_gfx_buffer buffer, uint32_t slot_size, cog_scene_upload *upload, const range *r,
                      uint32_t count, const void *bytes) {
    size_t size = (size_t)count * slot_size;
    cog_gfx_buffer_update(buffer, (uint64_t)r->start * slot_size, (cog_bytes){bytes, size});
    upload->chunks++;
    upload->entities += count;
    upload->bytes += size;
}

// Copies count slots of column from bytes into r's range.
static void copy(cog_scene_mirror *mirror, cog_scene_column column, const range *r, uint32_t count, const void *bytes) {
    copy_into(mirror->buffers[column], slot_sizes[column], &mirror->uploads[column], r, count, bytes);
}

// Copies what of chunk, r's, column holds where it changed since r's last copy, gathered in arena where it is not
// chunk's own column of the component.
static void copy_instances(instance_column *column, const range *r, const cog_chunk *chunk, cog_arena *arena) {
    ecs_chunk *block = chunk->base;
    ecs_table *table = r->table;
    const char *own = ecs_chunk_column(table, block, column->component);
    cog_component standin = cog_scene_legacy_instance();
    const char *legacy = own ? nullptr : ecs_chunk_column(table, block, standin);
    uint64_t version = stamped(table, block, own ? column->component : legacy ? standin : COG_MESH);
    if (r->copied && version <= r->copied) return;
    if (own) {
        copy_into(column->buffer, column->size, &column->upload, r, chunk->count, own);
        return;
    }
    unsigned char *bytes = memset(cog_arena_alloc(arena, (size_t)chunk->count * column->size, 16), 0,
                                  (size_t)chunk->count * column->size);
    uint32_t cut = column->size < cog_scene_legacy_instance_size ? column->size : cog_scene_legacy_instance_size;
    for (uint32_t row = 0; legacy && row < chunk->count; row++)
        memcpy(bytes + (size_t)row * column->size, legacy + (size_t)row * cog_scene_legacy_instance_size, cut);
    copy_into(column->buffer, column->size, &column->upload, r, chunk->count, bytes);
}

// Copies what of chunk, r's, changed since its last copy, each column gathered in arena.
static void copy_chunk(cog_scene_mirror *mirror, range *r, const cog_chunk *chunk, const cog_scene_animation_data *data,
                       cog_arena *arena, const char *call) {
    ecs_chunk *block = chunk->base;
    bool fresh = !r->copied;
    if (fresh || stamped(r->table, block, COG_WORLD_TRANSFORM) > r->copied) {
        const cog_world_transform *worlds = cog_chunk_column(chunk, COG_SCENE_MIRROR_WORLD);
        cog_mat4 *matrices = COG_ARENA_ALLOC_ARRAY(arena, cog_mat4, chunk->count);
        for (uint32_t row = 0; row < chunk->count; row++) matrices[row] = worlds[row].matrix;
        copy(mirror, COG_SCENE_COLUMN_WORLD, r, chunk->count, matrices);
    }
    const cog_visibility *visibilities = cog_chunk_column(chunk, COG_SCENE_MIRROR_VISIBILITY);
    // Without cog_visibility, only a row arriving or leaving, which stamps every column, changes them.
    uint64_t layers_stamped = stamped(r->table, block, visibilities ? COG_VISIBILITY : COG_MESH);
    if (fresh || layers_stamped > r->copied) {
        uint32_t *layers = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, chunk->count);
        for (uint32_t row = 0; row < chunk->count; row++) layers[row] = visibilities ? visibilities[row].layers : 1;
        copy(mirror, COG_SCENE_COLUMN_LAYERS, r, chunk->count, layers);
    }
    // Only chunks that carry cog_sprite_data, or else cog_text_data, copy it, read as the C struct lays it out.
    const void *sprites = cog_chunk_column(chunk, COG_SCENE_MIRROR_SPRITE);
    const void *shown = sprites ? sprites : cog_chunk_column(chunk, COG_SCENE_MIRROR_TEXT);
    if (shown && (fresh || stamped(r->table, block, sprites ? COG_SPRITE_DATA : COG_TEXT_DATA) > r->copied))
        copy(mirror, COG_SCENE_COLUMN_SPRITE_OR_TEXT, r, chunk->count, shown);
    const cog_animation_state *states = cog_chunk_column(chunk, COG_SCENE_MIRROR_ANIMATION);
    // Without cog_animation_state, its rows are zero, as uploaded already.
    if (!states && chunk->count <= r->animated) return;
    cog_scene_gpu_animations *animations = COG_ARENA_ALLOC_ARRAY(arena, cog_scene_gpu_animations, chunk->count);
    memset(animations, 0, chunk->count * sizeof *animations);
    for (uint32_t row = 0; states && row < chunk->count; row++)
        animations[row] = cog_scene_animations_of(&states[row], data, call);
    cog_scene_gpu_animations *held = &mirror->animations[r->start];
    if (chunk->count > r->animated || memcmp(held, animations, chunk->count * sizeof *animations)) {
        memcpy(held, animations, chunk->count * sizeof *animations);
        if (chunk->count > r->animated) r->animated = chunk->count;
        copy(mirror, COG_SCENE_COLUMN_ANIMATION, r, chunk->count, animations);
    }
}

// Keeps a column of each instance component materials name that mirror has none of yet, of its size, and lets go of
// the buffers where it took one, so they are made again with its own.
static void keep_instance_columns(cog_scene_mirror *mirror) {
    uint32_t count = cog_scene_instance_components(nullptr, 0);
    if (count == mirror->instance_count) return;
    if (count > mirror->instance_capacity) {
        mirror->instances = cog_realloc(mirror->instances, count * sizeof *mirror->instances);
        mirror->instance_capacity = count;
    }
    // Those named since the count was taken wait for the next sync.
    cog_component *named = cog_alloc(count * sizeof *named);
    cog_scene_instance_components(named, count);
    destroy_buffers(mirror);
    for (uint32_t i = mirror->instance_count; i < count; i++)
        mirror->instances[i] = (instance_column){.component = named[i], .size = ecs_component_size(named[i])};
    mirror->instance_count = count;
    cog_free(named);
}

void cog_scene_mirror_sync(cog_scene_mirror *mirror, const cog_scene_animation_data *data, const char *call) {
    memset(mirror->uploads, 0, sizeof mirror->uploads);
    for (uint32_t i = 0; i < mirror->instance_count; i++) mirror->instances[i].upload = (cog_scene_upload){};
    ecs_world *world = ecs_world_use(mirror->world, call);
    if (!world) return;
    uint32_t count;
    const cog_chunk *chunks = cog_query_chunks(mirror->query, &count);
    if (count > mirror->chunk_capacity) {
        mirror->chunk_capacity = count;
        mirror->starts = cog_realloc(mirror->starts, count * sizeof *mirror->starts);
        mirror->found = cog_realloc(mirror->found, count * sizeof *mirror->found);
    }
    match(mirror, world, chunks, count);
    // Those made before a device loss went with it.
    if (cog_gfx_lost_since(&mirror->losses)) destroy_buffers(mirror);
    keep_instance_columns(mirror);
    make_buffers(mirror);
    cog_arena *arena = cog_get_thread_arena();
    for (uint32_t i = 0; i < count; i++) {
        range *r = &mirror->ranges[i];
        uint32_t at = mirror->found[i].at;
        size_t mark = cog_arena_mark(arena);
        copy_chunk(mirror, r, &chunks[at], data, arena, call);
        for (uint32_t c = 0; c < mirror->instance_count; c++)
            copy_instances(&mirror->instances[c], r, &chunks[at], arena);
        cog_arena_reset_to(arena, mark);
        r->copied = world->version;
        mirror->starts[at] = r->start;
    }
    mirror->chunks = chunks;
    mirror->chunk_count = count;
}

const cog_chunk *cog_scene_mirror_chunks(const cog_scene_mirror *mirror, const uint32_t **starts, uint32_t *count) {
    *starts = mirror->starts;
    *count = mirror->chunk_count;
    return mirror->chunks;
}

cog_gfx_bind cog_scene_mirror_binding(const cog_scene_mirror *mirror, cog_scene_column column) {
    return (cog_gfx_bind){.buffer = mirror->buffers[column], .size = (uint64_t)mirror->capacity * slot_sizes[column]};
}

cog_gfx_bind cog_scene_mirror_instance_binding(const cog_scene_mirror *mirror, cog_component component) {
    for (uint32_t i = 0; component && i < mirror->instance_count; i++) {
        const instance_column *column = &mirror->instances[i];
        if (column->component == component && column->buffer.id)
            return (cog_gfx_bind){.buffer = column->buffer, .size = (uint64_t)mirror->capacity * column->size};
    }
    return cog_scene_mirror_binding(mirror, COG_SCENE_COLUMN_WORLD);
}

const cog_scene_upload *cog_scene_mirror_uploads(const cog_scene_mirror *mirror) {
    return mirror->uploads;
}

cog_scene_upload cog_scene_mirror_instance_uploads(const cog_scene_mirror *mirror, cog_component component) {
    for (uint32_t i = 0; i < mirror->instance_count; i++)
        if (mirror->instances[i].component == component) return mirror->instances[i].upload;
    return (cog_scene_upload){};
}
