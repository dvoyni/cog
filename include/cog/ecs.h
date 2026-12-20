// cog/ecs.h: ecs's api: worlds, entities, components, queries and command buffers. Transcribed from docs/api.md, ecs;
// a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_ECS_H
#define COG_PUBLIC_ECS_H

#include "core.h"
#include "math.h"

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

typedef struct cog_ecs_api {
    // Worlds
    cog_world (*world_create)(void);
    void (*world_destroy)(cog_world world);   // and everything it holds; its queries and command buffers go stale;
                                              // a scene over it, which it leaves, is destroyed first
    void (*world_shrink)(cog_world world);    // frees the pooled chunks and the empty tables, moving nothing live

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
} cog_ecs_api;

#define COG_ECS_API         "cog.ecs"
#define COG_ECS_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_ecs_api *cog_ecs_api_get(void);   // the registered ecs at this header's version, or NULL

// ecs's plugin constructor, which cog_plugin_register_builtins registers under COG_ECS_API, after audio's: it replaces
// current with cog's ecs. Requires core.
COG_API void *cog_ecs_plugin(const void *current, uint32_t *out_version);

static inline void *cog_chunk_column(const cog_chunk *chunk, uint32_t term) {
    uint32_t offset = chunk->offsets[term + 1];
    return offset == COG_NO_COLUMN ? NULL : (void *)((char *)chunk->base + offset);
}

static inline const cog_ecs_api *cog_ecs_api_get(void) {
    return (const cog_ecs_api *)cog_plugin_get(COG_ECS_API, COG_ECS_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_ECS_H
