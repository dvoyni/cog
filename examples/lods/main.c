// The lods example: a meadow to walk or fly over, where whatever stands far away is drawn by a simpler mesh and fades
// into it, and what is too small is not drawn. All its models are cog's own, and art.py beside this file writes them.
// What to look for:
//
// - Two lone trees at the left. As the camera goes away each fades through simpler levels to a picture of itself on a
//   card: that of the left tree turns to the camera, and the right one's is two cards that cross and stand still.
// - A statue and rocks at the right, and a row of columns behind them, whose simpler levels cog made. The columns'
//   stone and their roof are two parts, and close by each changes at a place of its own.
// - Figures that walk down the middle and back. Far away they are simpler, and their elbows and knees still bend.
// - A strip of grass beside them. With Smallest size drawn to the right its far edge comes near, and thins out.
// - The pad at the left, W, A, S and D or the arrows go, and a drag looks around. Walk goes on foot, slowly.
// - Detail: to the left everything is drawn simpler sooner, and the cards stand before the camera.
// - Fade: to the left levels change at once, and to the right they take long.
// - Crowd: 10 000 more things all around on a desktop, 2000 on a phone and on the web. Again, and they are gone.
// - At the top left: the frames a second, and how many things and triangles the last one drew.
// - No error in the log.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>
#include <stdio.h>

static const cog_core_api *core_api;             // got right after the composition
static const cog_platform_api *platform_api;     // got right after the composition
static const cog_fs_api *fs_api;                 // got right after the composition
static const cog_gfx_api *gfx_api;               // got right after the composition
static const cog_ecs_api *ecs_api;               // got right after the composition
static const cog_scene_api *scene_api;           // got right after the composition
static const cog_ui_api *ui_api;                 // got right after the composition
static const cog_mesh_anim_api *mesh_anim_api;   // got right after the composition

static constexpr cog_color WHITE = {255, 255, 255, 255}, YELLOW = {255, 214, 90, 255}, PANEL = {24, 30, 44, 200},
                           TRACK = {70, 82, 108, 255}, BUTTON = {60, 104, 168, 255}, BUTTON_ON = {196, 120, 40, 255},
                           SKY = {150, 186, 222, 255};

// The layer the camera of the meadow draws, and that of the controls'.
enum { WORLD_LAYER = 1, CONTROLS_LAYER = 2 };

// Updates per second; each moves the camera and the figures on by one step of 1/RATE seconds.
enum { RATE = 60 };

static cog_world world;
static cog_scene scene;
static cog_ui ui;
static cog_entity camera;
static bool is_shown;   // the meadow, once its files are there

static cog_transform make_transform(cog_vec3 position, float yaw, float size) {
    return (cog_transform){position, cog_quat_from_euler(0, yaw, 0), {size, size, size}};
}

// ---- the models: a file's levels, an artist's or cog's, come with its prefab, and nothing here names them

enum { TREE, CROSSED_TREE, ROCK, STATUE, COLONNADE, WALKER, GRASS, MEADOW, MODEL_COUNT };

static const char *const MODEL_FILES[MODEL_COUNT] = {"tree.glb",      "crossed_tree.glb", "rock.glb",  "statue.glb",
                                                     "colonnade.glb", "walker.glb",       "grass.glb", "meadow.glb"};
static cog_prefab models[MODEL_COUNT];

static void load_models(void) {
    for (uint32_t i = 0; i < MODEL_COUNT; i++) models[i] = ecs_api->prefab_get(MODEL_FILES[i]);
    ecs_api->prefabs_load(models, MODEL_COUNT, true);
}

static bool has_loaded(void) {
    for (uint32_t i = 0; i < MODEL_COUNT; i++)
        if (ecs_api->prefab_get_state(models[i], true) != COG_RESOURCE_READY) return false;
    return true;
}

// Records a copy of a model at each of transforms, count of them, and their entities in roots, which may be NULL.
static void record_copies(cog_command_buffer buffer, uint32_t model, const cog_transform *transforms, uint32_t count,
                          cog_entity *roots) {
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = models[model], .count = count,
        .components = (const cog_component[]){scene_api->transform_component()},
        .values = (const void *const[]){transforms}, .component_count = 1, .roots = roots});
}

// 0 to 1, spread evenly over whole numbers i, and along two lines at once for two different steps.
static float spread(uint32_t i, double step) {
    return (float)fmod(step * (i + 1), 1);
}

static cog_vec3 choose_place(uint32_t i, cog_vec3 corner, float width, float depth) {
    return (cog_vec3){corner.x + spread(i, 0.7548776662) * width, 0, corner.z + spread(i, 0.5698402910) * depth};
}

// ---- what stands on the meadow

static void record_exhibits(cog_command_buffer buffer) {
    static const struct { uint32_t model; cog_vec3 place; float yaw, size; } EXHIBITS[] = {
        {MEADOW, {0, 0, 0}, 0, 1},           {TREE, {-13, 0, -6}, 0, 1},
        {CROSSED_TREE, {-6.5f, 0, -6}, 0, 1}, {STATUE, {5.5f, 0, -1}, -0.3f, 1},
        {COLONNADE, {17, 0, -14}, 1.2f, 1},  {ROCK, {8.5f, 0, 2.5f}, 0.4f, 1},
        {ROCK, {10.5f, 0, 1}, 2, 1.5f},      {ROCK, {9.5f, 0, 4.5f}, 4, 0.7f},
        {ROCK, {3.4f, 0, 2.5f}, 1, 0.4f}};
    for (uint32_t i = 0; i < sizeof EXHIBITS / sizeof *EXHIBITS; i++) {
        const cog_transform transform = make_transform(EXHIBITS[i].place, EXHIBITS[i].yaw, EXHIBITS[i].size);
        record_copies(buffer, EXHIBITS[i].model, &transform, 1, nullptr);
    }
}

// The figures' way: down a lane and back up another, a long ring from near the camera to far down.
static constexpr float PI = 3.14159265f;
static constexpr float LANE_LENGTH = 110, LANE_END = 4, WAY_MIDDLE = -1.5f, TURN_RADIUS = 1.2f;
static constexpr float WAY_LENGTH = 2 * (LANE_LENGTH + PI * TURN_RADIUS);

static bool is_on_way(cog_vec3 place, float margin) {
    return fabsf(place.x - WAY_MIDDLE) < margin && place.z < LANE_END + margin &&
           place.z > LANE_END - LANE_LENGTH - margin;
}

// The wood ahead, and the strip of grass beside the figures' way.
static void record_field(cog_command_buffer buffer) {
    enum { TREE_COUNT = 220, GRASS_COUNT = 1500 };
    static cog_transform transforms[GRASS_COUNT];
    uint32_t count = 0;
    for (uint32_t i = 0; count < TREE_COUNT; i++) {
        const cog_vec3 place = choose_place(i, (cog_vec3){-160, 0, -340}, 320, 310);
        if (!is_on_way(place, 12))
            transforms[count++] = make_transform(place, (float)i, 0.8f + 0.5f * spread(i, 0.618034));
    }
    record_copies(buffer, TREE, transforms, TREE_COUNT, nullptr);
    for (uint32_t i = 0; i < GRASS_COUNT; i++)
        transforms[i] = make_transform(choose_place(i, (cog_vec3){1.5f, 0, -95}, 7, 90), (float)i,
                                       0.8f + 0.5f * spread(i, 0.618034));
    record_copies(buffer, GRASS, transforms, GRASS_COUNT, nullptr);
}

// ---- the figures, which walk that way

enum { WALKER_COUNT = 8 };

static cog_entity walkers[WALKER_COUNT];
static float walked;   // metres, by each

// Where a figure is, all of them spread over the whole way, and where it faces.
static cog_transform get_walker_transform(uint32_t which) {
    float distance = fmodf(3 + WAY_LENGTH / WALKER_COUNT * (float)which + walked, WAY_LENGTH);
    const bool is_back = distance > WAY_LENGTH / 2;
    if (is_back) distance -= WAY_LENGTH / 2;
    const float angle = fmaxf(0, distance - LANE_LENGTH) / TURN_RADIUS;   // of the turn at the end of each lane
    const float along = fminf(distance, LANE_LENGTH) + TURN_RADIUS * sinf(angle), across = TURN_RADIUS * cosf(angle);
    const cog_vec3 place = is_back ? (cog_vec3){WAY_MIDDLE - across, 0, LANE_END - LANE_LENGTH + along}
                                   : (cog_vec3){WAY_MIDDLE + across, 0, LANE_END - along};
    return make_transform(place, (is_back ? 0 : PI) + angle, 1);
}

static void start_walkers(void) {
    const cog_motion walk = mesh_anim_api->motion_get("walker.glb#motion/Walk");
    for (uint32_t i = 0; i < WALKER_COUNT; i++)
        mesh_anim_api->motion_play(scene, walkers[i], nullptr, walk, COG_MOTION_LOOP, 0);
}

static void move_walkers(void) {
    walked += 1.1f / RATE;   // the speed at which their feet stand still, as art.py prints it
    for (uint32_t i = 0; i < WALKER_COUNT; i++)
        *(cog_transform *)ecs_api->entity_write(world, walkers[i], scene_api->transform_component()) =
            get_walker_transform(i);
}

// ---- the crowd: trees, rocks and, most of them, grass

enum { CROWD_ON_DESKTOP = 10000, CROWD_ELSEWHERE = 2000 };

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

static void add_crowd(void) {
    static const struct { uint32_t model, eighths; } KINDS[] = {{TREE, 1}, {ROCK, 2}, {GRASS, 5}};
    static cog_transform transforms[CROWD_ON_DESKTOP];
    const uint32_t size = get_crowd_size();
    const float side = 8 * sqrtf((float)size);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    uint32_t tried = 0;
    for (uint32_t kind = 0; kind < sizeof KINDS / sizeof *KINDS; kind++) {
        const uint32_t first = crowd_count, wanted = size * KINDS[kind].eighths / 8;
        while (crowd_count < first + wanted) {
            const cog_vec3 place = choose_place(tried++, (cog_vec3){-side / 2, 0, -side * 0.7f}, side, side);
            if (fabsf(place.x - 5) < 24 && place.z > -24 && place.z < 20) continue;   // what stands here stays in view
            if (is_on_way(place, 6)) continue;
            transforms[crowd_count++] = make_transform(place, (float)tried, 0.7f + 0.6f * spread(tried, 0.618034));
        }
        record_copies(buffer, KINDS[kind].model, transforms + first, wanted, crowd + first);
    }
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

static void remove_crowd(void) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    for (uint32_t i = 0; i < crowd_count; i++) scene_api->node_destroy_subtree(world, buffer, crowd[i]);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    crowd_count = 0;
}

// ---- the controls: sliders, buttons and a pad, in units of which the window is 600 high

enum { DETAIL_SLIDER, FADE_SLIDER, SMALLEST_SLIDER, SLIDER_COUNT };
enum { WALK_BUTTON, CROWD_BUTTON, BUTTON_COUNT };
enum { SLIDER_WIDTH = 170, THUMB_WIDTH = 16, PAD_SIDE = 130 };

static const char *const BUTTON_WORDS[BUTTON_COUNT] = {"Walk", "Crowd"};

static cog_entity sliders[SLIDER_COUNT], thumbs[SLIDER_COUNT], buttons[BUTTON_COUNT], pad;
static cog_gfx_text slider_words[SLIDER_COUNT], counts;
static bool is_on[BUTTON_COUNT];
static cog_vec2 pad_push;   // -1 to 1, to the right and forward; 0 while it is not held

static cog_ui_element make_button(uint32_t which) {
    return (cog_ui_element){.color = is_on[which] ? BUTTON_ON : BUTTON, .flags = COG_UI_AUTO_SIZE | COG_UI_TARGET,
                            .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER, .padding = {12, 14, 12, 14}};
}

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

static cog_gfx_text record_label(cog_command_buffer buffer, cog_entity parent, const char *string) {
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"),
                                             string, &(cog_gfx_text_style){.size = 16});
    record_element(buffer, parent, (cog_ui_element){.text = text, .color = WHITE, .flags = COG_UI_AUTO_SIZE});
    return text;
}

static void write_element(cog_entity entity, cog_ui_element element) {
    *(cog_ui_element *)ecs_api->entity_write(world, entity, ui_api->element_component()) = element;
}

// How far each slider goes; they start at cog's own defaults: a detail of 1, a fade of 0.2 and a size of 1 pixel.
static constexpr float MOST_DETAIL = 2, LONGEST_FADE = 0.5f, MOST_PIXELS = 40;

// Moves a slider to at, 0 to 1, and sets what it stands for, each for the whole game, the others left as they are.
static void set_slider(uint32_t which, float at) {
    char words[48];
    cog_detail_settings settings = scene_api->get_detail_settings();
    switch (which) {
        case DETAIL_SLIDER:   // 1 is as the artist made things
            settings.detail = fmaxf(0.05f, MOST_DETAIL * at);
            snprintf(words, sizeof words, "Detail %.2f", (double)settings.detail);
            break;
        case FADE_SLIDER:   // a part of a level's size
            settings.fade = LONGEST_FADE * at;
            snprintf(words, sizeof words, "Fade %.0f %%", 100 * (double)settings.fade);
            break;
        default:   // the small ones with the more room
            settings.smallest_size = MOST_PIXELS * at * at;
            snprintf(words, sizeof words, "Smallest size %.*f", settings.smallest_size < 10,
                     (double)settings.smallest_size);
            break;
    }
    scene_api->set_detail_settings(&settings);
    gfx_api->text_update(slider_words[which], words, nullptr);
    write_element(thumbs[which], make_thumb(at));
}

static void record_controls(cog_command_buffer buffer) {
    cog_entity controls_camera;
    const cog_transform transform = make_transform((cog_vec3){0}, 0, 1);
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), scene_api->transform_component(),
                                scene_api->camera_component()},
        (const void *const[]){&(cog_node){}, &transform,
                              &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 600,
                                            .layers = CONTROLS_LAYER, .order = 1, .keep_color = true}},
        3, &controls_camera);
    cog_entity root = record_element(buffer, controls_camera, (cog_ui_element){
        .flags = COG_UI_FILL, .layout = COG_UI_VERTICAL, .align_y = COG_UI_SPACE_BETWEEN, .padding = {12, 12, 12, 12}});
    cog_entity corner = record_element(buffer, root, (cog_ui_element){
        .color = PANEL, .flags = COG_UI_AUTO_SIZE, .padding = {12, 8, 12, 8}});
    counts = record_label(buffer, corner, "Loading");
    cog_entity low = record_element(buffer, root, (cog_ui_element){
        .flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width_share = 1, .gap_y = 12});
    pad = record_element(buffer, low, (cog_ui_element){
        .color = PANEL, .flags = COG_UI_TARGET | COG_UI_DRAGGABLE, .align_x = COG_UI_CENTER,
        .align_y = COG_UI_CENTER, .width = PAD_SIDE, .height = PAD_SIDE});
    record_label(buffer, pad, "Go");
    cog_entity panel = record_element(buffer, low, (cog_ui_element){
        .color = PANEL, .flags = COG_UI_AUTO_SIZE | COG_UI_TARGET, .layout = COG_UI_HORIZONTAL,
        .align_y = COG_UI_CENTER, .align_self_x = COG_UI_CENTER, .padding = {12, 8, 12, 8}, .gap_x = 16});
    for (uint32_t i = 0; i < BUTTON_COUNT; i++) {
        buttons[i] = record_element(buffer, panel, make_button(i));
        record_label(buffer, buttons[i], BUTTON_WORDS[i]);
    }
    for (uint32_t i = 0; i < SLIDER_COUNT; i++) {
        cog_entity column = record_element(buffer, panel, (cog_ui_element){
            .flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = SLIDER_WIDTH, .gap_y = 4});
        slider_words[i] = record_label(buffer, column, "");
        sliders[i] = record_element(buffer, column, (cog_ui_element){
            .color = TRACK, .flags = COG_UI_TARGET | COG_UI_DRAGGABLE, .width_share = 1, .height = 28});
        thumbs[i] = record_element(buffer, sliders[i], make_thumb(0));
    }
}

static void press_button(uint32_t which) {
    is_on[which] = !is_on[which];
    write_element(buttons[which], make_button(which));
    if (which != CROWD_BUTTON) return;
    if (is_on[which]) add_crowd();
    else remove_crowd();
}

static void draw_slider(uint32_t which, cog_vec2 position) {
    const cog_ui_box *box = ecs_api->entity_read(world, sliders[which], ui_api->box_component());
    const float along = position.x - box->rect.x - THUMB_WIDTH / 2.0f;
    set_slider(which, cog_clamp(along / (box->rect.w - THUMB_WIDTH), 0, 1));
}

static void push_pad(cog_vec2 position) {
    const cog_ui_box *box = ecs_api->entity_read(world, pad, ui_api->box_component());
    pad_push = (cog_vec2){cog_clamp((position.x - box->rect.x) / PAD_SIDE * 2 - 1, -1, 1),
                          cog_clamp(1 - (position.y - box->rect.y) / PAD_SIDE * 2, -1, 1)};
}

static void answer_controls(void) {
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_ui_interaction *told = &interactions[i];
        const bool is_on_pad = cog_entity_equal(told->entity, pad);
        switch (told->kind) {
            case COG_UI_CLICK:
                for (uint32_t which = 0; which < BUTTON_COUNT; which++)
                    if (cog_entity_equal(told->entity, buttons[which])) press_button(which);
                break;
            case COG_UI_DOWN:
            case COG_UI_DRAG:
                for (uint32_t which = 0; which < SLIDER_COUNT; which++)
                    if (cog_entity_equal(told->entity, sliders[which])) draw_slider(which, told->position);
                if (is_on_pad) push_pad(told->position);
                break;
            case COG_UI_UP:
            case COG_UI_CANCEL:
                if (is_on_pad) pad_push = (cog_vec2){0};
                break;
            default: break;
        }
    }
}

// Twice a second: the frames since the last time, and what the last one drew, by cog's own metrics.
static void show_counts(void) {
    static uint64_t frame_before;
    static double time_before;
    static cog_metric things, triangles;
    if (!things) {
        things = core_api->metric_get("cog.scene.drawn", COG_METRIC_COUNT, false);
        triangles = core_api->metric_get("cog.gfx.triangles", COG_METRIC_COUNT, false);
    }
    const double time = core_api->get_time();
    if (time - time_before < 0.5) return;
    uint64_t frame;
    core_api->metrics_read(nullptr, 0, &frame);
    char words[128];
    snprintf(words, sizeof words, "%.0f frames a second\n%.0f things drawn\n%.0f triangles",
             (double)(frame - frame_before) / (time - time_before), core_api->metric_read(things),
             core_api->metric_read(triangles));
    gfx_api->text_update(counts, words, nullptr);
    frame_before = frame;
    time_before = time;
}

// ---- the camera: it flies, or goes on foot

static constexpr float EYE_HEIGHT = 1.7f;

static cog_vec3 eye = {0, 2.6f, 15};
static float yaw = -0.02f, pitch = -0.08f;   // radians

// A drag that begins beside the controls looks around, to where it goes.
static void look_around(void) {
    static bool is_held;
    if (!platform_api->is_mouse_button_down(COG_MOUSE_LEFT)) is_held = false;
    else if (!is_held) is_held = platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT) && !ui_api->is_pointer_taken(ui);
    else {
        const float turn = 2.0f / (float)platform_api->get_window_size().h;
        const cog_vec2 moved = platform_api->get_mouse_delta();
        yaw -= moved.x * turn;
        pitch = cog_clamp(pitch - moved.y * turn, -1.5f, 1.5f);
    }
}

static void move_camera(void) {
    static constexpr float WALK_SPEED = 4, FLY_SPEED = 14, TURN_SPEED = 1.2f;   // a second
    const auto is_down = platform_api->is_key_down;
    const float ahead = pad_push.y + (float)(is_down(COG_KEY_W) || is_down(COG_KEY_UP)) -
                        (float)(is_down(COG_KEY_S) || is_down(COG_KEY_DOWN));
    const float right = (float)(is_down(COG_KEY_D) || is_down(COG_KEY_RIGHT)) -
                        (float)(is_down(COG_KEY_A) || is_down(COG_KEY_LEFT));
    yaw -= pad_push.x * TURN_SPEED / RATE;
    const bool is_walking = is_on[WALK_BUTTON];
    const cog_quat heading = cog_quat_from_euler(is_walking ? 0 : pitch, yaw, 0);
    const cog_vec3 way = cog_quat_rotate(heading, (cog_vec3){right, 0, -ahead});
    eye = cog_vec3_add(eye, cog_vec3_scale(way, (is_walking ? WALK_SPEED : FLY_SPEED) / RATE));
    eye.y = is_walking ? cog_lerp(eye.y, EYE_HEIGHT, 0.1f) : fmaxf(eye.y, 0.5f);
    *(cog_transform *)ecs_api->entity_write(world, camera, scene_api->transform_component()) =
        (cog_transform){eye, cog_quat_from_euler(pitch, yaw, 0), {1, 1, 1}};
}

// ---- the game

static void show_meadow(void) {
    cog_transform transforms[WALKER_COUNT];
    for (uint32_t i = 0; i < WALKER_COUNT; i++) transforms[i] = get_walker_transform(i);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    record_exhibits(buffer);
    record_field(buffer);
    record_copies(buffer, WALKER, transforms, WALKER_COUNT, walkers);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    start_walkers();
    is_shown = true;
    core_api->log(COG_LOG_INFO, "the meadow is shown");
}

static void record_sun(cog_command_buffer buffer) {
    const cog_transform transform = {{0}, cog_quat_from_euler(-0.75f, 0.7f, 0), {1, 1, 1}};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
        (const void *const[]){&transform, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 0.95f, 0.86f},
                                                       .intensity = 4}},
        2, nullptr);
    scene_api->set_ambient_light(scene, (cog_vec3){0.38f, 0.44f, 0.52f});
}

static void update(void *) {
    ui_api->input(ui);
    if (!is_shown && has_loaded()) show_meadow();
    if (is_shown) {
        answer_controls();
        look_around();
        move_camera();
        move_walkers();
        show_counts();
    }
    ui_api->update(ui);
    scene_api->update(scene);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_plugin_register_builtins_3d();   // the loader of glTF models, which makes levels, and skeletal animation
    cog_decoder_register_png();          // the cards' pictures
    cog_core_metrics_register();         // for the counts on the screen; before core_api is got
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();
    mesh_anim_api = cog_mesh_anim_api_get();

    platform_api->set_window_title("cog: lods");
    platform_api->set_window_size((cog_size){1000, 600});
    platform_api->set_update_rate(RATE, 0);

    fs_api->mount_read_only(fs_api->create_pack("data.pack"), "", 10);   // the example's data/

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    ui = ui_api->create(scene);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_transform transform = {eye, cog_quat_from_euler(pitch, yaw, 0), {1, 1, 1}};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&transform, &(cog_camera){.fov_y = 0.95f, .near_plane = 0.1f, .far_plane = 2000,
                                                        .layers = WORLD_LAYER, .clear_color = SKY}},
        2, &camera);
    record_sun(buffer);
    record_controls(buffer);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    set_slider(DETAIL_SLIDER, 1 / MOST_DETAIL);
    set_slider(FADE_SLIDER, 0.2f / LONGEST_FADE);
    set_slider(SMALLEST_SLIDER, sqrtf(1 / MOST_PIXELS));

    load_models();
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
