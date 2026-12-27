// Prefabs' proof (spec-v0.3.0.md, The proof): copies of a prefab put into a world with a scene, 1000 of 50 entities and
// one of 5000, on headless platform and gfx, so that no device is timed. A prefab is a tree of four children an entity,
// all with cog_transform and cog_node: the leaves have a mesh and a material too, and every tenth entity those and a
// component of the game's that names its parent.
//
// Each round makes the copies in a new world, destroys them and makes them again there, where ecs and scene have their
// memory already. Of each it times the copies recorded, then drained, scene's first update, which derives all they
// need, and the update after. Prints a row for each, the least and the median of the rounds in milliseconds: the
// machine's other work only adds, so the least is the nearest to the cost.

#include <cog.h>

#include <stdio.h>
#include <stdlib.h>

static const cog_core_api *core_api;         // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

enum { ROUNDS = 60 };

typedef struct scenario {
    uint32_t copies, entities;
} scenario;

static const scenario scenarios[] = {{1000, 50}, {1, 5000}};

// The game's component.
typedef struct aim {
    cog_entity target;
    float range;
} aim;

static cog_component aim_component, transform_component, node_component;
static cog_mesh mesh;
static cog_material material;

static const cog_transform at_origin = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

// Records the entity numbered number of a tree of count, whose children are the four from number * 4 + 1 on, then all
// below it, as a loader going down a model would. ids are by number.
static void record_tree(cog_command_buffer buffer, uint32_t count, uint32_t number, cog_entity *ids, uint32_t *recorded) {
    const cog_entity parent = number ? ids[(number - 1) / 4] : (cog_entity){0};
    const cog_node node = {.parent = parent};
    const cog_transform transform = {
        .position = {(float)(number % 5), (float)(number % 3), (float)(number % 7)},
        .rotation = {0, 0.6f, 0, 0.8f}, .scale = {1, 1, 1}};
    const aim aimed = {.target = parent, .range = 4};
    const cog_component components[] = {transform_component, node_component, scene_api->mesh_component(),
                                        scene_api->material_component(), aim_component};
    const void *const values[] = {&transform, &node, &mesh, &material, &aimed};
    uint32_t first_child = number * 4 + 1;
    uint32_t component_count = (*recorded)++ % 10 == 9 ? 5 : first_child >= count ? 4 : 2;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, component_count, &ids[number]);
    for (uint32_t child = first_child; child < first_child + 4 && child < count; child++)
        record_tree(buffer, count, child, ids, recorded);
}

static cog_prefab make_prefab(uint32_t count) {
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity *ids = malloc(count * sizeof *ids);
    uint32_t recorded = 0;
    record_tree(buffer, count, 0, ids, &recorded);
    cog_prefab prefab = ecs_api->prefab_create(core_api->new_resource_id(), buffer, ids[0]);
    free(ids);
    return prefab;
}

enum { TIMED_COPIES, TIMED_RECORD, TIMED_DRAIN, TIMED_FIRST_UPDATE, TIMED_NEXT_UPDATE, TIMED_COUNT };

static double times[2][TIMED_COUNT][ROUNDS]; // in ms, those in a new world first

// Puts copies of prefab into world, each below above, and times it into times[again], as round's.
static void time_copies(cog_world world, cog_scene scene, cog_prefab prefab, uint32_t copies, cog_entity above, int again,
                        int round) {
    cog_transform *transforms = malloc(copies * sizeof *transforms);
    cog_node *nodes = calloc(copies, sizeof *nodes);
    for (uint32_t i = 0; i < copies; i++) {
        transforms[i] = at_origin;
        transforms[i].position = (cog_vec3){(float)(i % 100), 0, (float)(i / 100)};
        nodes[i].parent = above;
    }
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    double start = core_api->get_time();
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = copies, .components = (const cog_component[]){transform_component, node_component},
        .values = (const void *const[]){transforms, nodes}, .component_count = 2});
    double recorded = core_api->get_time();
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    double drained = core_api->get_time();
    scene_api->update(scene);
    double updated = core_api->get_time();
    scene_api->update(scene);
    double updated_again = core_api->get_time();
    const double seconds[TIMED_COUNT] = {drained - start, recorded - start, drained - recorded, updated - drained,
                                        updated_again - updated};
    for (int at = 0; at < TIMED_COUNT; at++) times[again][at][round] = seconds[at] * 1e3;
    free(transforms);
    free(nodes);
}

static uint32_t destroy_copies(cog_world world, cog_query entities, cog_entity kept) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    uint32_t chunk_count, destroyed = 0;
    const cog_chunk *chunks = ecs_api->query_chunks(entities, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *ids = cog_chunk_ids(&chunks[i]);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            if (cog_entity_equal(ids[row], kept)) continue;
            ecs_api->command_buffer_destroy_entities(buffer, &ids[row], 1);
            destroyed++;
        }
    }
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return destroyed;
}

static int compare_times(const void *a, const void *b) {
    double first = *(const double *)a, second = *(const double *)b;
    return (first > second) - (first < second);
}

static bool time_scenario(const scenario *timed) {
    cog_prefab prefab = make_prefab(timed->entities);
    for (int round = 0; round < ROUNDS; round++) {
        cog_world world = ecs_api->world_create();
        cog_scene scene = scene_api->create(world);
        cog_query entities = ecs_api->query_create(world, &(cog_term){node_component, COG_TERM_READONLY}, 1);
        cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
        cog_entity above; // what every copy's root is below, as a level's things are
        const cog_node top = {0};
        ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){transform_component, node_component},
                                                (const void *const[]){&at_origin, &top}, 2, &above);
        ecs_api->world_submit(world, buffer);
        ecs_api->world_drain_buffers(world);
        scene_api->update(scene);
        for (int again = 0; again < 2; again++) {
            time_copies(world, scene, prefab, timed->copies, above, again, round);
            uint32_t made = destroy_copies(world, entities, above);
            scene_api->update(scene);
            if (made == timed->copies * timed->entities) continue;
            printf("%u copies of %u made %u entities\n", timed->copies, timed->entities, made);
            return false;
        }
        scene_api->destroy(scene);
        ecs_api->world_destroy(world);
    }
    ecs_api->prefab_destroy(prefab);
    for (int again = 0; again < 2; again++) {
        printf("%6u %8u %-9s", timed->copies, timed->entities, again ? "again" : "new world");
        for (int at = 0; at < TIMED_COUNT; at++) {
            double *sorted = times[again][at];
            qsort(sorted, ROUNDS, sizeof *sorted, compare_times);
            printf("  %7.3f %7.3f", sorted[0], sorted[ROUNDS / 2]);
        }
        printf("\n");
    }
    fflush(stdout);
    return true;
}

static int run_scenarios(void *payload) {
    (void)payload;
    static const cog_field aim_fields[] = {COG_FIELD_ENTITY(aim, target), COG_FIELD_FLOAT(aim, range)};
    aim_component = ecs_api->component_register("bench.aim", sizeof(aim));
    ecs_api->component_describe(aim_component, &(cog_component_desc){.fields = aim_fields, .field_count = 2});
    transform_component = scene_api->transform_component();
    node_component = scene_api->node_component();

    static const float corners[][3] = {{-1, -1, -1}, {1, -1, -1}, {0, 1, 0}, {0, -1, 1}};
    static const uint32_t faces[] = {0, 2, 1, 1, 2, 3, 3, 2, 0, 0, 1, 3};
    mesh = scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                  (cog_bytes){corners, sizeof corners}, (cog_bytes){faces, sizeof faces});
    material = scene_api->material_create(core_api->new_resource_id(),
                                          &(cog_material_desc){.shader = cog_gfx_api_get()->shader_get("cog:shaders/unlit")});
    for (int frame = 0; frame < 5; frame++) platform_api->test_step(); // the mesh ready, so that scene derives its bounds

    printf("least and median ms\n%6s %8s %-9s  %-15s  %-15s  %-15s  %-15s  %s\n", "copies", "entities", "",
           "record + drain", "record", "drain", "first update", "next update");
    for (size_t i = 0; i < sizeof scenarios / sizeof *scenarios; i++)
        if (!time_scenario(&scenarios[i])) return 1;
    return 0;
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_audio_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    return cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, run_scenarios, NULL);
}
