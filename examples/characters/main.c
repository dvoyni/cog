// The characters example: a figure of boxes that moves by its 16 joints, with a pistol and a sword, and a chest, from
// two glTF files of cog's own that art.py beside this file writes. What to look for:
//
// - The figure stands on the ground beside the chest and breathes, its sword in its right hand.
// - The slider at the bottom, Stand, Walk and Run: drawn to the right it goes from standing to a walk and on to a run,
//   in place, with no jump on the way and its feet in step. They stay on the ground where they tread.
// - Its head turns to the pointer, or to where a finger last was, whatever its body does.
// - A click, or a tap, on anything but the chest: it raises its left arm and shoots a yellow bolt straight ahead, from
//   the spine up, while its legs run on. Then its arm swings again as before.
// - The sword stays in its hand through all of it.
// - A click on the chest opens it, and shows gold; another shuts it, from wherever its lid is.
// - The button, or C: a crowd of the same figure comes behind it, 100 on a phone and on the web and 1000 on a desktop,
//   each at a pace of its own, and the camera steps back to show it. Again, and it is gone.
// - Built with -Dprofiling, what a frame costs is at the top left, cog.skeletal_anim's three metrics among it.
// - No error in the log.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>

static const cog_core_api *core_api;                     // got right after the composition
static const cog_platform_api *platform_api;             // got right after the composition
static const cog_fs_api *fs_api;                         // got right after the composition
static const cog_gfx_api *gfx_api;                       // got right after the composition
static const cog_ecs_api *ecs_api;                       // got right after the composition
static const cog_scene_api *scene_api;                   // got right after the composition
static const cog_ui_api *ui_api;                         // got right after the composition
static const cog_skeletal_anim_api *skeletal_anim_api;   // got right after the composition

static constexpr cog_color WHITE = {255, 255, 255, 255}, YELLOW = {255, 214, 90, 255}, PANEL = {24, 30, 44, 220},
                           TRACK = {70, 82, 108, 255}, BUTTON = {60, 104, 168, 255};

// The layer the camera of the figures draws, and that of the controls'.
enum { WORLD_LAYER = 1, CONTROLS_LAYER = 2 };

static cog_world world;
static cog_scene scene;
static cog_ui ui;
static cog_entity camera, controls_camera;

static cog_transform make_transform(cog_vec3 position, cog_quat rotation) {
    return (cog_transform){position, rotation, {1, 1, 1}};
}

static bool is_same(cog_entity one, cog_entity other) {
    return one.index == other.index && one.generation == other.generation;
}

// ---- the figure's gait: a mix of three motions that keep step

enum { STAND, WALK, RUN, GAIT_COUNT };

static cog_prefab figure_prefab, chest_prefab;
static cog_motion gaits[GAIT_COUNT], shoot_motion, open_motion;
static cog_entity figure, chest;   // {0} until their files are there
static float pace;                 // the slider's, 0 to 1: from standing by a walk in the middle to a run

static void work_out_weights(float at, float weights[GAIT_COUNT]) {
    weights[STAND] = fmaxf(0, 1 - 2 * at);
    weights[WALK] = 1 - fabsf(2 * at - 1);
    weights[RUN] = fmaxf(0, 2 * at - 1);
}

static void play_gait(cog_entity character, float at) {
    float weights[GAIT_COUNT];
    work_out_weights(at, weights);
    skeletal_anim_api->motion_play_mix(scene, character, nullptr, gaits, weights, GAIT_COUNT, 0);
}

// The mix goes on where it is in its cycle, so its feet do not jump.
static void set_pace(float at) {
    pace = cog_clamp(at, 0, 1);
    float weights[GAIT_COUNT];
    work_out_weights(pace, weights);
    skeletal_anim_api->motion_set_weights(scene, figure, nullptr, weights, GAIT_COUNT);
}

// ---- the shot: a motion from the spine up, over what the legs do

static constexpr float SHOT_AT = 0.2f;   // seconds into the motion, as art.py has it
static bool is_bolt_due;

static void shoot(void) {
    skeletal_anim_api->motion_play(scene, figure, "spine", shoot_motion, COG_MOTION_GIVE_BACK, 0.08f);
    is_bolt_due = true;
}

// Shows the bolt once the arm is up, from where the hand is then.
static void update_shot(void) {
    if (!is_bolt_due || skeletal_anim_api->motion_get_time(scene, figure, "spine") < SHOT_AT) return;
    is_bolt_due = false;
    cog_transform hand;
    if (!skeletal_anim_api->joint_get_transform(scene, figure, "hand.l", COG_JOINT_SPACE_WORLD, &hand)) return;
    const cog_vec3 muzzle = cog_vec3_add(hand.position, cog_quat_rotate(hand.rotation, (cog_vec3){0, -0.25f, 0.06f}));
    const cog_quat facing =
        ((const cog_transform *)ecs_api->entity_read(world, figure, scene_api->transform_component()))->rotation;
    const cog_vec3 flight = cog_quat_rotate(facing, (cog_vec3){0, 0, 6});
    scene_api->debug_line(scene, muzzle, cog_vec3_add(muzzle, flight), YELLOW, 0.1f);
}

// ---- the head: a joint the game turns, after all that plays

// Turns it to where the pointer's ray crosses an upright plane between the figure and the camera.
static void turn_head(void) {
    static constexpr float PLANE_AHEAD = 2;
    cog_vec2 pointer = platform_api->get_mouse_position();
    const cog_size window = platform_api->get_window_size();
    if (pointer.x == 0 && pointer.y == 0)   // it has not been over the window yet
        pointer = (cog_vec2){(float)window.w / 2, (float)window.h / 2};
    cog_ray ray;
    cog_transform head;
    if (!scene_api->camera_get_ray(scene, camera, pointer, &ray) || ray.direction.z >= 0 ||
        !skeletal_anim_api->joint_get_transform(scene, figure, "head", COG_JOINT_SPACE_WORLD, &head))
        return;
    const float distance = (head.position.z + PLANE_AHEAD - ray.origin.z) / ray.direction.z;
    const cog_vec3 aim =
        cog_vec3_sub(cog_vec3_add(ray.origin, cog_vec3_scale(ray.direction, distance)), head.position);
    const cog_quat look = cog_quat_from_euler(-atan2f(aim.y, hypotf(aim.x, aim.z)), atan2f(aim.x, aim.z), 0);
    skeletal_anim_api->joint_turn(scene, figure, "head", look, COG_JOINT_SPACE_WORLD, COG_JOINT_TURN_REPLACE, 1);
}

// ---- the chest: a lid with no skin, played by the same calls

static bool is_chest_open;

// Shut, its motion is held at its first key. A click sends it on or back from where it is, and it holds at either end.
static void shut_chest(void) {
    skeletal_anim_api->motion_play(scene, chest, nullptr, open_motion, COG_MOTION_HOLD, 0);
    skeletal_anim_api->motion_set_speed(scene, chest, nullptr, 0);
}

static void switch_chest(void) {
    is_chest_open = !is_chest_open;
    skeletal_anim_api->motion_set_speed(scene, chest, nullptr, is_chest_open ? 1 : -1);
}

// Looks among all that the pointer's ray meets, since a figure's box is loose and may reach in front of the chest.
static bool is_chest_hit(void) {
    cog_ray ray;
    cog_scene_hit hits[8];   // the nearest
    if (!scene_api->camera_get_ray(scene, camera, platform_api->get_mouse_position(), &ray)) return false;
    const uint32_t count = scene_api->raycast_all(scene, ray, WORLD_LAYER, hits, sizeof hits / sizeof *hits);
    for (uint32_t i = 0; i < count; i++)
        if (is_same(scene_api->node_get_parent(world, hits[i].entity), chest)) return true;
    return false;
}

// ---- the crowd

enum { CROWD_ON_DESKTOP = 1000, CROWD_ELSEWHERE = 100 };

static cog_entity crowd[CROWD_ON_DESKTOP];
static uint32_t crowd_count;   // 0 while there is none

static uint32_t get_crowd_size(void) {
    switch (platform_api->get_platform_info().platform) {
        case COG_PLATFORM_WINDOWS:
        case COG_PLATFORM_LINUX:
        case COG_PLATFORM_MACOS: return CROWD_ON_DESKTOP;
        default: return CROWD_ELSEWHERE;
    }
}

// Puts the camera before the figure, or back and up by how far a crowd of count goes.
static void place_camera(uint32_t count) {
    const float back = count ? 1.5f + 0.78f * sqrtf((float)count) : 0;
    const cog_vec3 position = {0.2f, 1.7f + 0.45f * back, 4.6f + back};
    *(cog_transform *)ecs_api->entity_write(world, camera, scene_api->transform_component()) =
        make_transform(position, cog_quat_from_euler(count ? -0.38f : -0.17f, 0, 0));
}

static void add_crowd(void) {
    static constexpr float SPACING = 1;
    static cog_transform transforms[CROWD_ON_DESKTOP];
    crowd_count = get_crowd_size();
    const uint32_t columns = (uint32_t)ceilf(sqrtf(1.6f * (float)crowd_count));
    const cog_quat facing = cog_quat_from_euler(0, 0.6f, 0);
    for (uint32_t i = 0; i < crowd_count; i++) {
        const float across = (float)(i % columns) - (float)(columns - 1) / 2, back = (float)(i / columns);
        transforms[i] = make_transform((cog_vec3){across * SPACING, 0, -1.8f - back * SPACING}, facing);
    }
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = figure_prefab, .count = crowd_count,
        .components = (const cog_component[]){scene_api->transform_component()},
        .values = (const void *const[]){transforms}, .component_count = 1, .roots = crowd});
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    // Each its own pace, from a stroll to a run, so that they soon fall out of step.
    for (uint32_t i = 0; i < crowd_count; i++) play_gait(crowd[i], 0.3f + 0.7f * fmodf(0.618034f * (float)i, 1));
}

static void switch_crowd(void) {
    if (!figure.generation) return;   // its file is not there yet
    if (crowd_count) {
        cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
        for (uint32_t i = 0; i < crowd_count; i++) scene_api->node_destroy_subtree(world, buffer, crowd[i]);
        ecs_api->world_submit(world, buffer);
        ecs_api->world_drain_buffers(world);
        crowd_count = 0;
    } else {
        add_crowd();
    }
    place_camera(crowd_count);
}

// ---- the controls: a slider and a button, in units of which the window is 600 high

enum { SLIDER_WIDTH = 420, THUMB_WIDTH = 20 };

static cog_entity slider, thumb, crowd_button;

static cog_ui_element make_thumb(float at) {
    return (cog_ui_element){.color = YELLOW, .flags = COG_UI_LEFT | COG_UI_FILL_Y, .width = THUMB_WIDTH,
                            .edges = {-THUMB_WIDTH * at, 0, 0, 0}, .edges_share = {at, 0, 0, 0}};
}

static cog_entity record_element(cog_command_buffer buffer, cog_entity parent, cog_ui_element element) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), ui_api->element_component(),
                                scene_api->visibility_component()},
        (const void *const[]){&(cog_node){.parent = parent}, &element,
                              &(cog_visibility){.visible = true, .layers = CONTROLS_LAYER}},
        3, &entity);
    return entity;
}

static void record_label(cog_command_buffer buffer, cog_entity parent, const char *string) {
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"),
                                             string, &(cog_gfx_text_style){.size = 18});
    record_element(buffer, parent, (cog_ui_element){.text = text, .color = WHITE, .flags = COG_UI_AUTO_SIZE});
}

static void add_controls(cog_command_buffer buffer) {
    cog_transform transform = make_transform((cog_vec3){0}, cog_quat_identity());
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), scene_api->transform_component(),
                                scene_api->camera_component()},
        (const void *const[]){&(cog_node){}, &transform,
                              &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 600,
                                            .layers = CONTROLS_LAYER, .order = 1, .keep_color = true}},
        3, &controls_camera);
    cog_entity root = record_element(buffer, controls_camera, (cog_ui_element){
        .flags = COG_UI_FILL, .align_x = COG_UI_CENTER, .align_y = COG_UI_END, .padding = {12, 12, 12, 12}});
    cog_entity panel = record_element(buffer, root, (cog_ui_element){
        .color = PANEL, .flags = COG_UI_AUTO_SIZE | COG_UI_TARGET, .layout = COG_UI_HORIZONTAL,
        .align_y = COG_UI_CENTER, .padding = {14, 10, 14, 10}, .gap_x = 24});
    cog_entity column = record_element(buffer, panel, (cog_ui_element){
        .flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = SLIDER_WIDTH, .gap_y = 6});
    cog_entity names = record_element(buffer, column, (cog_ui_element){
        .flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_HORIZONTAL, .align_x = COG_UI_SPACE_BETWEEN, .width_share = 1});
    record_label(buffer, names, "Stand");
    record_label(buffer, names, "Walk");
    record_label(buffer, names, "Run");
    slider = record_element(buffer, column, (cog_ui_element){
        .color = TRACK, .flags = COG_UI_TARGET | COG_UI_DRAGGABLE, .width_share = 1, .height = 32});
    thumb = record_element(buffer, slider, make_thumb(pace));
    crowd_button = record_element(buffer, panel, (cog_ui_element){
        .color = BUTTON, .flags = COG_UI_TARGET, .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER,
        .width = 100, .height = 50});
    record_label(buffer, crowd_button, "Crowd");
}

static void answer_controls(void) {
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_ui_interaction *told = &interactions[i];
        if (is_same(told->entity, crowd_button) && told->kind == COG_UI_CLICK) switch_crowd();
        if (!is_same(told->entity, slider) || (told->kind != COG_UI_DOWN && told->kind != COG_UI_DRAG)) continue;
        const cog_ui_box *box = ecs_api->entity_read(world, slider, ui_api->box_component());
        set_pace((told->position.x - box->rect.x - THUMB_WIDTH / 2.0f) / (box->rect.w - THUMB_WIDTH));
        *(cog_ui_element *)ecs_api->entity_write(world, thumb, ui_api->element_component()) = make_thumb(pace);
    }
}

// ---- the game

static void load_files(void) {
    figure_prefab = ecs_api->prefab_get("figure.glb");
    chest_prefab = ecs_api->prefab_get("chest.glb");
    ecs_api->prefabs_load((const cog_prefab[]){figure_prefab, chest_prefab}, 2, true);
    // Motions are had by the names their clips have in the file.
    gaits[STAND] = skeletal_anim_api->motion_get("figure.glb#motion/Stand");
    gaits[WALK] = skeletal_anim_api->motion_get("figure.glb#motion/Walk");
    gaits[RUN] = skeletal_anim_api->motion_get("figure.glb#motion/Run");
    shoot_motion = skeletal_anim_api->motion_get("figure.glb#motion/Shoot");
    open_motion = skeletal_anim_api->motion_get("chest.glb#motion/Open");
}

static bool has_loaded(void) {
    return ecs_api->prefab_get_state(figure_prefab, true) == COG_RESOURCE_READY &&
           ecs_api->prefab_get_state(chest_prefab, true) == COG_RESOURCE_READY;
}

static cog_entity record_copy(cog_command_buffer buffer, cog_prefab prefab, cog_transform transform) {
    cog_entity root;
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = 1, .components = (const cog_component[]){scene_api->transform_component()},
        .values = (const void *const[]){&transform}, .component_count = 1, .roots = &root});
    return root;
}

static void show_characters(void) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    figure = record_copy(buffer, figure_prefab,
                         make_transform((cog_vec3){-0.7f, 0, 0}, cog_quat_from_euler(0, 0.6f, 0)));
    chest = record_copy(buffer, chest_prefab,
                        make_transform((cog_vec3){1.2f, 0, -0.1f}, cog_quat_from_euler(0, -0.35f, 0)));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    play_gait(figure, pace);
    shut_chest();
    core_api->log(COG_LOG_INFO, "the characters are shown");
}

// The ground and the light, which are in no file.
static void add_yard(cog_command_buffer buffer) {
    cog_material material = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/lit")});
    // As WGSL lays out its CogLitMaterial: base colour, emissive, metallic, roughness and padding.
    const float ground[12] = {0.17f, 0.21f, 0.16f, 1, 0, 0, 0, 0, 0.95f};
    scene_api->material_set_binding(material, "material", (cog_gfx_bind){.data = COG_BYTES(ground)});   // copied
    const cog_mesh plane = scene_api->mesh_get("cog:meshes/plane");
    cog_transform transform = {{0}, cog_quat_identity(), {160, 1, 160}};
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                scene_api->material_component()},
        (const void *const[]){&transform, &plane, &material}, 3, nullptr);
    transform = make_transform((cog_vec3){0}, cog_quat_from_euler(-0.8f, -0.5f, 0));
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
        (const void *const[]){&transform, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 0.94f, 0.84f},
                                                       .intensity = 4}},
        2, nullptr);
    scene_api->set_ambient_light(scene, (cog_vec3){0.35f, 0.40f, 0.50f});
}

static void update(void *) {
    ui_api->input(ui);
    if (!figure.generation && has_loaded()) show_characters();
    answer_controls();
    if (platform_api->is_key_pressed(COG_KEY_C)) switch_crowd();
    if (figure.generation) {
        if (platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT) && !ui_api->is_pointer_taken(ui)) {
            if (is_chest_hit()) switch_chest();
            else shoot();
        }
        update_shot();
        turn_head();
    }
#ifdef GAME_PROFILING
    static char text[2048];   // "" for the first second
    core_api->metrics_format(text, sizeof text);
    scene_api->debug_text_2d(scene, (cog_vec2){16, 16}, text, WHITE, 0);
#endif
    ui_api->update(ui);
    scene_api->update(scene);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_plugin_register_builtins_3d();   // the loader of glTF models, and skeletal animation
#ifdef GAME_PROFILING
    cog_core_metrics_register();   // before core_api is got
#endif
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();
    skeletal_anim_api = cog_skeletal_anim_api_get();

    platform_api->set_window_title("cog: characters");
    platform_api->set_window_size((cog_size){1000, 600});

    fs_api->mount_read_only(fs_api->create_pack("data.pack"), "", 10);   // the example's data/

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    scene_api->set_debug_layers(scene, WORLD_LAYER);
    ui = ui_api->create(scene);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_transform transform = make_transform((cog_vec3){0}, cog_quat_identity());
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&transform, &(cog_camera){.fov_y = 0.75f, .layers = WORLD_LAYER,
                                                        .clear_color = {92, 122, 158, 255}}},
        2, &camera);
    add_yard(buffer);
    add_controls(buffer);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    place_camera(0);

    load_files();
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
