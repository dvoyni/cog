// Worlds and entities: creating and destroying worlds, the paged index, and which ids are alive. Command buffers,
// which make entities alive through cog.h, come later, so these reserve and place entities through ecs's private
// header, placing each in a stand-in table.

#include "test.h"

#include "cog.h"
#include "core/core.h"
#include "ecs/ecs.h"

#include <stdio.h>
#include <stdlib.h>

// Where an entity is placed while there are no tables: any table makes it alive.
static char table_stand_in;
#define STAND_IN ((ecs_table *)&table_stand_in)

static cog_entity make_alive(ecs_world *world) {
    cog_entity entity = ecs_entity_reserve(world);
    ecs_entity_place(world, entity, STAND_IN, nullptr, 0);
    return entity;
}

TEST(a_world_is_made_and_destroyed) {
    cog_world world = cog_world_create();
    CHECK(world.id != 0);
    CHECK(ecs_world_get(world, "test") != nullptr);
    cog_world_destroy(world);
    cog_world_destroy((cog_world){}); // ignored
}

TEST(no_entity_is_never_alive) {
    cog_world world = cog_world_create();
    make_alive(ecs_world_get(world, "test"));
    CHECK(!cog_entity_is_alive(world, (cog_entity){}));
    CHECK(!cog_entity_is_alive((cog_world){}, (cog_entity){1, 1}));
    cog_world_destroy(world);
}

TEST(an_entity_is_alive_once_placed) {
    cog_world world = cog_world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    cog_entity entity = ecs_entity_reserve(stored);
    CHECK(entity.index != 0);
    CHECK(entity.generation != 0);
    CHECK(!cog_entity_is_alive(world, entity)); // reserved only
    ecs_entity_place(stored, entity, STAND_IN, nullptr, 3);
    CHECK(cog_entity_is_alive(world, entity));
    ecs_record *record = ecs_entity_record(stored, entity);
    CHECK(record != nullptr);
    CHECK_EQ_PTR(STAND_IN, record->table);
    CHECK_EQ_UINT(3, record->row);
    cog_world_destroy(world);
}

TEST(an_id_of_another_world_is_not_alive) {
    cog_world first = cog_world_create(), second = cog_world_create();
    cog_entity in_first = make_alive(ecs_world_get(first, "test"));
    cog_entity in_second = make_alive(ecs_world_get(second, "test"));
    CHECK_EQ_UINT(in_first.index, in_second.index); // the same index, alive in both
    CHECK(cog_entity_is_alive(first, in_first));
    CHECK(cog_entity_is_alive(second, in_second));
    CHECK(!cog_entity_is_alive(second, in_first));
    CHECK(!cog_entity_is_alive(first, in_second));
    cog_world_destroy(first);
    cog_world_destroy(second);
}

TEST(a_stale_generation_is_not_alive) {
    cog_world world = cog_world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    cog_entity old = make_alive(stored);
    ecs_entity_free(stored, old);
    CHECK(!cog_entity_is_alive(world, old));
    CHECK(ecs_entity_record(stored, old) == nullptr);

    cog_entity reused = make_alive(stored);
    CHECK_EQ_UINT(old.index, reused.index);
    CHECK(reused.generation != old.generation);
    CHECK(cog_entity_is_alive(world, reused));
    CHECK(!cog_entity_is_alive(world, old));
    ecs_entity_free(stored, old); // stale: changes nothing
    CHECK(cog_entity_is_alive(world, reused));
    CHECK(!cog_entity_is_alive(world, (cog_entity){reused.index, 0}));
    cog_world_destroy(world);
}

TEST(an_index_never_given_is_not_alive) {
    cog_world world = cog_world_create();
    cog_entity entity = make_alive(ecs_world_get(world, "test"));
    CHECK(!cog_entity_is_alive(world, (cog_entity){entity.index + 1, entity.generation}));
    CHECK(!cog_entity_is_alive(world, (cog_entity){UINT32_MAX, entity.generation}));
    cog_world_destroy(world);
}

TEST(the_index_spans_pages) {
    cog_world world = cog_world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    constexpr uint32_t count = 3 * ECS_PAGE_RECORDS + 1;
    cog_entity *entities = malloc(count * sizeof *entities);
    for (uint32_t i = 0; i < count; i++) entities[i] = make_alive(stored);
    CHECK_EQ_UINT(4, stored->page_count);
    bool all_alive = true;
    for (uint32_t i = 0; i < count; i++) all_alive = all_alive && cog_entity_is_alive(world, entities[i]);
    CHECK(all_alive);
    // Freed indices are given again before new ones.
    ecs_entity_free(stored, entities[5]);
    ecs_entity_free(stored, entities[2000]);
    CHECK_EQ_UINT(2000 + 1, ecs_entity_reserve(stored).index);
    CHECK_EQ_UINT(5 + 1, ecs_entity_reserve(stored).index);
    CHECK_EQ_UINT(count + 1, ecs_entity_reserve(stored).index);
    free(entities);
    cog_world_destroy(world);
}

TEST(a_destroyed_world_is_stale) {
    cog_world world = cog_world_create();
    cog_entity entity = make_alive(ecs_world_get(world, "test"));
    cog_world_destroy(world);
    char expected[128];
    snprintf(expected, sizeof expected, "cog_entity_is_alive: world 0x%016llx is stale", (unsigned long long)world.id);
    EXPECT_ERROR(expected);
    CHECK(!cog_entity_is_alive(world, entity));
}

// ---- what a world allocates

// The allocations a counting replacement allocator holds.
static int live;

static void *counting_alloc(void *, size_t size) {
    live++;
    return malloc(size);
}

static void *counting_realloc(void *, void *ptr, size_t size) {
    if (!ptr) live++;
    return realloc(ptr, size);
}

static void counting_free(void *, void *ptr) {
    if (ptr) live--;
    free(ptr);
}

TEST_CHILD(destroys_a_full_world) {
    cog_set_allocator(&(cog_allocator){counting_alloc, counting_realloc, counting_free, nullptr});
    // What lasts for the process: registered components, the handles' tables of worlds, command buffers and queries,
    // made by the first of each, and the thread's arena, which recording sorts in.
    cog_component allocated = cog_component_register("allocated", 16);
    cog_component other = cog_component_register("allocated_other", 8);
    cog_arena *arena = cog_get_thread_arena();
    size_t mark = cog_arena_mark(arena);
    cog_arena_alloc(arena, 1, 1);
    cog_arena_reset_to(arena, mark);
    cog_world first_world = cog_world_create();
    cog_world_get_command_buffer(first_world);
    cog_query_create(first_world, nullptr, 0);
    cog_world_destroy(first_world);
    int before = live;

    cog_world world = cog_world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    cog_entity first = make_alive(stored);
    for (uint32_t i = 0; i < 2 * ECS_PAGE_RECORDS; i++) make_alive(stored);
    ecs_entity_free(stored, first);
    ecs_entity_reserve(stored); // reserved, never placed
    // Tables of several chunks, one emptied into the chunk pool, a buffer drained into the buffer pool, one queued
    // and one taken.
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_entity emptied[10];
    cog_command_buffer_create_entities(buffer, 2000, &allocated, nullptr, 1, nullptr);
    cog_command_buffer_create_entities(buffer, 10, nullptr, nullptr, 0, emptied);
    cog_command_buffer_destroy_entities(buffer, emptied, 10);
    cog_world_submit(world, buffer);
    cog_world_drain_buffers(world);
    CHECK_EQ_UINT(1, stored->pooled_count);
    buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_create_entities(buffer, 1, &allocated, nullptr, 1, nullptr);
    cog_world_submit(world, buffer);
    cog_command_buffer_create_entities(cog_world_get_command_buffer(world), 1, &allocated, nullptr, 1, nullptr);
    // Queries: one walked, one destroyed, and one made before a table it matches.
    cog_query walked = cog_query_create(world, (cog_term[]){{allocated, 0}}, 1);
    uint32_t chunk_count;
    cog_query_chunks(walked, &chunk_count);
    cog_query_destroy(cog_query_create(world, (cog_term[]){{allocated, COG_TERM_WITHOUT}}, 1));
    cog_query_create(world, nullptr, 0);
    buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_create_entities(buffer, 1, &other, nullptr, 1, nullptr);
    cog_world_submit(world, buffer);
    cog_world_drain_buffers(world);
    CHECK(live > before + 3);
    cog_world_destroy(world);
    CHECK_EQ_INT(before, live);
}

TEST_CHILD(shrinks_a_world) {
    cog_set_allocator(&(cog_allocator){counting_alloc, counting_realloc, counting_free, nullptr});
    cog_component shrunk = cog_component_register("shrunk", 16);
    cog_world world = cog_world_create();
    // A table of three chunks, emptied, beside one kept.
    cog_entity entities[2000];
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_create_entities(buffer, 2000, &shrunk, nullptr, 1, entities);
    cog_command_buffer_create_entities(buffer, 10, nullptr, nullptr, 0, nullptr);
    cog_command_buffer_destroy_entities(buffer, entities, 2000);
    cog_world_submit(world, buffer);
    cog_world_drain_buffers(world);
    CHECK_EQ_UINT(3, ecs_world_get(world, "test")->pooled_count);
    int before = live;
    cog_world_shrink(world);
    // The three chunks and their versions, the pool's array, and the table: itself, its components, its columns by
    // component, offsets and chunk array.
    CHECK_EQ_INT(before - 12, live);
    cog_world_destroy(world);
}

TEST(shrinking_frees_what_emptied_tables_and_the_pool_held) {
    struct test_child child;
    SPAWN(shrinks_a_world, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST(destroying_a_world_frees_everything_it_allocated) {
    struct test_child child;
    SPAWN(destroys_a_full_world, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
