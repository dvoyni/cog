// Queries: kept queries handing out every matching chunk in one call, with each term's offset or COG_NO_COLUMN, and
// one entity's component read and written in place.

#include "test.h"

#include "cog.h"
#include "ecs/builtin/ecs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct velocity {
    float x, y;
} velocity;

static cog_component mass_component, velocity_component, frozen_component;

static void register_components(void) {
    if (mass_component) return;
    mass_component = ecs_api->component_register("query_mass", sizeof(float));
    velocity_component = ecs_api->component_register("query_velocity", sizeof(velocity));
    frozen_component = ecs_api->component_register("query_frozen", 0);
}

// Creates count entities of components, zeroed, drained at once.
static void create(cog_world world, uint32_t count, const cog_component *components, uint32_t component_count,
                   cog_entity *entities) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, count, components, nullptr, component_count, entities);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

// The rows of chunks, added up.
static uint32_t rows_of(const cog_chunk *chunks, uint32_t count) {
    uint32_t rows = 0;
    for (uint32_t i = 0; i < count; i++) rows += chunks[i].count;
    return rows;
}

TEST(a_query_over_three_tables_hands_out_all_their_chunks_in_one_call) {
    register_components();
    cog_world world = ecs_api->world_create();
    constexpr uint32_t count = 10000;
    create(world, 4000, (cog_component[]){mass_component}, 1, nullptr);
    create(world, 3500, (cog_component[]){mass_component, velocity_component}, 2, nullptr);
    create(world, 2500, (cog_component[]){frozen_component, mass_component}, 2, nullptr);
    create(world, 100, (cog_component[]){velocity_component}, 1, nullptr); // no mass: not matched
    CHECK_EQ_UINT(4, ecs_world_get(world, "test")->table_count);

    cog_query query = ecs_api->query_create(world, (cog_term[]){{mass_component, 0}}, 1);
    CHECK(query.id != 0);
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    CHECK(chunk_count > 3);
    CHECK_EQ_UINT(count, rows_of(chunks, chunk_count));

    // Each row's id is a live entity with mass, sitting in that chunk at that row.
    bool all_placed = true;
    ecs_world *stored = ecs_world_get(world, "test");
    for (uint32_t i = 0; i < chunk_count; i++) {
        CHECK_EQ_UINT(ECS_CHUNK_HEADER_SIZE, chunks[i].offsets[0]);
        CHECK(chunks[i].offsets[1] != COG_NO_COLUMN);
        const cog_entity *ids = (const cog_entity *)((char *)chunks[i].base + chunks[i].offsets[0]);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            ecs_record *record = ecs_entity_record(stored, ids[row]);
            all_placed &= record && (void *)record->chunk == chunks[i].base && record->row == row;
        }
    }
    CHECK(all_placed);
    ecs_api->query_destroy(query);
    ecs_api->world_destroy(world);
}

TEST(an_optional_term_has_no_column_where_its_table_lacks_it) {
    register_components();
    cog_world world = ecs_api->world_create();
    create(world, 10, (cog_component[]){mass_component}, 1, nullptr);
    create(world, 20, (cog_component[]){mass_component, velocity_component, frozen_component}, 3, nullptr);
    cog_query query = ecs_api->query_create(world,
                                            (cog_term[]){{mass_component, 0},
                                                    {velocity_component, COG_TERM_OPTIONAL},
                                                    {frozen_component, COG_TERM_OPTIONAL}},
                                       3);
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    CHECK_EQ_UINT(2, chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) {
        CHECK(cog_chunk_column(&chunks[i], 0) != nullptr);
        if (chunks[i].count == 10) {
            CHECK_EQ_UINT(COG_NO_COLUMN, chunks[i].offsets[2]);
            CHECK_EQ_UINT(COG_NO_COLUMN, chunks[i].offsets[3]);
            CHECK_EQ_PTR(nullptr, cog_chunk_column(&chunks[i], 1));
            CHECK_EQ_PTR(nullptr, cog_chunk_column(&chunks[i], 2));
        } else {
            CHECK_EQ_UINT(20, chunks[i].count);
            CHECK(chunks[i].offsets[2] != COG_NO_COLUMN);
            CHECK_EQ_UINT(0, chunks[i].offsets[2] % ECS_COLUMN_ALIGN);
            // An optional tag the table has: a column of size 0, at offset 0.
            CHECK_EQ_UINT(0, chunks[i].offsets[3]);
            CHECK_EQ_PTR(chunks[i].base, cog_chunk_column(&chunks[i], 2));
        }
    }
    ecs_api->query_destroy(query);
    ecs_api->world_destroy(world);
}

TEST(a_without_term_excludes_the_tables_having_it) {
    register_components();
    cog_world world = ecs_api->world_create();
    create(world, 10, (cog_component[]){mass_component}, 1, nullptr);
    create(world, 20, (cog_component[]){mass_component, frozen_component}, 2, nullptr);
    create(world, 30, (cog_component[]){mass_component, velocity_component}, 2, nullptr);
    cog_query query = ecs_api->query_create(world,
                                            (cog_term[]){{mass_component, 0},
                                                    {frozen_component, COG_TERM_WITHOUT},
                                                    {velocity_component, COG_TERM_WITHOUT}},
                                       3);
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    CHECK_EQ_UINT(1, chunk_count);
    CHECK_EQ_UINT(10, chunks[0].count);
    CHECK_EQ_UINT(COG_NO_COLUMN, chunks[0].offsets[2]);
    CHECK_EQ_UINT(COG_NO_COLUMN, chunks[0].offsets[3]);

    // Excluding the tag alone leaves the velocity table in, its column an excluded term's.
    cog_query some = ecs_api->query_create(world, (cog_term[]){{frozen_component, COG_TERM_WITHOUT}}, 1);
    chunks = ecs_api->query_chunks(some, &chunk_count);
    CHECK_EQ_UINT(2, chunk_count);
    CHECK_EQ_UINT(40, rows_of(chunks, chunk_count));
    for (uint32_t i = 0; i < chunk_count; i++) CHECK_EQ_UINT(COG_NO_COLUMN, chunks[i].offsets[1]);
    ecs_api->query_destroy(some);
    ecs_api->query_destroy(query);
    ecs_api->world_destroy(world);
}

TEST(a_table_a_drain_makes_after_the_query_appears_in_its_next_call) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_query query = ecs_api->query_create(world, (cog_term[]){{velocity_component, 0}}, 1);
    uint32_t chunk_count = 1;
    ecs_api->query_chunks(query, &chunk_count);
    CHECK_EQ_UINT(0, chunk_count);

    create(world, 5, (cog_component[]){velocity_component}, 1, nullptr);
    cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    CHECK_EQ_UINT(1, chunk_count);
    CHECK_EQ_UINT(5, chunks[0].count);

    create(world, 7, (cog_component[]){velocity_component, frozen_component}, 2, nullptr);
    create(world, 9, (cog_component[]){mass_component}, 1, nullptr);
    chunks = ecs_api->query_chunks(query, &chunk_count);
    CHECK_EQ_UINT(2, chunk_count);
    CHECK_EQ_UINT(12, rows_of(chunks, chunk_count));
    ecs_api->query_destroy(query);
    ecs_api->world_destroy(world);
}

TEST(writes_through_a_chunk_s_column_are_read_back_by_entity) {
    register_components();
    cog_world world = ecs_api->world_create();
    constexpr uint32_t count = 2000;
    cog_entity *entities = malloc(count * sizeof *entities);
    create(world, count, (cog_component[]){velocity_component, mass_component}, 2, entities);

    // Each row gets its entity's index, through the query.
    cog_query query = ecs_api->query_create(world, (cog_term[]){{velocity_component, 0}, {mass_component, 0}}, 2);
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *ids = (const cog_entity *)((char *)chunks[i].base + chunks[i].offsets[0]);
        velocity *velocities = cog_chunk_column(&chunks[i], 0);
        float *masses = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            velocities[row] = (velocity){(float)ids[row].index, -(float)ids[row].index};
            masses[row] = (float)ids[row].index * 0.5f;
        }
    }

    bool all_read = true;
    for (uint32_t i = 0; i < count; i++) {
        const velocity *read = ecs_api->entity_read(world, entities[i], velocity_component);
        const float *mass = ecs_api->entity_read(world, entities[i], mass_component);
        all_read &= read && read->x == (float)entities[i].index && read->y == -(float)entities[i].index;
        all_read &= mass && *mass == (float)entities[i].index * 0.5f;
    }
    CHECK(all_read);

    // A write through one entity lands in the chunk the query hands out.
    velocity *written = ecs_api->entity_write(world, entities[1234], velocity_component);
    CHECK_EQ_PTR(ecs_api->entity_read(world, entities[1234], velocity_component), written);
    *written = (velocity){42, 43};
    CHECK_EQ_FLOAT(42, ((const velocity *)ecs_api->entity_read(world, entities[1234], velocity_component))->x, 0);
    free(entities);
    ecs_api->query_destroy(query);
    ecs_api->world_destroy(world);
}

TEST(entity_read_gives_null_for_a_stale_entity_and_a_component_it_lacks) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[2];
    create(world, 2, (cog_component[]){mass_component, frozen_component}, 2, entities);
    CHECK(ecs_api->entity_read(world, entities[0], mass_component) != nullptr);
    // A tag it has gives its chunk's block, as a query's column would.
    CHECK(ecs_api->entity_read(world, entities[0], frozen_component) != nullptr);

    CHECK_EQ_PTR(nullptr, ecs_api->entity_read(world, entities[0], velocity_component));
    CHECK_EQ_PTR(nullptr, ecs_api->entity_write(world, entities[0], velocity_component));
    CHECK_EQ_PTR(nullptr, ecs_api->entity_read(world, (cog_entity){}, mass_component));

    // Stale: freed, or another world's, or reserved and not yet drained.
    ecs_entity_free(ecs_world_get(world, "test"), entities[1]);
    CHECK_EQ_PTR(nullptr, ecs_api->entity_read(world, entities[1], mass_component));
    CHECK_EQ_PTR(nullptr, ecs_api->entity_write(world, entities[1], mass_component));
    cog_world other = ecs_api->world_create();
    CHECK_EQ_PTR(nullptr, ecs_api->entity_read(other, entities[0], mass_component));
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity reserved;
    ecs_api->command_buffer_create_entities(buffer, 1, &mass_component, nullptr, 1, &reserved);
    CHECK_EQ_PTR(nullptr, ecs_api->entity_read(world, reserved, mass_component));
    ecs_api->command_buffer_discard(buffer);
    ecs_api->world_destroy(other);
    ecs_api->world_destroy(world);
}

TEST(a_term_of_a_component_not_registered_refuses_the_query) {
    cog_world world = ecs_api->world_create();
    EXPECT_ERROR("ecs_api->query_create: component 4000000 is not registered");
    CHECK_EQ_UINT(0, ecs_api->query_create(world, (cog_term[]){{4000000, 0}}, 1).id);
    ecs_api->world_destroy(world);
}

TEST(a_destroyed_world_s_queries_are_stale) {
    register_components();
    cog_world world = ecs_api->world_create();
    create(world, 3, &mass_component, 1, nullptr);
    cog_query query = ecs_api->query_create(world, (cog_term[]){{mass_component, 0}}, 1);
    ecs_api->world_destroy(world);
    char expected[128];
    snprintf(expected, sizeof expected, "ecs_api->query_chunks: query 0x%016llx is stale", (unsigned long long)query.id);
    EXPECT_ERROR(expected);
    uint32_t chunk_count = 1;
    CHECK_EQ_PTR(nullptr, ecs_api->query_chunks(query, &chunk_count));
    CHECK_EQ_UINT(0, chunk_count);
}

TEST(a_query_without_terms_hands_out_every_chunk) {
    register_components();
    cog_world world = ecs_api->world_create();
    create(world, 3, &mass_component, 1, nullptr);
    create(world, 4, nullptr, 0, nullptr);
    cog_query query = ecs_api->query_create(world, nullptr, 0);
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    CHECK_EQ_UINT(2, chunk_count);
    CHECK_EQ_UINT(7, rows_of(chunks, chunk_count));
    ecs_api->query_destroy(query);
    ecs_api->world_destroy(world);
}

TEST(shrinking_frees_an_emptied_table_from_the_queries_that_matched_it) {
    register_components();
    cog_world world = ecs_api->world_create();
    create(world, 10, (cog_component[]){mass_component}, 1, nullptr);
    cog_entity emptied[20];
    create(world, 20, (cog_component[]){mass_component, velocity_component}, 2, emptied);
    cog_query query = ecs_api->query_create(world, (cog_term[]){{mass_component, 0}, {velocity_component, COG_TERM_OPTIONAL}}, 2);
    uint32_t chunk_count;
    ecs_api->query_chunks(query, &chunk_count);
    CHECK_EQ_UINT(2, chunk_count);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, emptied, 20);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    ecs_api->world_shrink(world);
    CHECK_EQ_UINT(1, ecs_world_get(world, "test")->table_count);
    cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    CHECK_EQ_UINT(1, chunk_count);
    CHECK_EQ_UINT(10, chunks[0].count);
    CHECK_EQ_UINT(COG_NO_COLUMN, chunks[0].offsets[2]);

    // The set made again is a new table, matched once.
    create(world, 3, (cog_component[]){mass_component, velocity_component}, 2, nullptr);
    chunks = ecs_api->query_chunks(query, &chunk_count);
    CHECK_EQ_UINT(2, chunk_count);
    CHECK_EQ_UINT(13, rows_of(chunks, chunk_count));
    ecs_api->query_destroy(query);
    ecs_api->world_destroy(world);
}
