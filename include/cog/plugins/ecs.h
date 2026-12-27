// cog/plugins/ecs.h: ecs's api: worlds, entities, components, queries and command buffers. Transcribed from
// docs/api.md, ecs; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_ECS_H
#define COG_PUBLIC_ECS_H

#include "../core.h"
#include "../math.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_world          { uint64_t id; } cog_world;
typedef struct cog_entity         { uint32_t index, generation; } cog_entity;   // {0} = none
typedef uint32_t                  cog_component;   // dense, in registration order; 0 = none
typedef struct cog_query          { uint64_t id; } cog_query;
typedef struct cog_command_buffer { uint64_t id; } cog_command_buffer;

// Queries: kept, made once. A term without flags requires its component.
#define COG_TERM_OPTIONAL (1u << 0)   // may lack it
#define COG_TERM_WITHOUT  (1u << 1)   // must lack it
#define COG_TERM_READONLY (1u << 2)   // its column is not stamped
#define COG_TERM_CHANGED  (1u << 3)   // only chunks where it changed since the query's previous walk
#define COG_TERM_REMOVED  (1u << 4)   // only rows that lost it, with their last values

typedef struct cog_term {
    cog_component component;
    uint32_t      flags;   // COG_TERM_*
} cog_term;

#define COG_NO_COLUMN UINT32_MAX   // a term's offset where the chunk's table lacks it, or excludes it

// A chunk of rows: the entity ids' column, then each term's, at offsets from base fixed per table. A term's stride is
// its component's size; a tag's column has size 0, at offset 0.
typedef struct cog_chunk {
    void           *base;        // the chunk's block
    uint32_t        count;       // rows 0..count-1, all live
    const uint32_t *offsets;     // from base: the ids' column, then each term's in order; COG_NO_COLUMN where it has none
    uint8_t         unchanged;   // set by the game before its next world call: the chunk is not stamped
} cog_chunk;

static inline void *cog_chunk_column(const cog_chunk *chunk, uint32_t term);   // the term's column; NULL for COG_NO_COLUMN
static inline cog_entity *cog_chunk_ids(const cog_chunk *chunk);   // its rows' entity ids

static inline bool cog_entity_equal(cog_entity a, cog_entity b);   // the same index and generation

// ecs's storage, published for the inline readers after the struct, which a plugin over a world runs per entity, where
// a call through the api would cost too much: a world's head, its records, its tables and their chunks. ecs alone
// writes them, but for a component's values, written as a query's are, and a chunk's versions, which cog_chunk_stamp
// and cog_record_stamp raise.
#define COG_WORLD_PAGE_RECORDS 1024u   // records per page of a world's index

typedef struct cog_table cog_table;

// What a chunk's block, a cog_chunk's base, begins with: its row count and its versions, one per component of its
// table, in the table's order, each the world's version at the last stamp of that column.
typedef struct cog_chunk_head {
    void     *allocation;         // ecs's own
    uint32_t  count;              // rows 0..count-1, all live
    uint32_t  version_capacity;   // ecs's own
    uint64_t *versions;
} cog_chunk_head;

// A table's layout, the same in each of its chunks: its components, ascending, each column's offset from a chunk's
// block and its component's size, and the rows a chunk holds.
struct cog_table {
    cog_component *components;        // ascending
    uint32_t      *offsets;           // each component's column, in components' order; 0 for a tag
    uint32_t      *sizes;             // each component's size, in components' order; 0 for a tag
    uint32_t       component_count;
    uint16_t      *columns;           // by component id, up to its last component's: its index in components plus 1, 0 for none
    uint32_t       capacity;          // rows per chunk
};

// An entity's record in its world's index: where its row is.
typedef struct cog_record {
    uint32_t        generation;   // its entity's while reserved or alive, 0 while free
    uint32_t        row;          // in its chunk
    cog_table      *table;        // NULL while reserved: a drain places it
    cog_chunk_head *chunk;
} cog_record;

// What a world begins with: its index, an entity's index to its record, COG_WORLD_PAGE_RECORDS a page; and its
// version, which each world call and ecs_api->world_take_version raise.
typedef struct cog_world_head {
    cog_record **pages;        // published atomically, as reserving ids grows them from any thread
    uint32_t     next_index;   // the first index never given, published atomically after pages
    uint64_t     version;      // the last version a call took
} cog_world_head;

typedef struct cog_ecs_api {
    // Worlds
    cog_world (*world_create)(void);
    void (*world_destroy)(cog_world world);   // and everything it holds; its queries and command buffers go stale;
                                              // a scene over it, which it leaves, is destroyed first
    void (*world_shrink)(cog_world world);    // frees the pooled chunks and the empty tables, moving nothing live
    // The world's head, for the inline readers, its pending stamps landed, as at any world call: NULL for {0} silently,
    // and for a stale world, failing call, unless it is NULL. It stays where it is until the world is destroyed.
    const cog_world_head *(*world_head)(cog_world world, const char *call);
    // Takes the world's next version, for stamps of a plugin's own made with cog_chunk_stamp and cog_record_stamp
    // before its next call: every query walked before sees them as changes, and none walked after. 0 for a stale world.
    uint64_t (*world_take_version)(cog_world world);

    // Entities: an id of another world, or a stale one, is never alive, nor one a command buffer reserved until a drain
    // applies its creation
    bool (*entity_is_alive)(cog_world world, cog_entity entity);

    // Components, registered once per process, so any world may hold any of them; registering is not thread-safe.
    // name: unique, copied, for logs, tools and saves; size: bytes, 0 for a tag, at most what a chunk holds beside its
    // ids. Columns start 64 bytes aligned, so no alignment is given. 0 if the name is NULL, empty or taken, or the size
    // does not fit.
    cog_component (*component_register)(const char *name, uint32_t size);
    bool (*component_info)(cog_component component, const char **name, uint32_t *size);   // false for 0 or an id not registered; either pointer may be NULL

    // Queries
    cog_query (*query_create)(cog_world world, const cog_term *terms, uint32_t count);   // terms copied; 0 for a component not registered, or a REMOVED term's query whose terms but excluded ones do not fit a chunk's row
    void (*query_destroy)(cog_query query);
    // Every matching chunk that holds rows, in one call, in no promised order; stamps them in each term without
    // COG_TERM_READONLY. A query of a COG_TERM_REMOVED term hands out instead the rows that lost its component since its
    // previous call, or any of its components with several, from a buffer of its own, stamping nothing; one never
    // called grows without bound. The array and what it points to stay valid until the world's next drain or scene
    // update, this query's next call, or the query's or world's destruction.
    cog_chunk *(*query_chunks)(cog_query query, uint32_t *count);

    // One entity's component: a pointer into its chunk, valid as a query's, or NULL for a stale entity or one without it
    const void *(*entity_read)(cog_world world, cog_entity entity, cog_component component);
    void *(*entity_write)(cog_world world, cog_entity entity, cog_component component);   // stamps as a term would

    // Command buffers: every structural change, recorded by one thread at a time and applied by a drain, in submission
    // order, each in its recording order. Every command takes arrays; a command on an entity no longer alive is dropped.
    COG_THREADSAFE cog_command_buffer (*world_get_command_buffer)(cog_world world);   // from the world's pool
    COG_THREADSAFE void (*command_buffer_discard)(cog_command_buffer buffer);   // unapplied; its reserved ids come free
    // count entities, each with every component given. values[i]: count values of components[i], packed at its size;
    // NULL, or values NULL, = zeroed. entities: given count real ids at once, alive once drained; may be NULL. Refused,
    // entities {0}, for a component not registered or given twice, or a row of them more than a chunk holds beside its
    // id.
    void (*command_buffer_create_entities)(cog_command_buffer buffer, uint32_t count, const cog_component *components,
                                           const void *const *values, uint32_t component_count, cog_entity *entities);
    void (*command_buffer_destroy_entities)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count);   // rows only; a node's children become roots
    // values: count values packed at the component's size; NULL = zeroed. Each touches only what it names: adding a
    // component an entity has, or removing or setting one it lacks, does nothing; set_or_add sets it where the entity
    // has it and adds it where it lacks it. An addition making a row more than a chunk holds beside its id is left
    // undone, failing the drain.
    void (*command_buffer_add)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
    void (*command_buffer_remove)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component);
    void (*command_buffer_set)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
    void (*command_buffer_set_or_add)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
    COG_THREADSAFE void (*world_submit)(cog_world world, cog_command_buffer buffer);   // queues it for the next drain
    uint32_t (*world_drain_buffers)(cog_world world);   // applies every queued buffer; the number of commands dropped, one per entity
    // Applies a taken buffer's commands at once, as a drain would apply it alone, leaving the world's queue as it is,
    // and empties it, still taken: for a plugin whose calls on entities act at once, applying its own buffer as it
    // records. The number of commands dropped; 0 for a stale buffer, failing call, unless it is NULL.
    uint32_t (*command_buffer_apply)(cog_command_buffer buffer, const char *call);
    // command_buffer_add of several components at once, moving each entity's row once: values[i]: count values of
    // components[i], packed at its size; NULL, or values NULL, = zeroed. One an entity has keeps its value. An addition
    // making a row more than a chunk holds beside its id is left undone whole, none of its components added, failing the
    // drain. Refused for a component not registered or given twice, or a row of them more than a chunk holds.
    void (*command_buffer_add_components)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                                          const cog_component *components, const void *const *values, uint32_t component_count);
} cog_ecs_api;

#define COG_ECS_API         "cog.ecs"
#define COG_ECS_API_VERSION COG_VERSION_NUM(1, 1, 0)

static inline const cog_ecs_api *cog_ecs_api_get(void);   // the registered ecs at this header's version, or NULL

// Registers ecs's plugin, which cog_plugin_register_builtins does after audio's: cog's ecs, under COG_ECS_API, in the
// place of whatever is there. Requires core.
COG_API void cog_ecs_builtin_register(void);

// ecs's inline readers of its storage, outside the struct, since they run per entity. A record's table and chunk, and
// a table's columns, are as the world's last call left them: a drain moves rows.
static inline const cog_record *cog_world_record(const cog_world_head *world, cog_entity entity);   // a reserved or alive entity's; NULL for {0}, a stale id or another world's; Zig cannot call it, since it uses the compiler's atomics
static inline uint64_t cog_world_version(const cog_world_head *world);   // the last version a call took
static inline uint32_t cog_table_find(const cog_table *table, cog_component component);   // its index in the table's components; UINT32_MAX where it lacks it
static inline uint32_t cog_table_size(const cog_table *table, cog_component component);   // its size; 0 where the table lacks it, and for a tag
static inline void *cog_table_column(const cog_table *table, const cog_chunk_head *chunk, cog_component component);   // its column in a chunk of the table, the chunk's block for a tag; NULL where the table lacks it
static inline void *cog_record_value(const cog_record *record, cog_component component);   // the entity's value, its chunk's block for a tag; NULL for a NULL record, an entity not placed and one without it
// Changes: a chunk's version of a component, the last stamp of its column, 0 where its table lacks it; and stamping
// it at version, from ecs_api->world_take_version, never lowering it, as a write through a query's chunk does at the
// next world call.
static inline uint64_t cog_chunk_version(const cog_table *table, const cog_chunk_head *chunk, cog_component component);
static inline uint64_t cog_record_version(const cog_record *record, cog_component component);   // its row's chunk's; 0 for a NULL record or one not placed
static inline void cog_chunk_stamp(const cog_table *table, cog_chunk_head *chunk, cog_component component, uint64_t version);
static inline void cog_record_stamp(const cog_record *record, cog_component component, uint64_t version);   // nothing for a NULL record or one not placed

static inline void *cog_chunk_column(const cog_chunk *chunk, uint32_t term) {
    uint32_t offset = chunk->offsets[term + 1];
    return offset == COG_NO_COLUMN ? NULL : (void *)((char *)chunk->base + offset);
}

static inline const cog_ecs_api *cog_ecs_api_get(void) {
    return (const cog_ecs_api *)cog_api_get(COG_ECS_API, COG_ECS_API_VERSION);
}

static inline cog_entity *cog_chunk_ids(const cog_chunk *chunk) {
    return (cog_entity *)((char *)chunk->base + chunk->offsets[0]);
}

static inline bool cog_entity_equal(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

static inline const cog_record *cog_world_record(const cog_world_head *world, cog_entity entity) {
    if (entity.index == 0 || entity.generation == 0) return NULL;
#if defined(_MSC_VER) && !defined(__clang__)
    uint32_t next_index = (uint32_t)_InterlockedOr((volatile long *)&world->next_index, 0);
    cog_record *const *pages = (cog_record *const *)_InterlockedCompareExchangePointer((void *volatile *)&world->pages, NULL, NULL);
#else
    uint32_t next_index = __atomic_load_n(&world->next_index, __ATOMIC_ACQUIRE);
    cog_record *const *pages = __atomic_load_n(&world->pages, __ATOMIC_ACQUIRE);
#endif
    if (entity.index >= next_index) return NULL;
    const cog_record *record = &pages[entity.index / COG_WORLD_PAGE_RECORDS][entity.index % COG_WORLD_PAGE_RECORDS];
    return record->generation == entity.generation ? record : NULL;
}

static inline uint64_t cog_world_version(const cog_world_head *world) {
    return world->version;
}

static inline uint32_t cog_table_find(const cog_table *table, cog_component component) {
    bool within = table->component_count && component <= table->components[table->component_count - 1];
    return within && table->columns[component] ? table->columns[component] - 1u : UINT32_MAX;
}

static inline uint32_t cog_table_size(const cog_table *table, cog_component component) {
    uint32_t column = cog_table_find(table, component);
    return column == UINT32_MAX ? 0 : table->sizes[column];
}

static inline void *cog_table_column(const cog_table *table, const cog_chunk_head *chunk, cog_component component) {
    uint32_t column = cog_table_find(table, component);
    return column == UINT32_MAX ? NULL : (char *)chunk + table->offsets[column];
}

static inline void *cog_record_value(const cog_record *record, cog_component component) {
    if (!record || !record->table) return NULL;
    uint32_t column = cog_table_find(record->table, component);
    if (column == UINT32_MAX) return NULL;
    return (char *)record->chunk + record->table->offsets[column] + (size_t)record->row * record->table->sizes[column];
}

static inline uint64_t cog_chunk_version(const cog_table *table, const cog_chunk_head *chunk, cog_component component) {
    uint32_t column = cog_table_find(table, component);
    return column == UINT32_MAX ? 0 : chunk->versions[column];
}

static inline uint64_t cog_record_version(const cog_record *record, cog_component component) {
    return record && record->table ? cog_chunk_version(record->table, record->chunk, component) : 0;
}

static inline void cog_chunk_stamp(const cog_table *table, cog_chunk_head *chunk, cog_component component, uint64_t version) {
    uint32_t column = cog_table_find(table, component);
    if (column != UINT32_MAX && chunk->versions[column] < version) chunk->versions[column] = version;
}

static inline void cog_record_stamp(const cog_record *record, cog_component component, uint64_t version) {
    if (record && record->table) cog_chunk_stamp(record->table, record->chunk, component, version);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_ECS_H
