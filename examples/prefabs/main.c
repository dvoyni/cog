// The prefabs example: turrets, bullets and a tower, each a prefab, a set of entities kept as one value outside the
// world and copied into it. Three come from files, files/*.prefab.json, and one is made in code. Every shape is scene's
// own white sprite in a colour. What to look for:
//
// - At the start a tower, a turret and a target. The tower holds two turrets, the right one's barrel red, which only the
//   tower's file says.
// - Every barrel points at the mouse, and fires a bullet at it every 0.8 seconds, which is gone 1.2 seconds later.
// - A click, or a tap, puts a turret there, labelled "Turret".
// - M puts in 1000 small turrets at once, over the whole window, which aim and fire as the others do.
// - W writes the target's prefab as a file, saves/target.prefab.json in the game's own save folder, and logs it.
// - No error in the log.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>
#include <string.h>

static const cog_core_api *core_api;           // got right after the composition
static const cog_platform_api *platform_api;   // got right after the composition
static const cog_fs_api *fs_api;               // got right after the composition
static const cog_gfx_api *gfx_api;             // got right after the composition
static const cog_ecs_api *ecs_api;             // got right after the composition
static const cog_scene_api *scene_api;         // got right after the composition

// Updates per second; each moves the game on by one step of 1/RATE seconds.
enum { RATE = 60 };

// The units the camera shows down the window, the origin at its centre, +Y up.
enum { VIEW_HEIGHT = 600 };

static constexpr cog_color WHITE = {255, 255, 255, 255}, RED = {224, 72, 72, 255}, BACKGROUND = {24, 26, 40, 255};

static cog_world world;
static cog_scene scene;
static cog_entity camera;

// ---- the game's components, described so that the prefabs' files can hold them

typedef struct turret {
    cog_entity barrel;   // of the same prefab: in each copy, the copy's own
    cog_prefab bullet;   // copied as it fires
    float reach;         // from its middle to the barrel's end
    float period;        // seconds from one bullet to the next
    float wait;          // seconds until the next: not described, so no file has it and it starts at 0
} turret;

typedef struct bullet {
    float speed;      // units a second
    float lifetime;   // seconds
    float spawned;    // the world's time when it appeared, which ecs fills
} bullet;

static const cog_field turret_fields[] = {
    COG_FIELD_ENTITY(turret, barrel),
    COG_FIELD_PREFAB(turret, bullet),
    COG_FIELD_FLOAT(turret, reach),
    COG_FIELD_FLOAT(turret, period),
};
static const cog_field bullet_fields[] = {
    COG_FIELD_FLOAT(bullet, speed),
    COG_FIELD_FLOAT(bullet, lifetime),
    COG_FIELD_SPAWN_TIME(bullet, spawned),
};

static cog_component turret_component, bullet_component;

// Before any prefab's file is loaded: a component it does not know, a file's reader skips.
static void register_components(void) {
    turret_component = ecs_api->component_register("game.turret", sizeof(turret));
    ecs_api->component_describe(turret_component, &(cog_component_desc){
        .fields = turret_fields, .field_count = sizeof turret_fields / sizeof *turret_fields});
    bullet_component = ecs_api->component_register("game.bullet", sizeof(bullet));
    ecs_api->component_describe(bullet_component, &(cog_component_desc){
        .fields = bullet_fields, .field_count = sizeof bullet_fields / sizeof *bullet_fields});
}

// ---- the prefabs

static cog_prefab turret_prefab, tower_prefab, target_prefab;

// The turret's file names its bullet's, and the tower's file the turret's, so loading these two loads all three.
static void load_prefabs(void) {
    turret_prefab = ecs_api->prefab_get("turret.prefab.json");
    tower_prefab = ecs_api->prefab_get("tower.prefab.json");
    ecs_api->prefabs_load((const cog_prefab[]){turret_prefab, tower_prefab}, 2, true);
}

static bool has_loaded(void) {
    return ecs_api->prefab_get_state(turret_prefab, true) == COG_RESOURCE_READY &&
           ecs_api->prefab_get_state(tower_prefab, true) == COG_RESOURCE_READY;
}

// Records a square of the target, under parent.
static cog_entity record_square(cog_command_buffer buffer, cog_entity parent, float size, cog_color color) {
    cog_entity square;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), scene_api->transform_component(),
                                scene_api->sprite_component()},
        (const void *const[]){&(cog_node){.parent = parent},
                              &(cog_transform){{0, 0, 0}, cog_quat_identity(), {1, 1, 1}},
                              &(cog_sprite){gfx_api->sprite_get("cog:sprites/white"), {size, size}, color}},
        3, &square);
    return square;
}

// The prefab made in code: recorded by the commands that would put it into a world, then closed.
static void make_target(void) {
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity board = record_square(buffer, (cog_entity){}, 60, WHITE);
    cog_entity ring = record_square(buffer, board, 40, RED);
    cog_entity middle = record_square(buffer, ring, 20, WHITE);
    ecs_api->command_buffer_set_entity_name(buffer, board, "target");
    ecs_api->command_buffer_set_entity_name(buffer, middle, "middle");
    target_prefab = ecs_api->prefab_create(core_api->new_resource_id(), buffer, board);
}

// Writes the target as the file it could have come from.
static void write_target(void) {
    char *text = cog_prefab_serialize(target_prefab);
    if (!text) return;
    fs_api->close(fs_api->write("saves/target.prefab.json", (cog_bytes){text, strlen(text)}));   // the data is copied
    core_api->log(COG_LOG_INFO, "wrote saves/target.prefab.json:\n%s", text);
    core_api->free(text);
}

// ---- copies of them

// Records count copies of a prefab, each at a transform of its own.
static void place(cog_command_buffer buffer, cog_prefab prefab, const cog_transform *transforms, uint32_t count) {
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = count,
        .components = (const cog_component[]){scene_api->transform_component()},
        .values = (const void *const[]){transforms}, .component_count = 1});
}

static void place_one(cog_command_buffer buffer, cog_prefab prefab, cog_vec2 at) {
    place(buffer, prefab, &(cog_transform){{at.x, at.y, 0}, cog_quat_identity(), {1, 1, 1}}, 1);
}

static void place_crowd(cog_command_buffer buffer) {
    enum { COLUMNS = 40, ROWS = 25, STEP_X = 20, STEP_Y = 22 };
    static cog_transform transforms[COLUMNS * ROWS];
    for (int i = 0; i < COLUMNS * ROWS; i++)
        transforms[i] = (cog_transform){{(float)(i % COLUMNS - COLUMNS / 2) * STEP_X + STEP_X / 2,
                                         (float)(i / COLUMNS - ROWS / 2) * STEP_Y, 0},
                                        cog_quat_identity(), {0.35f, 0.35f, 1}};
    place(buffer, turret_prefab, transforms, COLUMNS * ROWS);
}

// ---- the turrets and their bullets

static cog_query turret_query, bullet_query;

// Turns every barrel to the pointer, and fires where the wait is over.
static void aim_turrets(cog_command_buffer buffer, cog_vec2 pointer) {
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(turret_query, &count);
    for (uint32_t i = 0; i < count; i++) {
        turret *rows = cog_chunk_column(&chunks[i], 0);
        const cog_world_transform *places = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            turret *each = &rows[row];
            cog_mat4 matrix = places[row].matrix;
            cog_vec3 middle = cog_mat4_transform_point(matrix, (cog_vec3){0, 0, 0});
            float angle = atan2f(pointer.y - middle.y, pointer.x - middle.x);
            cog_quat aim = cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, angle);
            cog_vec3 end = cog_quat_rotate(aim, (cog_vec3){each->reach, 0, 0});
            cog_transform *barrel = ecs_api->entity_write(world, each->barrel, scene_api->transform_component());
            if (barrel) {
                barrel->position = (cog_vec3){end.x / 2, end.y / 2, 0};
                barrel->rotation = aim;
            }
            each->wait -= 1.0f / RATE;
            if (each->wait > 0) continue;
            each->wait += each->period;
            float scale = matrix.m[0];   // a turret itself never turns
            place(buffer, each->bullet,
                  &(cog_transform){cog_mat4_transform_point(matrix, end), aim, {scale, scale, 1}}, 1);
        }
    }
}

static void fly_bullets(cog_command_buffer buffer) {
    double time = ecs_api->world_get_time(world);
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(bullet_query, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_entity *entities = cog_chunk_ids(&chunks[i]);
        const bullet *rows = cog_chunk_column(&chunks[i], 0);
        cog_transform *transforms = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            cog_vec3 step = cog_quat_rotate(transforms[row].rotation, (cog_vec3){rows[row].speed / RATE, 0, 0});
            transforms[row].position.x += step.x;
            transforms[row].position.y += step.y;
            if (time - rows[row].spawned > rows[row].lifetime)
                ecs_api->command_buffer_destroy_entities(buffer, &entities[row], 1);
        }
    }
}

// ---- the game

// The mouse, or the last finger, in the world's units.
static cog_vec2 find_pointer(void) {
    cog_ray ray;
    scene_api->camera_get_ray(scene, camera, platform_api->get_mouse_position(), &ray);
    return (cog_vec2){ray.origin.x, ray.origin.y};
}

static void add_camera_and_help(cog_command_buffer buffer) {
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&(cog_transform){{0, 0, 0}, cog_quat_identity(), {1, 1, 1}},
                              &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = VIEW_HEIGHT,
                                            .clear_color = BACKGROUND}},
        2, &camera);
    cog_gfx_text help = gfx_api->text_create(
        core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"),
        "Click: a turret\nM: 1000 more\nW: write the target's file",
        &(cog_gfx_text_style){.size = 16, .align = COG_GFX_TEXT_ALIGN_CENTER});
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->text_component(),
                                scene_api->draw_order_component()},
        (const void *const[]){&(cog_transform){{0, 250, 0}, cog_quat_identity(), {1, 1, 1}},
                              &(cog_text){.text = help, .color = WHITE}, &(cog_draw_order){1}},
        3, nullptr);
}

static bool has_started;

static void update(void *) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_vec2 pointer = find_pointer();
    if (!has_started && has_loaded()) {
        place_one(buffer, tower_prefab, (cog_vec2){-180, 0});
        place_one(buffer, turret_prefab, (cog_vec2){0, 0});
        place_one(buffer, target_prefab, (cog_vec2){180, 0});
        core_api->log(COG_LOG_INFO, "the prefabs are loaded");
        has_started = true;
    }
    // Before the turret has loaded these do nothing.
    if (platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT)) place_one(buffer, turret_prefab, pointer);
    if (platform_api->is_key_pressed(COG_KEY_M)) place_crowd(buffer);
    if (platform_api->is_key_pressed(COG_KEY_W)) write_target();
    aim_turrets(buffer, pointer);
    fly_bullets(buffer);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    scene_api->update(scene);
}

int main(void) {
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();

    platform_api->set_window_title("cog: prefabs");
    platform_api->set_window_size((cog_size){800, 600});
    platform_api->set_update_rate(RATE, 0);

    // The game's own folder in the user's data folder.
    fs_api->mount_read_write(fs_api->rw_create_disk("cog-example-prefabs", ""), "saves", 100);

    register_components();
    load_prefabs();
    make_target();

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    turret_query = ecs_api->query_create(
        world, (const cog_term[]){{turret_component, 0}, {scene_api->world_transform_component(), COG_TERM_READONLY}},
        2);
    bullet_query = ecs_api->query_create(
        world, (const cog_term[]){{bullet_component, COG_TERM_READONLY}, {scene_api->transform_component(), 0}}, 2);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    add_camera_and_help(buffer);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);   // so that the first update has a camera

    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
