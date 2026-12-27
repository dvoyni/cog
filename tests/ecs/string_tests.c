// A component's strings: one shared, whose pointer is copied, and one the entity's own, whose characters are copied with
// the value and freed as it goes, in the component itself and in an array of a nested struct. What each way a value
// comes, moves and goes leaves allocated is counted in a child, which has a parent of its own for its prefab.

#include "metrics.h"
#include "run.h"
#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

typedef struct title {
    uint16_t rank;
    char *text;
} title;

typedef struct player {
    uint32_t health;
    char *name;
    const char *team;
    title titles[2];
} player;

static const cog_field title_fields[] = {COG_FIELD_UINT16(title, rank), COG_FIELD_STRING_COPY(title, text)};
static const cog_field player_fields[] = {
    COG_FIELD_UINT32(player, health),
    COG_FIELD_STRING_COPY(player, name),
    COG_FIELD_STRING_REF(player, team),
    COG_FIELD_STRUCT(player, titles, title, title_fields),
};

static cog_component player_component, score_component;

static void register_components(void) {
    if (player_component) return;
    player_component = ecs_api->component_register("string_player", sizeof(player));
    score_component = ecs_api->component_register("string_score", sizeof(uint32_t));
    CHECK(ecs_api->component_describe(player_component,
                                      &(cog_component_desc){.fields = player_fields, .field_count = 4}));
}

// Literals, which a free of what was given would crash on.
static const player ann = {.health = 1, .name = "Ann", .team = "red", .titles[1] = {2, "captain"}};
static const player bob = {.health = 3, .name = "Bob the second", .titles = {{4, "cook"}, {5, "the brave"}}};

static bool is_own_text(const char *found, const char *expected) {
    return found && expected ? found != expected && strcmp(found, expected) == 0 : !found && !expected;
}

// Whether found has expected's values, in characters of its own.
static bool is_own_copy(const player *found, const player *expected) {
    return found && found->health == expected->health && found->team == expected->team &&
           is_own_text(found->name, expected->name) && found->titles[1].rank == expected->titles[1].rank &&
           is_own_text(found->titles[0].text, expected->titles[0].text) &&
           is_own_text(found->titles[1].text, expected->titles[1].text);
}

static const player *player_get(cog_world world, cog_entity entity) {
    return ecs_api->entity_read(world, entity, player_component);
}

static cog_entity create(cog_command_buffer buffer, const player *value) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, &player_component, (const void *const[]){value}, 1, &entity);
    return entity;
}

static void drain(cog_world world, cog_command_buffer buffer) {
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

TEST(an_entitys_own_string_is_copied_with_its_value_and_set_by_string_set) {
    register_components();
    cog_world world = ecs_api->world_create();
    char name[] = "Ann";
    player given = ann;
    given.name = name;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity first = create(buffer, &given), second = create(buffer, &given);
    name[0] = 'E'; // the caller's, to do with as it likes
    drain(world, buffer);
    CHECK(is_own_copy(player_get(world, first), &ann));
    CHECK(is_own_copy(player_get(world, second), &ann));
    CHECK(player_get(world, first)->name != player_get(world, second)->name);

    // A value read, changed and set again carries the entity's own pointers.
    player changed = *player_get(world, first);
    changed.health = 9;
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_set(buffer, &first, 1, player_component, &changed);
    drain(world, buffer);
    CHECK_EQ_UINT(9, player_get(world, first)->health);
    CHECK_EQ_STR("Ann", player_get(world, first)->name);
    CHECK_EQ_STR("captain", player_get(world, first)->titles[1].text);

    player *written = ecs_api->entity_write(world, first, player_component);
    ecs_api->string_set(&written->name, "Joanna");
    ecs_api->string_set(&written->name, written->name + 2); // a part of itself
    CHECK_EQ_STR("anna", written->name);
    ecs_api->string_set(&written->titles[1].text, nullptr);
    CHECK(!written->titles[1].text);
    ecs_api->world_destroy(world);
}

TEST(a_removed_rows_own_strings_are_null) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_query removed = ecs_api->query_create(world, &(cog_term){player_component, COG_TERM_REMOVED}, 1);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity gone = create(buffer, &ann);
    ecs_api->command_buffer_destroy_entities(buffer, &gone, 1);
    drain(world, buffer);
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(removed, &count);
    CHECK_EQ_UINT(1, count);
    const player *last = count ? cog_chunk_column(chunks, 0) : nullptr;
    CHECK(last && last->health == 1 && last->team == ann.team && last->titles[1].rank == 2);
    CHECK(last && !last->name && !last->titles[0].text && !last->titles[1].text);
    ecs_api->world_destroy(world);
}

TEST(a_component_with_an_own_string_is_described_before_any_command_names_it) {
    cog_component late = ecs_api->component_register("string_late", sizeof(title));
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, &late, nullptr, 1, nullptr);
    EXPECT_ERROR("ecs_api->component_describe: \"string_late\" has a string of the entity's own, and a command named it "
                 "before it was described");
    CHECK(!ecs_api->component_describe(late, &(cog_component_desc){.fields = title_fields, .field_count = 2}));
    ecs_api->world_destroy(world);
}

// ---- nothing left, nothing freed twice

typedef struct parent_link {
    cog_entity parent;
} parent_link;

static const cog_field link_fields[] = {COG_FIELD_PARENT(parent_link, parent)};
static cog_component link_component, wide_component;

static void create_two(cog_world world, cog_entity *players) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    players[0] = create(buffer, &ann);
    players[1] = create(buffer, &bob);
    drain(world, buffer);
}

static void set_in_place(cog_world world) {
    cog_entity players[2], plain;
    create_two(world, players);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, &score_component, nullptr, 1, &plain);
    ecs_api->command_buffer_set(buffer, players, 2, player_component, (player[]){bob, ann});
    ecs_api->command_buffer_set_or_add(buffer, (cog_entity[]){players[0], plain}, 2, player_component,
                                       (player[]){ann, bob});
    drain(world, buffer);
    CHECK(is_own_copy(player_get(world, players[0]), &ann));
    CHECK(is_own_copy(player_get(world, players[1]), &ann));
    CHECK(is_own_copy(player_get(world, plain), &bob));
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_set(buffer, players, 1, player_component, nullptr);
    drain(world, buffer);
    CHECK(!player_get(world, players[0])->name);
}

static void move_rows(cog_world world) {
    cog_entity players[2];
    create_two(world, players);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, players, 1, score_component, nullptr); // the last row fills its place
    ecs_api->command_buffer_add_components(buffer, players + 1, 1, &score_component, nullptr, 1); // a whole table
    ecs_api->command_buffer_remove(buffer, players, 1, score_component);
    drain(world, buffer);
    CHECK(is_own_copy(player_get(world, players[0]), &ann));
    CHECK(is_own_copy(player_get(world, players[1]), &bob));
}

static void remove_and_destroy(cog_world world) {
    cog_query removed = ecs_api->query_create(world, &(cog_term){player_component, COG_TERM_REMOVED}, 1);
    cog_entity players[2];
    create_two(world, players);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, players, 1, player_component);
    ecs_api->command_buffer_destroy_entities(buffer, players + 1, 1);
    drain(world, buffer);
    ecs_api->query_chunks(removed, nullptr);
    ecs_api->query_chunks(removed, nullptr);
}

// Every value a drain leaves untaken: of an entity that has the component, lacks it or is gone, or has no room for it.
static void drop_values(cog_world world) {
    cog_entity players[2], plain, wide, gone;
    create_two(world, players);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &plain);
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){wide_component, score_component}, nullptr, 2,
                                            &wide);
    gone = create(buffer, &ann);
    ecs_api->command_buffer_destroy_entities(buffer, &gone, 1);
    ecs_api->command_buffer_set(buffer, (cog_entity[]){plain, gone}, 2, player_component, (player[]){ann, bob});
    cog_entity three[] = {players[0], gone, wide};
    const player values[] = {bob, bob, ann};
    ecs_api->command_buffer_add(buffer, three, 3, player_component, values);
    ecs_api->command_buffer_set_or_add(buffer, three + 1, 2, player_component, values);
    ecs_api->command_buffer_add_components(buffer, three, 3, (cog_component[]){player_component, score_component},
                                           (const void *const[]){values, nullptr}, 2);
    ecs_api->command_buffer_add_components(buffer, three, 1, &player_component, (const void *const[]){values}, 1);
    drain(world, buffer);
    CHECK(is_own_copy(player_get(world, players[0]), &ann));
    CHECK(!player_get(world, plain));
    CHECK(!player_get(world, wide));
}

static void add_several(cog_world world) {
    cog_entity plain[2];
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 2, &score_component, nullptr, 1, plain);
    ecs_api->command_buffer_add_components(buffer, plain, 2, &player_component,
                                           (const void *const[]){(player[]){ann, bob}}, 1);
    drain(world, buffer);
    CHECK(is_own_copy(player_get(world, plain[1]), &bob));
}

static void record_changes(cog_command_buffer buffer) {
    cog_entity made = create(buffer, &ann);
    ecs_api->command_buffer_set(buffer, &made, 1, player_component, &bob);
    ecs_api->command_buffer_remove(buffer, &made, 1, player_component);
    ecs_api->command_buffer_add(buffer, &made, 1, player_component, &ann);
}

static void drop_buffers(cog_world world) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    record_changes(buffer);
    ecs_api->command_buffer_discard(buffer);
    buffer = ecs_api->world_get_command_buffer(world);
    record_changes(buffer);
    ecs_api->command_buffer_apply(buffer, "drop_buffers");
    record_changes(buffer);
    ecs_api->world_submit(world, buffer); // the world goes with it queued
    record_changes(ecs_api->world_get_command_buffer(world)); // and with this one taken
}

// A prefab of a player with a player below it.
static cog_prefab create_prefab(bool strays) {
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity root = create(buffer, &ann), below = create(buffer, &bob);
    ecs_api->command_buffer_add(buffer, &root, 1, score_component, nullptr);
    if (!strays) ecs_api->command_buffer_add(buffer, &below, 1, link_component, &(parent_link){root});
    cog_resource res = core_api->new_resource_id();
    cog_prefab prefab = ecs_api->prefab_create(res, buffer, root);
    if (!prefab.id) ecs_api->prefab_destroy((cog_prefab){res.id});
    return prefab;
}

static bool instantiate(cog_command_buffer buffer, cog_prefab prefab, uint32_t count, cog_component given,
                        const void *values, cog_entity *roots) {
    return ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab, .count = count, .components = &given,
                                     .values = &values, .component_count = given ? 1 : 0, .roots = roots});
}

static void copy_prefab(cog_world world) {
    cog_command_buffer discarded = ecs_api->prefab_get_command_buffer();
    record_changes(discarded);
    ecs_api->command_buffer_discard(discarded);
    CHECK(!create_prefab(true).id);
    cog_prefab prefab = create_prefab(false);
    const player *kept = ecs_api->prefab_read(prefab, (cog_entity){0}, player_component);
    CHECK(is_own_copy(kept, &ann));

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity roots[4];
    CHECK(instantiate(buffer, prefab, 2, 0, nullptr, roots));
    CHECK(instantiate(buffer, prefab, 2, player_component, (player[]){bob, bob}, roots + 2)); // over the root's own
    CHECK(!ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){ // no room for the root's row
        .prefab = prefab, .count = 1, .components = (cog_component[]){wide_component, player_component},
        .values = (const void *const[]){nullptr, &bob}, .component_count = 2}));
    ecs_api->prefab_destroy(prefab); // the commands hold it
    drain(world, buffer);
    CHECK(is_own_copy(player_get(world, roots[0]), &ann));
    CHECK(is_own_copy(player_get(world, roots[1]), &ann));
    CHECK(player_get(world, roots[0])->name != player_get(world, roots[1])->name);
    CHECK(is_own_copy(player_get(world, roots[3]), &bob));

    uint32_t chunk_count, below_count = 0;
    cog_query linked = ecs_api->query_create(
        world, (cog_term[]){{link_component, COG_TERM_READONLY}, {player_component, COG_TERM_READONLY}}, 2);
    const cog_chunk *chunks = ecs_api->query_chunks(linked, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++)
        for (uint32_t row = 0; row < chunks[i].count; row++)
            below_count += is_own_copy((const player *)cog_chunk_column(&chunks[i], 1) + row, &bob);
    CHECK_EQ_UINT(4, below_count);
}

static void drop_copies(cog_world world) {
    cog_prefab prefab = create_prefab(false);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    instantiate(buffer, prefab, 2, player_component, (player[]){bob, bob}, nullptr);
    ecs_api->command_buffer_discard(buffer);
    instantiate(ecs_api->world_get_command_buffer(world), prefab, 2, player_component, (player[]){bob, bob}, nullptr);
    ecs_api->prefab_destroy(prefab);
}

// One prefab twice in another, and gone before the other is read and copied.
static void nest_prefab(cog_world world) {
    cog_prefab inner = create_prefab(false);
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity root;
    CHECK(instantiate(buffer, inner, 1, 0, nullptr, &root));
    CHECK(instantiate(buffer, inner, 1, link_component, &(parent_link){root}, nullptr));
    cog_prefab outer = ecs_api->prefab_create(core_api->new_resource_id(), buffer, root);
    ecs_api->prefab_destroy(inner);
    CHECK(is_own_copy(ecs_api->prefab_read(outer, root, player_component), &ann));
    buffer = ecs_api->world_get_command_buffer(world);
    CHECK(instantiate(buffer, outer, 1, 0, nullptr, &root));
    ecs_api->prefab_destroy(outer);
    drain(world, buffer);
    CHECK(is_own_copy(player_get(world, root), &ann));
}

static void drop_log(void *, cog_log_level, const char *) {}

TEST_CHILD(changes_strings_in_every_way) {
    cog_core_builtin_register(); // without scene, whose cog_node has the parent
    cog_ecs_builtin_register();
    cog_core_metrics_register();
    test_get_apis();
    register_components();
    link_component = ecs_api->component_register("string_link", sizeof(parent_link));
    wide_component = ecs_api->component_register("string_wide", 16192); // beside a player, but no more
    CHECK(ecs_api->component_describe(link_component, &(cog_component_desc){.fields = link_fields, .field_count = 1}));
    core_api->on_log(drop_log, nullptr); // of the rows too large
    static const struct {
        const char *name;
        void (*run)(cog_world world);
    } ways[] = {{"set_in_place", set_in_place}, {"move_rows", move_rows},     {"remove_and_destroy", remove_and_destroy},
                {"drop_values", drop_values},   {"add_several", add_several}, {"drop_buffers", drop_buffers},
                {"copy_prefab", copy_prefab}, {"drop_copies", drop_copies},
                {"nest_prefab", nest_prefab}};
    for (size_t i = 0; i < sizeof ways / sizeof *ways; i++) {
        double counts[2];
        for (int run = 0; run < 2; run++) { // what is kept for good is there after the first
            cog_world world = ecs_api->world_create();
            ways[i].run(world);
            ecs_api->world_destroy(world);
            counts[run] = count_bytes();
        }
        if (counts[0] != counts[1]) printf("%s leaves %g bytes\n", ways[i].name, counts[1] - counts[0]);
        CHECK_EQ_FLOAT(counts[0], counts[1], 0);
    }
}

TEST(an_entitys_own_strings_are_freed_once_however_they_go) {
    struct test_child child;
    SPAWN(changes_strings_in_every_way, &child);
    check_child(&child);
}
