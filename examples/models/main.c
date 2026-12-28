// The models example: a small level from a glTF file, data/level.gltf, with copies of a crate, data/crate.gltf, put in
// the places the level marks for them. The two files are cog's own, written by hand. What to look for:
//
// - First the loading's progress: "Loading" over a bar, which counts what cog loads for itself too, so it may start
//   nearly full, and steps back as more is found to load. Each value is logged, as "loading: 82%". Files this small
//   load in a few frames, so the bar only flashes by.
// - Then a paved yard at dusk, seen from above by the camera in the level's file: a broken brick wall, two pines, a
//   lantern and a pond. A low sun lights it, and the lantern's lamp, warm and brightest around it, both the file's.
// - The pond's water ripples: its material is on a shader of the example's own, data/water.wgsl.
// - Five crates, one at each place marked in the level, each in the colour marked there; the large one has none, and
//   shows the planks' own.
// - A click, or a tap, puts a crate where it hits, on the ground or on top of what is there, in the next of six
//   colours.
// - No error in the log.
// - On the desktop, where tests/gltf/fetch_models.sh fetched Khronos' sample models: Right and Left turn to a page for
//   each, the model beside its screenshot, and past the last back to the level. One with clips plays the first over
//   and over, named at the bottom, and Space goes to the next, and from the last to the first.
//
// Closing the window, or Cmd-Q, ends it.

#include "pages.h"

#include <cog.h>

static const cog_core_api *core_api;           // got right after the composition
static const cog_platform_api *platform_api;   // got right after the composition
static const cog_fs_api *fs_api;               // got right after the composition
static const cog_gfx_api *gfx_api;             // got right after the composition
static const cog_ecs_api *ecs_api;             // got right after the composition
static const cog_scene_api *scene_api;         // got right after the composition

static constexpr cog_color WHITE = {255, 255, 255, 255}, YELLOW = {255, 204, 85, 255};

static cog_world world;
static cog_scene scene;

static cog_transform make_transform(cog_vec3 position) {
    return (cog_transform){position, cog_quat_identity(), {1, 1, 1}};
}

// ---- the loading's progress, and the words on the window

// The layer of what is drawn over the level, whose camera draws layer 1 alone.
enum { OVERLAY_LAYER = 2 };

// In the overlay's units, of which its camera shows 600 down the window, the origin at its centre.
enum { OVERLAY_HEIGHT = 600, BAR_WIDTH = 300, BAR_HEIGHT = 12 };

static bool is_loading;
static cog_entity bar, words;

// core_api->on_resource_progress's: once an update while anything loads, and once more when all is there.
static void show_progress(void *, bool loading, float progress) {
    is_loading = loading;
    cog_transform *transform = ecs_api->entity_write(world, bar, scene_api->transform_component());
    if (!transform) return;   // the level is shown, and the bar gone
    transform->scale.x = progress;
    transform->position.x = (progress - 1) * BAR_WIDTH / 2;   // so that its left end stays
    core_api->log(COG_LOG_INFO, "loading: %.0f%%", (double)(progress * 100));
}

static cog_entity record_words(cog_command_buffer buffer, const char *string, cog_vec3 position) {
    cog_gfx_text text = gfx_api->text_create(
        core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), string,
        &(cog_gfx_text_style){.size = 20, .align = COG_GFX_TEXT_ALIGN_CENTER});
    cog_transform transform = make_transform(position);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->text_component(),
                                scene_api->visibility_component()},
        (const void *const[]){&transform, &(cog_text){.text = text, .color = WHITE},
                              &(cog_visibility){.visible = true, .layers = OVERLAY_LAYER}},
        3, &entity);
    return entity;
}

// A camera of the game's own, which draws over what the level's drew, the words and the bar.
static void add_overlay(cog_command_buffer buffer) {
    cog_transform transform = make_transform((cog_vec3){0});
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&transform,
                              &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = OVERLAY_HEIGHT,
                                            .layers = OVERLAY_LAYER, .order = 1, .keep_color = true}},
        2, nullptr);
    words = record_words(buffer, "Loading", (cog_vec3){0, 30, 0});
    transform.scale.x = 0;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->sprite_component(),
                                scene_api->visibility_component()},
        (const void *const[]){&transform,
                              &(cog_sprite){gfx_api->sprite_get("cog:sprites/white"), {BAR_WIDTH, BAR_HEIGHT}, YELLOW},
                              &(cog_visibility){.visible = true, .layers = OVERLAY_LAYER}},
        3, &bar);
}

// ---- the places a level marks, and the copies

// What a level's file says of a place where the game puts a copy, as a custom property on its node:
// "game.spawn": {"prefab": "crate.gltf", "color": "#6fb1ff"}.
typedef struct spawn {
    cog_prefab prefab;   // copied there
    cog_color  color;    // the copy's own
} spawn;

static const cog_field spawn_fields[] = {COG_FIELD_PREFAB(spawn, prefab), COG_FIELD_COLOR(spawn, color)};
static const spawn spawn_default = {.color = {255, 255, 255, 255}};   // what a field left out takes

static cog_component spawn_component;
static cog_query spawn_query;

// Before a level is loaded: a property that names no described component is ignored.
static void register_components(void) {
    spawn_component = ecs_api->component_register("game.spawn", sizeof(spawn));
    ecs_api->component_describe(spawn_component, &(cog_component_desc){
        .fields = spawn_fields, .field_count = sizeof spawn_fields / sizeof *spawn_fields,
        .default_value = &spawn_default});
}

// Records a copy of prefab below parent, or below nothing for {0}. Its colour is a cog_tint given to its root, so its
// material stays the prefab's, and every copy shares it.
static void record_copy(cog_command_buffer buffer, cog_prefab prefab, cog_entity parent, cog_transform transform,
                        cog_color color) {
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = 1,
        .components = (const cog_component[]){scene_api->node_component(), scene_api->transform_component(),
                                              scene_api->tint_component()},
        .values = (const void *const[]){&(cog_node){.parent = parent}, &transform, &(cog_tint){color}},
        .component_count = 3});
}

// Records a copy at every place marked: below the place's node, so that it stands, turns and is scaled as that is.
static void fill_places(cog_command_buffer buffer) {
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(spawn_query, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_entity *places = cog_chunk_ids(&chunks[i]);
        const spawn *rows = cog_chunk_column(&chunks[i], 0);
        for (uint32_t row = 0; row < chunks[i].count; row++)
            record_copy(buffer, rows[row].prefab, places[row], make_transform((cog_vec3){0}), rows[row].color);
    }
}

// ---- the level

static cog_prefab level_prefab, crate_prefab;
static bool is_shown;
static const char *hint = "Click: a crate";
static cog_entity camera;   // the level's own, once it is shown

// The level's places name the crate's file, so loading the level loads both.
static void load_level(void) {
    level_prefab = ecs_api->prefab_get("level.gltf");
    crate_prefab = ecs_api->prefab_get("crate.gltf");
    ecs_api->prefabs_load(&level_prefab, 1, true);
}

static bool has_loaded(void) {
    return !is_loading && ecs_api->prefab_get_state(level_prefab, true) == COG_RESOURCE_READY;
}

// Puts the level into the world in place of the bar, then a copy at each of its places.
static void show_level(void) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, (const cog_entity[]){bar, words}, 2);
    record_words(buffer, hint, (cog_vec3){0, -270, 0});
    cog_entity part = ecs_api->prefab_find(level_prefab, (cog_entity){0}, "Camera");
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = level_prefab, .count = 1, .parts = &part, .part_count = 1, .part_ids = &camera});
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);   // so that the query finds the places

    buffer = ecs_api->world_get_command_buffer(world);
    fill_places(buffer);
    ecs_api->world_submit(world, buffer);
    core_api->log(COG_LOG_INFO, "the level is shown");
    is_shown = true;
}

// Puts a crate where the pointer's ray meets something, on top of it.
static void place_crate(void) {
    static const cog_color colors[] = {{255, 138, 101, 255}, {255, 217, 102, 255}, {127, 208, 138, 255},
                                       {95, 211, 211, 255},  {111, 177, 255, 255}, {214, 148, 255, 255}};
    static uint32_t placed_count;
    cog_ray ray;
    cog_scene_hit hit;
    if (!scene_api->camera_get_ray(scene, camera, platform_api->get_mouse_position(), &ray) ||
        !scene_api->raycast(scene, ray, 1, &hit))
        return;
    const cog_bounds *bounds = ecs_api->entity_read(world, hit.entity, scene_api->bounds_component());
    cog_transform transform = make_transform((cog_vec3){hit.position.x, bounds->box.max.y, hit.position.z});
    transform.rotation = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 0.4f * (float)placed_count);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    record_copy(buffer, crate_prefab, (cog_entity){0}, transform,
                colors[placed_count++ % (sizeof colors / sizeof *colors)]);
    ecs_api->world_submit(world, buffer);
}

// ---- the game

static void update(void *) {
#if HAS_PAGES
    if (is_shown && update_pages()) return;
#endif
    if (!is_shown && has_loaded()) show_level();
    else if (is_shown && platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT)) place_crate();
    ecs_api->world_drain_buffers(world);
    scene_api->update(scene);
}

// The desktop's takes the folder of Khronos' models, which zig build run-models gives it.
#if HAS_PAGES
int main(int argc, char **argv) {
#else
int main(void) {
#endif
    cog_plugin_register_builtins();
    cog_plugin_register_builtins_3d();   // the loader of glTF models, and skeletal animation
    cog_decoder_register_builtins();     // what reads their images
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();

    platform_api->set_window_title("cog: models");
    platform_api->set_window_size((cog_size){1000, 600});

    fs_api->mount_read_only(fs_api->create_pack("data.pack"), "", 10);   // the example's data/

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    scene_api->set_ambient_light(scene, (cog_vec3){0.10f, 0.12f, 0.20f});   // the game's to set: no file has one
    register_components();
    spawn_query = ecs_api->query_create(world, (const cog_term[]){{spawn_component, COG_TERM_READONLY}}, 1);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    add_overlay(buffer);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);   // so that the bar is there for the first progress

#if HAS_PAGES
    if (argc > 1 && find_pages(argv[1], scene)) hint = "Click: a crate   Left, Right: Khronos' models";
#endif

    core_api->on_resource_progress(show_progress, nullptr);
    load_level();

    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
