// Stamps: each chunk's version per component, stamped by the chunks a query hands out in its writable terms and by
// ecs_api->entity_write, landing at the world's next call, skipped where the game set unchanged; queries of a CHANGED
// term handing out only the chunks stamped since their previous call; a set stamping its own column; and a drain
// stamping the chunks whose rows it changed.

#include "test.h"

#include "cog.h"
#include "ecs/ecs.h"

#include <stdlib.h>

static cog_component position_component, velocity_component, marked_component;

static void register_components(void) {
    if (position_component) return;
    position_component = ecs_api->component_register("stamp_position", sizeof(float));
    velocity_component = ecs_api->component_register("stamp_velocity", sizeof(float));
    marked_component = ecs_api->component_register("stamp_marked", 0);
}

// Creates count entities of components, zeroed, drained at once.
static void create(cog_world world, uint32_t count, const cog_component *components, uint32_t component_count,
                   cog_entity *entities) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, count, components, nullptr, component_count, entities);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
}

static ecs_record *record_of(cog_world world, cog_entity entity) {
    return ecs_entity_record(ecs_world_get(world, "test"), entity);
}

// The version of component in entity's chunk, read through the private header, which lands nothing.
static uint64_t version_of(cog_world world, cog_entity entity, cog_component component) {
    ecs_record *record = record_of(world, entity);
    for (uint32_t i = 0; i < record->table->component_count; i++) {
        if (record->table->components[i] == component) return record->chunk->versions[i];
    }
    return UINT64_MAX;
}

// Walks query, writing nothing: the number of chunks it hands out.
static uint32_t walk(cog_query query) {
    uint32_t count;
    ecs_api->query_chunks(query, &count);
    return count;
}

// Whether query's next call hands out exactly the chunks of these entities, each once.
static bool hands_out(cog_query query, const cog_entity *entities, uint32_t entity_count, cog_world world) {
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    uint32_t expected = 0;
    bool all = true;
    for (uint32_t i = 0; i < entity_count; i++) {
        ecs_chunk *chunk = record_of(world, entities[i])->chunk;
        bool earlier = false;
        for (uint32_t before = 0; before < i; before++) earlier |= record_of(world, entities[before])->chunk == chunk;
        if (earlier) continue;
        expected++;
        bool found = false;
        for (uint32_t at = 0; at < count; at++) found |= chunks[at].base == (void *)chunk;
        all &= found;
    }
    return all && count == expected;
}

TEST(a_writable_walk_hands_a_changed_query_the_walked_chunks_only) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity still;
    create(world, 3000, (cog_component[]){position_component, velocity_component}, 2, nullptr);
    create(world, 1, (cog_component[]){position_component}, 1, &still);
    cog_query observer =
        ecs_api->query_create(world, (cog_term[]){{position_component, COG_TERM_CHANGED | COG_TERM_READONLY}}, 1);
    cog_query walker = ecs_api->query_create(
        world, (cog_term[]){{position_component, 0}, {velocity_component, COG_TERM_READONLY}}, 2);

    // Its first call hands out all: three chunks of the moving table and the still one's.
    CHECK_EQ_UINT(4, walk(observer));
    CHECK_EQ_UINT(0, walk(observer));

    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(walker, &count);
    CHECK_EQ_UINT(3, count);
    void *walked[3] = {chunks[0].base, chunks[1].base, chunks[2].base};
    chunks = ecs_api->query_chunks(observer, &count);
    CHECK_EQ_UINT(3, count);
    bool only_walked = true;
    for (uint32_t i = 0; i < count; i++) {
        only_walked &= chunks[i].base == walked[0] || chunks[i].base == walked[1] || chunks[i].base == walked[2];
    }
    CHECK(only_walked);
    CHECK_EQ_UINT(0, walk(observer));
    ecs_api->world_destroy(world);
}

TEST(a_changed_query_never_sees_its_own_stamps) {
    register_components();
    cog_world world = ecs_api->world_create();
    create(world, 10, &position_component, 1, nullptr);
    cog_query query = ecs_api->query_create(world, (cog_term[]){{position_component, COG_TERM_CHANGED}}, 1);
    CHECK_EQ_UINT(1, walk(query));
    CHECK_EQ_UINT(0, walk(query));
    CHECK_EQ_UINT(0, walk(query));
    ecs_api->world_destroy(world);
}

TEST(a_readonly_walk_stamps_nothing) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entity;
    create(world, 1, (cog_component[]){position_component, velocity_component}, 2, &entity);
    cog_query observer =
        ecs_api->query_create(world, (cog_term[]){{position_component, COG_TERM_CHANGED | COG_TERM_READONLY}}, 1);
    cog_query reader = ecs_api->query_create(
        world, (cog_term[]){{position_component, COG_TERM_READONLY}, {velocity_component, COG_TERM_READONLY}}, 2);
    CHECK_EQ_UINT(1, walk(observer));
    uint64_t position = version_of(world, entity, position_component);
    uint64_t velocity = version_of(world, entity, velocity_component);

    CHECK_EQ_UINT(1, walk(reader));
    CHECK(ecs_api->entity_read(world, entity, position_component) != nullptr);
    CHECK_EQ_UINT(0, walk(observer));
    CHECK(position == version_of(world, entity, position_component));
    CHECK(velocity == version_of(world, entity, velocity_component));
    ecs_api->world_destroy(world);
}

TEST(a_walk_whose_chunks_the_game_left_unchanged_stamps_nothing) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[3000];
    create(world, 3000, &position_component, 1, entities);
    cog_query observer =
        ecs_api->query_create(world, (cog_term[]){{position_component, COG_TERM_CHANGED | COG_TERM_READONLY}}, 1);
    cog_query walker = ecs_api->query_create(world, (cog_term[]){{position_component, 0}}, 1);
    CHECK_EQ_UINT(3, walk(observer));

    // The game writes to one chunk and marks the others unchanged after the hand-out, before its next world call.
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(walker, &count);
    CHECK_EQ_UINT(3, count);
    void *written = chunks[1].base;
    chunks[0].unchanged = chunks[2].unchanged = 1;
    chunks = ecs_api->query_chunks(observer, &count);
    CHECK_EQ_UINT(1, count);
    CHECK(chunks[0].base == written);

    // Every chunk left unchanged: none is stamped.
    chunks = ecs_api->query_chunks(walker, &count);
    for (uint32_t i = 0; i < count; i++) chunks[i].unchanged = 1;
    CHECK_EQ_UINT(0, walk(observer));
    ecs_api->world_destroy(world);
}

TEST(two_changed_queries_reading_at_different_paces_each_see_every_change_once) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity plain, marked;
    create(world, 1, &position_component, 1, &plain);
    create(world, 1, (cog_component[]){position_component, marked_component}, 2, &marked);
    cog_term observed[] = {{position_component, COG_TERM_CHANGED | COG_TERM_READONLY}};
    cog_query fast = ecs_api->query_create(world, observed, 1), slow = ecs_api->query_create(world, observed, 1);
    cog_query plain_walker =
        ecs_api->query_create(world, (cog_term[]){{position_component, 0}, {marked_component, COG_TERM_WITHOUT}}, 2);
    CHECK_EQ_UINT(2, walk(fast));
    CHECK_EQ_UINT(2, walk(slow));

    CHECK_EQ_UINT(1, walk(plain_walker));
    CHECK(hands_out(fast, &plain, 1, world));
    *(float *)ecs_api->entity_write(world, marked, position_component) = 3;
    CHECK(hands_out(fast, &marked, 1, world));
    CHECK_EQ_UINT(0, walk(fast));

    CHECK(hands_out(slow, (cog_entity[]){plain, marked}, 2, world));
    CHECK_EQ_UINT(0, walk(slow));

    CHECK_EQ_UINT(1, walk(plain_walker));
    CHECK(hands_out(slow, &plain, 1, world));
    CHECK(hands_out(fast, &plain, 1, world));
    CHECK_EQ_UINT(0, walk(fast));
    CHECK_EQ_UINT(0, walk(slow));
    ecs_api->world_destroy(world);
}

TEST(creating_moving_in_setting_and_destroying_a_row_stamps_its_chunk) {
    register_components();
    cog_world world = ecs_api->world_create();
    constexpr uint32_t count = 3000;
    cog_entity *entities = malloc(count * sizeof *entities);
    create(world, count, &position_component, 1, entities);
    ecs_table *table = record_of(world, entities[0])->table;
    CHECK_EQ_UINT(3, table->chunk_count);
    cog_entity first = ecs_chunk_ids(table->chunks[0])[0];
    cog_entity middle = ecs_chunk_ids(table->chunks[1])[0];
    cog_query observer =
        ecs_api->query_create(world, (cog_term[]){{position_component, COG_TERM_CHANGED | COG_TERM_READONLY}}, 1);
    CHECK_EQ_UINT(3, walk(observer));

    // Created: its row lands in the last chunk.
    cog_entity created;
    create(world, 1, &position_component, 1, &created);
    CHECK(hands_out(observer, &created, 1, world));

    // Set in place: its chunk.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_set(buffer, &middle, 1, position_component, &(float){2});
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    CHECK(hands_out(observer, &middle, 1, world));

    // Destroyed: its chunk, which the last row moves into, and the last chunk, which loses it.
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &first, 1);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    cog_entity in_first = ecs_chunk_ids(table->chunks[0])[0], in_last = ecs_chunk_ids(table->chunks[2])[0];
    CHECK(hands_out(observer, (cog_entity[]){in_first, in_last}, 2, world));

    // Moved out by gaining a tag: the chunk of the table it reaches, the chunk it left, which the last row moves
    // into, and the last chunk.
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &middle, 1, marked_component, nullptr);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    CHECK(record_of(world, middle)->table != table);
    cog_entity in_middle = ecs_chunk_ids(table->chunks[1])[0];
    in_last = ecs_chunk_ids(table->chunks[2])[0];
    CHECK(hands_out(observer, (cog_entity[]){middle, in_middle, in_last}, 3, world));
    CHECK_EQ_UINT(0, walk(observer));
    free(entities);
    ecs_api->world_destroy(world);
}

// A set changes no row, so it stamps the column it writes alone, as a query's term does.
TEST(setting_a_component_in_place_stamps_its_column_alone) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entity;
    create(world, 1, (cog_component[]){position_component, velocity_component}, 2, &entity);
    cog_query positions =
        ecs_api->query_create(world, (cog_term[]){{position_component, COG_TERM_CHANGED | COG_TERM_READONLY}}, 1);
    cog_query velocities =
        ecs_api->query_create(world, (cog_term[]){{velocity_component, COG_TERM_CHANGED | COG_TERM_READONLY}}, 1);
    CHECK_EQ_UINT(1, walk(positions));
    CHECK_EQ_UINT(1, walk(velocities));
    void (*const sets[])(cog_command_buffer, const cog_entity *, uint32_t, cog_component, const void *) = {
        ecs_api->command_buffer_set, ecs_api->command_buffer_set_or_add};
    for (int i = 0; i < 2; i++) {
        cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
        sets[i](buffer, &entity, 1, position_component, &(float){(float)i + 1});
        ecs_api->world_submit(world, buffer);
        CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
        CHECK(hands_out(positions, &entity, 1, world));
        CHECK_EQ_UINT(0, walk(velocities));
    }
    ecs_api->world_destroy(world);
}

TEST(stamps_land_at_the_world_s_next_call_not_at_hand_out) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entity;
    create(world, 1, (cog_component[]){position_component, velocity_component}, 2, &entity);
    cog_query walker =
        ecs_api->query_create(world, (cog_term[]){{position_component, 0}, {velocity_component, COG_TERM_READONLY}}, 2);
    uint64_t position = version_of(world, entity, position_component);
    uint64_t velocity = version_of(world, entity, velocity_component);

    CHECK_EQ_UINT(1, walk(walker));
    CHECK(position == version_of(world, entity, position_component)); // pending
    CHECK(ecs_api->entity_is_alive(world, entity));                         // any world call lands them
    CHECK(version_of(world, entity, position_component) > position);
    CHECK(velocity == version_of(world, entity, velocity_component)); // READONLY

    position = version_of(world, entity, position_component);
    CHECK(ecs_api->entity_write(world, entity, velocity_component) != nullptr);
    CHECK(velocity == version_of(world, entity, velocity_component)); // pending
    CHECK(ecs_api->entity_read(world, entity, position_component) != nullptr);
    CHECK(version_of(world, entity, velocity_component) > velocity);
    CHECK(version_of(world, entity, position_component) == position); // only the column written

    // A command buffer's calls, which other threads make, land nothing; a drain does.
    velocity = version_of(world, entity, velocity_component);
    CHECK_EQ_UINT(1, walk(walker));
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->world_submit(world, buffer);
    CHECK(position == version_of(world, entity, position_component));
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    CHECK(version_of(world, entity, position_component) > position);
    CHECK(velocity == version_of(world, entity, velocity_component));
    ecs_api->world_destroy(world);
}
