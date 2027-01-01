// The GPU mirror of the chunks that draw (api.md, scene; architecture.md, Scene, Instancing and What entities draw),
// read through the uploads scene's inspection hook records, each in a child stepping an offscreen cog_test_run: a
// still entity uploading nothing after its first frame, a still sprite's data uploaded once and a change of its colour
// only its chunk's, a move of one of a thousand uploading only its chunk's world
// transforms, a move of all of them uploading their chunks together, every chunk uploaded again after a device loss with the frame drawn as before, and entities outside the
// tree drawn after the forest, by entity index.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#include "offscreen.h"

// What every render uploaded since the last reset, summed per column.
static scene_upload summed[SCENE_COLUMN_COUNT];

static void reset_uploads(void) {
    memset(summed, 0, sizeof summed);
}

// Renders the scene, as render_scene does, then adds what its frame's first draw uploaded to summed.
static void render_counting(void *payload, cog_gfx_texture target) {
    render_scene(payload, target);
    const scene_upload *uploads = scene_uploads(scene);
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) {
        summed[i].chunks += uploads[i].chunks;
        summed[i].entities += uploads[i].entities;
        summed[i].bytes += uploads[i].bytes;
        summed[i].updates += uploads[i].updates;
    }
}

// Checks summed held nothing for column.
static void check_none(scene_column column) {
    CHECK_EQ_UINT(0, summed[column].chunks);
    CHECK_EQ_UINT(0, summed[column].entities);
    CHECK_EQ_UINT(0, summed[column].bytes);
}

// Each column's slot size, as cog:wgsl/scene and cog:wgsl/sprite read it.
static const uint32_t slot_sizes[SCENE_COLUMN_COUNT] = {64, 80, 64};

// The columns every chunk that draws copies; the sprite column only chunks of sprites do.
constexpr int every_chunks_columns = SCENE_COLUMN_SPRITE_OR_TEXT;

// An unlit material, opaque, or blending with blend: white.
static cog_material unlit(cog_gfx_blend blend) {
    return scene_api->material_create(core_api->new_resource_id(),
                               &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit"), .blend = blend});
}

// count entities outside the tree, each drawing the quad with material at its transform, carrying cog_visibility,
// visible on layer 1, where visible is set; their ids into entities. Drained at once.
static void create_quads(const cog_transform *transforms, uint32_t count, cog_material material, bool visible,
                         cog_entity *entities) {
    cog_mesh *meshes = core_api->alloc(count * sizeof *meshes);
    cog_material *materials = core_api->alloc(count * sizeof *materials);
    cog_visibility *visibilities = core_api->alloc(count * sizeof *visibilities);
    for (uint32_t i = 0; i < count; i++) {
        meshes[i] = scene_api->mesh_get("cog:meshes/quad");
        materials[i] = material;
        visibilities[i] = (cog_visibility){.visible = true, .layers = 1};
    }
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(),
                                        scene_api->visibility_component()};
    const void *values[] = {transforms, meshes, materials, visibilities};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_create_entities(buffer, count, components, values, visible ? 4 : 3, entities);
    ecs_api->world_submit(scene_world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(scene_world));
    core_api->free(meshes);
    core_api->free(materials);
    core_api->free(visibilities);
}

// A transform at x, y, scaled to width by height.
static cog_transform placed(float x, float y, float width, float height) {
    return (cog_transform){{x, y, 0}, cog_quat_identity(), {width, height, 1}};
}

// The record of entity in the scene's world.
static const cog_record *record_of(cog_entity entity) {
    return cog_world_record(ecs_api->world_head(scene_world, "test"), entity);
}

// The chunks of entity's table, which a query of cog_transform, read-only, hands out with others'.
static uint32_t count_chunks(cog_entity entity) {
    const cog_table *table = record_of(entity)->table;
    const cog_world_head *head = ecs_api->world_head(scene_world, "test");
    cog_query query = ecs_api->query_create(scene_world, &(cog_term){scene_api->transform_component(), COG_TERM_READONLY}, 1);
    uint32_t count, found = 0;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    for (uint32_t i = 0; i < count; i++) found += cog_world_record(head, cog_chunk_ids(&chunks[i])[0])->table == table;
    ecs_api->query_destroy(query);
    return found;
}

// ---- a still entity uploads nothing after its first frame

static void staying_still(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_entity entity;
    // Without cog_visibility: its layers are 1.
    create_quads((cog_transform[]){placed(0, 0, 100, 100)}, 1, unlit(COG_GFX_BLEND_NONE), false, &entity);
    reset_uploads();
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    PROBE({AT(0, 0), WHITE}, {AT(-100, 0), BLACK});
    // Every frame since drew it, and only the first uploaded it, each column once, but the sprites', none.
    check_none(SCENE_COLUMN_SPRITE_OR_TEXT);
    for (int i = 0; i < every_chunks_columns; i++) {
        CHECK_EQ_UINT(1, summed[i].chunks);
        CHECK_EQ_UINT(1, summed[i].entities);
        CHECK_EQ_UINT(slot_sizes[i], summed[i].bytes);
    }
    reset_uploads();
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) check_none(i);
    PROBE({AT(0, 0), WHITE});
}

BODY(staying_still)

TEST_CHILD(mirror_stays_still) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_counting, nullptr);
    run_offscreen(body_staying_still);
}

TEST(a_still_entity_uploads_nothing_to_the_mirror_after_its_first_frame) {
    struct test_child child;
    SPAWN(mirror_stays_still, &child);
    check_child(&child);
}

// ---- a still sprite uploads its cog_sprite_data once, and a change of its colour only its own chunk's

// A 4 by 4 white sprite, as the atlas's RGBA pixels take it, in an atlas of its own sampled with nearest filtering.
static cog_gfx_sprite white_sprite(void) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
                                                                           .format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                           .filter = COG_GFX_FILTER_NEAREST,
                                                                           .page_size = 64,
                                                                       });
    uint8_t pixels[4 * 4][4];
    memset(pixels, 255, sizeof pixels);
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
}

static void sprite_staying_still(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_sprite white = white_sprite();
    cog_entity still = sprite_entity(scene_world, white, (cog_vec2){40, 40}, -100, 0),
               tinted = sprite_entity(scene_world, white, (cog_vec2){40, 40}, 100, 0);
    // Apart from the still one, in a table of its own.
    change_component(scene_world, tinted, scene_api->visibility_component(), &(cog_visibility){true, 1}, true);
    reset_uploads();
    CHECK(settle_sprite(white));
    PROBE({AT(-100, 0), WHITE}, {AT(100, 0), WHITE});
    // Each chunk's sprites uploaded once, on their first frame.
    CHECK_EQ_UINT(2, summed[SCENE_COLUMN_SPRITE_OR_TEXT].chunks);
    CHECK_EQ_UINT(2, summed[SCENE_COLUMN_SPRITE_OR_TEXT].entities);
    CHECK_EQ_UINT(2 * slot_sizes[SCENE_COLUMN_SPRITE_OR_TEXT], summed[SCENE_COLUMN_SPRITE_OR_TEXT].bytes);
    reset_uploads();
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) check_none(i);
    // A colour written uploads its chunk's sprites alone.
    write_sprite_color(scene_world, tinted, (cog_color){255, 0, 0, 255});
    PROBE({AT(-100, 0), WHITE}, {AT(100, 0), RED});
    CHECK_EQ_UINT(1, summed[SCENE_COLUMN_SPRITE_OR_TEXT].chunks);
    CHECK_EQ_UINT(1, summed[SCENE_COLUMN_SPRITE_OR_TEXT].entities);
    check_none(SCENE_COLUMN_WORLD);
    check_none(SCENE_COLUMN_ENTITY);
}

BODY(sprite_staying_still)

TEST_CHILD(mirror_sprite_stays_still) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_counting, nullptr);
    run_offscreen(body_sprite_staying_still);
}

TEST(a_still_sprite_uploads_its_cog_sprite_data_once_and_a_change_of_colour_only_its_own_chunks) {
    struct test_child child;
    SPAWN(mirror_sprite_stays_still, &child);
    check_child(&child);
}

// ---- a thousand entities: moving one uploads only its chunk's world transforms; a loss uploads every chunk again

// The grid of a thousand, white: 40 columns of 16 pixels by 25 rows of 8, filling the target from its top left, but
// for a pixel's gap around each.
constexpr int columns = 40, rows = 25;
#define CELL_X(column) (-target_width / 2 + 8 + 16 * (column))
#define CELL_Y(row) (target_height / 2 - 4 - 8 * (row))

static cog_entity cells[columns * rows];

// The grid's material.
static cog_material grid_material;

// Makes the grid, and steps until it is drawn.
static bool make_grid(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    static cog_transform transforms[columns * rows];
    for (int row = 0; row < rows; row++)
        for (int column = 0; column < columns; column++)
            transforms[row * columns + column] = placed(CELL_X(column), CELL_Y(row), 14, 6);
    grid_material = unlit(COG_GFX_BLEND_NONE);
    create_quads(transforms, columns * rows, grid_material, true, cells);
    scene_inspect(true);
    return settle_shader(gfx_api->shader_get("cog:shaders/unlit"));
}

static void moving_one_of_a_thousand(void) {
    CHECK(make_grid());
    PROBE({AT(CELL_X(0), CELL_Y(0)), WHITE}, {AT(CELL_X(39), CELL_Y(24)), WHITE});
    const cog_record *record = record_of(cells[0]);
    // More than one chunk, or moving one could not leave the others out.
    CHECK(count_chunks(cells[0]) > 1);
    uint32_t count = record->chunk->count;
    reset_uploads();
    CHECK(platform_api->test_step());
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) check_none(i);

    // Out of the frustum: culled, by the bounds its update derived.
    cog_transform *moved = ecs_api->entity_write(scene_world, cells[0], scene_api->transform_component());
    moved->position.x = -1000;
    reset_uploads();
    PROBE({AT(CELL_X(0), CELL_Y(0)), BLACK}, {AT(CELL_X(1), CELL_Y(0)), WHITE});
    CHECK_EQ_UINT(1, summed[SCENE_COLUMN_WORLD].chunks);
    CHECK_EQ_UINT(count, summed[SCENE_COLUMN_WORLD].entities);
    CHECK_EQ_UINT(count * 64, summed[SCENE_COLUMN_WORLD].bytes);
    check_none(SCENE_COLUMN_ENTITY);
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->culled_count);
    CHECK_EQ_UINT(cells[0].index, pass->culled[0].index);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(columns * rows - 1, pass->draws[0].instance_count);
}

BODY(moving_one_of_a_thousand)

TEST_CHILD(mirror_moves_one) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_counting, nullptr);
    run_offscreen(body_moving_one_of_a_thousand);
}

TEST(moving_one_of_a_thousand_entities_uploads_only_its_chunks_world_transforms) {
    struct test_child child;
    SPAWN(mirror_moves_one, &child);
    check_child(&child);
}

static void moving_all_of_a_thousand(void) {
    CHECK(make_grid());
    PROBE({AT(CELL_X(0), CELL_Y(0)), WHITE}, {AT(CELL_X(39), CELL_Y(24)), WHITE});
    uint32_t chunks = count_chunks(cells[0]);
    CHECK(chunks > 2);
    // One column to the right.
    for (int i = 0; i < columns * rows; i++) {
        cog_transform *moved = ecs_api->entity_write(scene_world, cells[i], scene_api->transform_component());
        moved->position.x += 16;
    }
    reset_uploads();
    PROBE({AT(CELL_X(0), CELL_Y(0)), BLACK}, {AT(CELL_X(0), CELL_Y(24)), BLACK}, {AT(CELL_X(1), CELL_Y(0)), WHITE},
          {AT(CELL_X(17), CELL_Y(9)), WHITE}, {AT(CELL_X(17) + 7, CELL_Y(9)), BLACK},
          {AT(CELL_X(39), CELL_Y(24)), WHITE});
    CHECK_EQ_UINT(chunks, summed[SCENE_COLUMN_WORLD].chunks);
    CHECK_EQ_UINT(columns * rows, summed[SCENE_COLUMN_WORLD].entities);
    CHECK_EQ_UINT(columns * rows * 64, summed[SCENE_COLUMN_WORLD].bytes);
    // Side by side in the buffer, but for a gap after the one chunk not full.
    CHECK(summed[SCENE_COLUMN_WORLD].updates <= 2);
}

BODY(moving_all_of_a_thousand)

TEST_CHILD(mirror_moves_all) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_counting, nullptr);
    run_offscreen(body_moving_all_of_a_thousand);
}

TEST(moving_all_of_a_thousand_entities_uploads_their_chunks_together) {
    struct test_child child;
    SPAWN(mirror_moves_all, &child);
    check_child(&child);
}

// The embedded ids the grid's pixels read, each with its type: the quad, the unlit shader, and the texture and sampler
// its material binds by default.
static const struct {
    const char *id;
    const cog_resource_type *type;
} grid_ids[] = {
    {"cog:meshes/quad", &scene_mesh_resource},
    {"cog:shaders/unlit", &cog_gfx_shader_resource},
    {"cog:textures/white", &cog_gfx_texture_resource},
    {"cog:samplers/linear_repeat", &cog_gfx_sampler_resource},
};

// Whether anything the grid's pixels read is still pending: an embedded id's resource, read through its handle as its
// reload after a loss leaves it, or the material.
static bool is_grid_pending(void) {
    for (size_t i = 0; i < sizeof grid_ids / sizeof *grid_ids; i++)
        if (embedded_get_state(grid_ids[i].id, grid_ids[i].type) == COG_RESOURCE_PENDING) return true;
    cog_component instance;
    scene_fade_state fade;
    return !scene_material_ready(grid_material, &instance, &fade, "test");
}

static void losing_the_device(void) {
    CHECK(make_grid());
    PROBE({AT(CELL_X(0), CELL_Y(0)), WHITE}, {AT(CELL_X(17), CELL_Y(9)), WHITE},
          {AT(CELL_X(17) + 7, CELL_Y(9)), BLACK});
    uint32_t chunks = count_chunks(cells[0]);
    reset_uploads();
    cog_gfx_shader shader = gfx_api->shader_get("cog:shaders/unlit");
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    // Then until everything the pixels read is back, then once more, so a render asks for the variants the grid draws
    // through, then until those are ready.
    while (is_grid_pending()) CHECK(platform_api->test_step());
    CHECK(platform_api->test_step() && settle_variants());
    PROBE({AT(CELL_X(0), CELL_Y(0)), WHITE}, {AT(CELL_X(17), CELL_Y(9)), WHITE},
          {AT(CELL_X(17) + 7, CELL_Y(9)), BLACK});
    // Every chunk again, each column: at least once, as the web's device may come back over several frames.
    for (int i = 0; i < every_chunks_columns; i++) {
        CHECK(summed[i].chunks >= chunks);
        CHECK(summed[i].entities >= columns * rows);
    }
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(columns * rows, pass->draws[0].instance_count);
    CHECK_EQ_UINT(0, pass->culled_count);
    // Then still again.
    reset_uploads();
    CHECK(platform_api->test_step());
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) check_none(i);
}

BODY(losing_the_device)

TEST_CHILD(mirror_loses_the_device) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_counting, nullptr);
    run_offscreen(body_losing_the_device);
}

TEST(after_a_device_loss_every_chunk_is_uploaded_again_and_the_frame_draws_as_before) {
    struct test_child child;
    SPAWN(mirror_loses_the_device, &child);
    check_child(&child);
}

// ---- entities outside the tree draw after the forest, by entity index

static void ordering_outside_the_tree(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_material material = unlit(COG_GFX_BLEND_ALPHA);
    cog_entity first, second;
    create_quads((cog_transform[]){placed(0, 0, 100, 100)}, 1, material, true, &first);
    cog_entity root = square((cog_entity){}, 0, 0, material);
    create_quads((cog_transform[]){placed(0, 0, 100, 100)}, 1, material, true, &second);
    CHECK(first.index < second.index);
    scene_inspect(true);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    PROBE({AT(0, 0), WHITE});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(3, pass->draws[0].instance_count);
    CHECK(same_entity(root, pass->draws[0].entities[0]));
    CHECK_EQ_UINT(first.index, pass->draws[0].entities[1].index);
    CHECK_EQ_UINT(second.index, pass->draws[0].entities[2].index);
}

BODY(ordering_outside_the_tree)

TEST_CHILD(mirror_orders_outside_the_tree) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_ordering_outside_the_tree);
}

TEST(blended_entities_outside_the_tree_draw_after_the_forest_by_entity_index) {
    struct test_child child;
    SPAWN(mirror_orders_outside_the_tree, &child);
    check_child(&child);
}

// ---- a material's instance component: each entity's own value, zeros without it, in one batch

// The game's component, a linear colour, which colored_wgsl reads as its instance data: registered once per process.
static cog_component tint(void) {
    static cog_component component;
    if (!component) component = ecs_api->component_register("mirror_tests:tint", sizeof(cog_vec4));
    return component;
}

// colored_wgsl, made by tinted.
static cog_gfx_shader colored;

// A material of colored_wgsl, opaque, naming tint as its instance component.
static cog_material tinted(void) {
    colored = gfx_api->shader_create(core_api->new_resource_id(), colored_wgsl, nullptr, 0);
    return scene_api->material_create(core_api->new_resource_id(),
                               &(cog_material_desc){.shader = colored, .instance_component = tint()});
}

// Adds tint to the count entities, each its own of values. Drained at once.
static void add_tints(const cog_entity *entities, uint32_t count, const cog_vec4 *values) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_add(buffer, entities, count, tint(), values);
    ecs_api->world_submit(scene_world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(scene_world));
}

static void tinting_each(void) {
    make_scene_clearing_to((cog_color){255, 255, 255, 255});
    cog_material material = tinted();
    cog_entity entities[4];
    create_quads((cog_transform[]){placed(-225, 0, 100, 100), placed(-75, 0, 100, 100), placed(75, 0, 100, 100),
                                   placed(225, 0, 100, 100)},
                 4, material, true, entities);
    // The last lacks it.
    add_tints(entities, 3, (cog_vec4[]){{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}});
    scene_inspect(true);
    reset_uploads();
    CHECK(settle_shader(colored));
    PROBE({AT(-225, 0), RED}, {AT(-75, 0), GREEN}, {AT(75, 0), BLUE}, {AT(225, 0), {0, 0, 0, 0}});
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(4, pass->draws[0].instance_count);
}

BODY(tinting_each)

TEST_CHILD(mirror_tints_each) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_tinting_each);
}

TEST(a_custom_material_over_a_game_component_draws_each_entity_with_its_own_value_one_lacking_it_with_zeros_in_one_batch) {
    struct test_child child;
    SPAWN(mirror_tints_each, &child);
    check_child(&child);
}

// ---- changing one entity's instance component uploads only its chunk's column

// What every render uploaded to tint's column since the last reset.
static scene_upload tints_summed;

static void render_counting_tints(void *payload, cog_gfx_texture target) {
    render_counting(payload, target);
    scene_upload upload = scene_instance_uploads(scene, tint());
    tints_summed.chunks += upload.chunks;
    tints_summed.entities += upload.entities;
    tints_summed.bytes += upload.bytes;
}

static void changing_one_tint(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    static cog_transform transforms[columns * rows];
    static cog_vec4 whites[columns * rows];
    for (int row = 0; row < rows; row++)
        for (int column = 0; column < columns; column++) {
            transforms[row * columns + column] = placed(CELL_X(column), CELL_Y(row), 14, 6);
            whites[row * columns + column] = (cog_vec4){1, 1, 1, 1};
        }
    create_quads(transforms, columns * rows, tinted(), true, cells);
    add_tints(cells, columns * rows, whites);
    scene_inspect(true);
    CHECK(settle_shader(colored));
    PROBE({AT(CELL_X(0), CELL_Y(0)), WHITE}, {AT(CELL_X(39), CELL_Y(24)), WHITE});
    const cog_record *record = record_of(cells[0]);
    CHECK(count_chunks(cells[0]) > 1);
    uint32_t count = record->chunk->count;
    reset_uploads();
    tints_summed = (scene_upload){};
    CHECK(platform_api->test_step());
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) check_none(i);
    CHECK_EQ_UINT(0, tints_summed.chunks);

    cog_vec4 *changed = ecs_api->entity_write(scene_world, cells[0], tint());
    *changed = (cog_vec4){1, 0, 0, 1};
    reset_uploads();
    tints_summed = (scene_upload){};
    PROBE({AT(CELL_X(0), CELL_Y(0)), RED}, {AT(CELL_X(1), CELL_Y(0)), WHITE}, {AT(CELL_X(39), CELL_Y(24)), WHITE});
    CHECK_EQ_UINT(1, tints_summed.chunks);
    CHECK_EQ_UINT(count, tints_summed.entities);
    CHECK_EQ_UINT(count * sizeof(cog_vec4), tints_summed.bytes);
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) check_none(i);
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(columns * rows, pass->draws[0].instance_count);
}

BODY(changing_one_tint)

TEST_CHILD(mirror_changes_one_tint) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_counting_tints, nullptr);
    run_offscreen(body_changing_one_tint);
}

TEST(changing_one_entitys_instance_component_uploads_only_its_chunks_column) {
    struct test_child child;
    SPAWN(mirror_changes_one_tint, &child);
    check_child(&child);
}
