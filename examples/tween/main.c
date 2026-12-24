// The tween example: a few units on a grid of tiles, whose model is the game's own plain structs, holding where each
// unit stands and whether it is dead, and nothing of how it is shown. An update changes the model at once and schedules
// tweens on one timeline to make what is shown catch up; the view reads every shown value back through
// tween_api->get_*, handing the model's value in, and writes it to a pool of scene sprites. The timeline is stepped from
// the update by its seconds, and its markers are the only clock: the units' minds and the purge of a dead unit. It is
// drawn by the default render, its sprites made from pixels in code, so it reads no files. What to look for:
//
// - Five units on a 10 by 6 grid, each tinted its own colour, popping in where they appear.
// - Every 1.4 seconds one acts: a unit walks to a free tile, tile to tile, hopping at each step, the walk a sequence
//   of tweens with a hop alongside each. Click or tap a free tile and the nearest living unit walks there.
// - A second move given before the first ends blends into it, never jumping. Every fourth act does it by itself: the
//   unit, a third of the way into a step, is sent back to the tile it set out from, and eases to a stop and back as
//   its walk back blends out of the step it was taking, logging "unit <n> sent back before it arrived: its walk back
//   blends out of the step it was taking". Clicking again while a unit walks does it too: short of the middle of a
//   step it blends back the same way when the new tile is behind it; past the middle, or ahead, it finishes the step
//   and walks on from there.
// - Every fourth act, or a click on a unit, kills one: marked dead in the model at once, it finishes its walk, flashes
//   red and fades out, then its marker is drained and it is purged from the model, logging "unit <n> purged from the
//   model as its fade ended, <c> left". A new one appears a second later.
// - At the top left, how many units the model holds and how many of them are dead, fading.
// - No error in the log.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Updates per second; each steps the timeline by 1/RATE seconds.
enum { RATE = 60 };

// The world in art pixels, +Y up, the origin at the window's centre; the zoom makes it as large as fits the window.
enum { VIEW_WIDTH = 200, VIEW_HEIGHT = 120 };

// The grid: COLUMNS by ROWS tiles of TILE art pixels, row 0 at the top.
enum { COLUMNS = 10, ROWS = 6, TILE = 16 };

static constexpr cog_color WHITE = {255, 255, 255, 255};
static constexpr float PI = 3.14159265f;

// ---- the model: the game's own plain structs, its truth, with nothing of how it is shown

// A unit: who it is, the tile it stands on, or is going to, and whether it is dead. A dead unit stays in the model
// while its fade plays, so the view still draws it and the model still tells the truth.
typedef struct unit {
    uint64_t id;   // its addresses' hole, which a purge moving it in the array leaves as it is
    int column, row;
    bool dead;
} unit;

enum { MOST_UNITS = 8, LIVING = 5 };
static unit units[MOST_UNITS];
static int unit_count;
static uint64_t next_id = 1;

// The units' minds: they take turns acting, a move, a move sent back before it ends, a move, then a death.
static uint32_t acts;

// ---- the timeline and the paths of the values it overrides, each with the unit's id as its hole

static const cog_core_api *core_api;     // got right after the composition
static const cog_platform_api *platform_api;     // got right after the composition
static const cog_gfx_api *gfx_api;               // got right after the composition
static const cog_ecs_api *ecs_api;               // got right after the composition
static const cog_scene_api *scene_api;           // got right after the composition
static const cog_tween_api *tween_api;   // got right after the composition
static cog_timeline timeline;
static uint64_t position_path;   // "units[].position": a cog_vec2, the unit's tile as its column and row
static uint64_t hop_path;        // "units[].hop": a float, 0 to 1 through a step's hop, 0 in the model
static uint64_t color_path;      // "units[].color": a cog_color, its tint, from its id in the model
static uint64_t scale_path;      // "units[].scale": a float, 1 in the model

// The seconds a unit takes to walk one tile.
static const double STEP_SECONDS = 0.3;

// The markers: what comes due, in the top byte of its value, a tile in the next two, its column then its row, and
// the unit it is for in the rest.
enum marker { MARKER_ACT = 1, MARKER_SEND_BACK, MARKER_PURGE, MARKER_SPAWN };
static const double ACT_SECONDS = 1.4, SEND_BACK_SECONDS = 0.4, SPAWN_SECONDS = 1.0;

static uint64_t marker_value(enum marker marker, int column, int row, uint64_t id) {
    return (uint64_t)marker << 56 | (uint64_t)column << 48 | (uint64_t)row << 40 | id;
}

// cog's random numbers are a call each, so these are the example's own: xorshift32.
static uint32_t random_state = 2741;

static int random_below(int count) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return (int)((random_state >> 8) % (uint32_t)count);
}

static unit *find_unit(uint64_t id) {
    for (int i = 0; i < unit_count; i++)
        if (units[i].id == id) return &units[i];
    return nullptr;
}

static unit *unit_at(int column, int row) {
    for (int i = 0; i < unit_count; i++)
        if (units[i].column == column && units[i].row == row) return &units[i];
    return nullptr;
}

// A free tile chosen at random: one no unit of the model stands on, or is going to.
static void random_free_tile(int *column, int *row) {
    do {
        *column = random_below(COLUMNS);
        *row = random_below(ROWS);
    } while (unit_at(*column, *row));
}

static cog_vec2 tile_of(const unit *standing) {
    return (cog_vec2){(float)standing->column, (float)standing->row};
}

// A unit's tint, from its id: not the model's, but the view's, handed in as the model's value.
static cog_color color_of(uint64_t id) {
    static const cog_color colors[] = {{255, 120, 120, 255}, {255, 200, 90, 255}, {140, 230, 120, 255},
                                       {110, 200, 255, 255}, {200, 140, 255, 255}, {255, 160, 210, 255}};
    return colors[id % (sizeof colors / sizeof colors[0])];
}

// When everything scheduled on a unit has ended: a sequence starting there queues behind it.
static double unit_end(uint64_t id) {
    double end = tween_api->get_end(timeline, position_path, &id, 1);
    end = fmax(end, tween_api->get_end(timeline, color_path, &id, 1));
    return fmax(end, tween_api->get_end(timeline, scale_path, &id, 1));
}

// ---- what the game does: each changes the model at once and schedules what makes the view catch up

// A unit appears on a free tile, popping in: its tint from clear and its scale from nothing, alongside.
static void spawn(double start) {
    int column, row;
    random_free_tile(&column, &row);
    unit *born = &units[unit_count++];
    *born = (unit){next_id++, column, row, false};
    cog_color color = color_of(born->id), clear = color;
    clear.a = 0;
    cog_tween_sequence entrance = tween_api->sequence_make(timeline, start);
    tween_api->sequence_color(&entrance, color_path, &born->id, 1, clear, color, 0.3, COG_EASE_LINEAR);
    tween_api->sequence_with_float(&entrance, scale_path, &born->id, 1, 0, 1, 0.5, COG_EASE_BACK_OUT);
}

// Places a step of a walk from *at to the tile to, after what the walk placed so far, lasting length, its hop
// alongside from hop to the top and down.
static void place_step(cog_tween_sequence *walk, uint64_t id, cog_vec2 *at, cog_vec2 to, double length, float hop) {
    tween_api->sequence_vec2(walk, position_path, &id, 1, *at, to, length, COG_EASE_LINEAR);
    tween_api->sequence_with_float(walk, hop_path, &id, 1, hop, 1, length, COG_EASE_LINEAR);
    *at = to;
}

// Whether a shown coordinate lies between two tiles' rather than on one's.
static bool between(float coordinate) {
    return fabsf(coordinate - roundf(coordinate)) > 1e-4f;
}

// The walker walks to the tile at column and row, from where it is shown at now, starting at start: along its row
// first, then along its column, one tile a step.
//
// One still walking keeps the step it is taking: that step alone is scheduled again, the rest of its old walk
// cancelled. Past the step's middle, it finishes it, and the new walk starts there. Short of it, when the new tile is
// behind, the new walk's first step heads back at once, blending out of the old step: it starts with no weight and,
// lasting twice what is left of the old one, has its full weight when the old one ends with none, so the unit eases
// to a stop and back, never jumping.
static void walk(unit *walker, int column, int row, double start) {
    uint64_t id = walker->id;
    double now = tween_api->timeline_get_now(timeline);
    cog_vec2 at = tween_api->get_vec2(timeline, position_path, &id, 1, tile_of(walker));
    float hop = tween_api->get_float(timeline, hop_path, &id, 1, 0);
    tween_api->cancel(timeline, position_path, &id, 1);
    tween_api->cancel(timeline, hop_path, &id, 1);
    cog_tween_sequence steps = tween_api->sequence_make(timeline, start);
    // A unit is shown on the grid's lines, between two tiles along one of them at most. The step it is taking goes
    // toward its old tile, the model's before this move: it is scheduled again from the tile it left, started as far
    // in the past as it had come, so that it shows the unit where it was, its hop going on from where it was.
    bool along_row = between(at.x);
    if (along_row || between(at.y)) {
        float coordinate = along_row ? at.x : at.y;
        bool forward = (float)(along_row ? walker->column : walker->row) > coordinate;
        bool back = forward != ((float)(along_row ? column : row) > coordinate);
        float ahead = forward ? ceilf(coordinate) : floorf(coordinate), left = ahead + (forward ? -1.0f : 1.0f);
        double done = fabsf(coordinate - left), remaining = (1 - done) * STEP_SECONDS;
        cog_vec2 from = at, to = at;
        *(along_row ? &from.x : &from.y) = left;
        *(along_row ? &to.x : &to.y) = ahead;
        tween_api->vec2(timeline, position_path, &id, 1, from, to, now - done * STEP_SECONDS, STEP_SECONDS,
                       COG_EASE_LINEAR);
        tween_api->f32(timeline, hop_path, &id, 1, hop, 1, now, remaining, COG_EASE_LINEAR);
        if (back && done <= 0.5)
            place_step(&steps, id, &at, from, 2 * remaining, hop);
        else {
            steps = tween_api->sequence_make(timeline, now + remaining);
            at = to;
        }
    }
    walker->column = column;
    walker->row = row;
    while ((int)at.x != column)
        place_step(&steps, id, &at, (cog_vec2){at.x + (at.x < column ? 1 : -1), at.y}, STEP_SECONDS, 0);
    while ((int)at.y != row)
        place_step(&steps, id, &at, (cog_vec2){at.x, at.y + (at.y < row ? 1 : -1)}, STEP_SECONDS, 0);
}

// The walker walks to a free tile chosen at random.
static void wander(unit *walker, double start) {
    int column, row;
    random_free_tile(&column, &row);
    walk(walker, column, row, start);
}

// The victim dies: dead in the model at once, it stays there while, once everything scheduled on it has ended, it
// flashes red and fades out, shrinking; then its marker comes due, and its drain purges it.
static void kill(unit *victim, double start) {
    victim->dead = true;
    core_api->log(COG_LOG_INFO, "unit %llu dies: marked dead in the model, fading", (unsigned long long)victim->id);
    static constexpr cog_color flash = {255, 60, 60, 255}, gone = {255, 60, 60, 0};
    cog_tween_sequence death = tween_api->sequence_make(timeline, fmax(start, unit_end(victim->id)));
    tween_api->sequence_color(&death, color_path, &victim->id, 1, color_of(victim->id), flash, 0.15, COG_EASE_QUAD_OUT);
    tween_api->sequence_color(&death, color_path, &victim->id, 1, flash, gone, 0.8, COG_EASE_QUAD_IN);
    tween_api->sequence_with_float(&death, scale_path, &victim->id, 1, 1, 0.5, 0.8, COG_EASE_QUAD_IN);
    tween_api->sequence_mark(&death, marker_value(MARKER_PURGE, 0, 0, victim->id));
}

// A living unit chosen at random, or none.
static unit *random_living(void) {
    unit *living[MOST_UNITS];
    int count = 0;
    for (int i = 0; i < unit_count; i++)
        if (!units[i].dead) living[count++] = &units[i];
    return count ? living[random_below(count)] : nullptr;
}

static int living_count(void) {
    int count = 0;
    for (int i = 0; i < unit_count; i++) count += !units[i].dead;
    return count;
}

// A unit's turn, from its marker: a move, a move sent back before it ends, a move, then a death. The next comes
// ACT_SECONDS later.
static void act(double due) {
    unit *actor = random_living();
    uint32_t turn = acts++ % 4;
    if (actor && turn == 3 && living_count() > 2)
        kill(actor, due);
    else if (actor) {
        int column = actor->column, row = actor->row;
        wander(actor, due);
        if (turn == 1)
            tween_api->mark(timeline, due + SEND_BACK_SECONDS, marker_value(MARKER_SEND_BACK, column, row, actor->id));
    }
    tween_api->mark(timeline, due + ACT_SECONDS, marker_value(MARKER_ACT, 0, 0, 0));
}

// Acts on each marker that came due, at the time it was due.
static void drain_markers(void) {
    uint64_t value;
    double due;
    while (tween_api->timeline_next_marker(timeline, &value, &due)) {
        uint64_t id = value & ((1ull << 40) - 1);
        int column = (int)(value >> 48 & 0xff), row = (int)(value >> 40 & 0xff);
        unit *marked = find_unit(id);
        switch ((enum marker)(value >> 56)) {
        case MARKER_ACT: act(due); break;
        case MARKER_SEND_BACK:
            if (marked && !marked->dead && !unit_at(column, row)) {
                core_api->log(COG_LOG_INFO,
                        "unit %llu sent back before it arrived: its walk back blends out of the step it was taking",
                        (unsigned long long)id);
                walk(marked, column, row, due);
            }
            break;
        case MARKER_PURGE:
            if (marked) {
                *marked = units[--unit_count];
                core_api->log(COG_LOG_INFO, "unit %llu purged from the model as its fade ended, %d left",
                        (unsigned long long)id, unit_count);
                tween_api->mark(timeline, due + SPAWN_SECONDS, marker_value(MARKER_SPAWN, 0, 0, 0));
            }
            break;
        case MARKER_SPAWN: spawn(due); break;
        }
    }
}

// ---- the view: a pool of sprites, one a unit, whose every shown value is read through the timeline

static cog_world world;
static cog_scene scene;
static cog_entity camera;
static cog_size framed;   // the window's size the camera was last fitted to
static cog_entity pool[MOST_UNITS];

// Where a tile's centre is in the world: the grid centred on the origin, row 0 at the top.
static cog_vec2 tile_position(cog_vec2 tile) {
    return (cog_vec2){(tile.x - (COLUMNS - 1) / 2.0f) * TILE, ((ROWS - 1) / 2.0f - tile.y) * TILE};
}

// The tile under a pixel of the window, false when there is none.
static bool tile_under(cog_vec2 pixel, int *column, int *row) {
    cog_ray ray;
    if (!scene_api->camera_get_ray(scene, camera, pixel, &ray)) return false;
    *column = (int)floorf(ray.origin.x / TILE + COLUMNS / 2.0f);
    *row = (int)floorf(ROWS / 2.0f - ray.origin.y / TILE);
    return *column >= 0 && *column < COLUMNS && *row >= 0 && *row < ROWS;
}

// A click or a tap on a unit kills it; on a free tile it sends the nearest living unit there, where it is shown.
static void read_click(void) {
    int column, row;
    if (!platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT) || !tile_under(platform_api->get_mouse_position(), &column, &row)) return;
    unit *there = unit_at(column, row);
    if (there) {
        if (!there->dead && living_count() > 1) kill(there, tween_api->timeline_get_now(timeline));
        return;
    }
    unit *nearest = nullptr;
    float nearest_distance = INFINITY;
    for (int i = 0; i < unit_count; i++) {
        if (units[i].dead) continue;
        cog_vec2 at = tween_api->get_vec2(timeline, position_path, &units[i].id, 1, tile_of(&units[i]));
        float distance = fabsf(at.x - (float)column) + fabsf(at.y - (float)row);
        if (distance < nearest_distance) {
            nearest = &units[i];
            nearest_distance = distance;
        }
    }
    if (nearest) walk(nearest, column, row, tween_api->timeline_get_now(timeline));
}

// Shows each unit of the model through a sprite of the pool, every value as the timeline shows it, and hides the rest.
static void show_units(void) {
    for (int i = 0; i < MOST_UNITS; i++) {
        cog_sprite *sprite = ecs_api->entity_write(world, pool[i], scene_api->sprite_component());
        if (i >= unit_count) {
            sprite->color = (cog_color){};
            continue;
        }
        uint64_t id = units[i].id;
        cog_vec2 tile = tween_api->get_vec2(timeline, position_path, &id, 1, tile_of(&units[i]));
        float hop = tween_api->get_float(timeline, hop_path, &id, 1, 0);
        float scale = tween_api->get_float(timeline, scale_path, &id, 1, 1);
        sprite->color = tween_api->get_color(timeline, color_path, &id, 1, color_of(id));
        cog_vec2 at = tile_position(tile);
        cog_transform *transform = ecs_api->entity_write(world, pool[i], scene_api->transform_component());
        // Lower on the screen is nearer, so a unit in front of another covers it.
        *transform = (cog_transform){{at.x, at.y + 4 * sinf(PI * hop), tile.y * 0.01f}, cog_quat_identity(),
                                     {scale, scale, 1}};
    }
}

static void update(void *) {
    // The largest whole zoom at which the view fits the window, so every art pixel is a square of screen pixels.
    cog_size window = platform_api->get_window_size();
    if (window.w != framed.w || window.h != framed.h) {
        framed = window;
        int zoom = (int)fminf((float)window.w / VIEW_WIDTH, (float)window.h / VIEW_HEIGHT);
        cog_camera *shown = ecs_api->entity_write(world, camera, scene_api->camera_component());
        shown->height = (float)window.h / (float)(zoom < 1 ? 1 : zoom);
    }

    tween_api->timeline_step(timeline, 1.0 / RATE);
    drain_markers();
    read_click();
    show_units();
    scene_api->update(scene);

    int dead = unit_count - living_count();
    char text[96];
    snprintf(text, sizeof text, "%d units in the model, %d of them dead, fading", unit_count, dead);
    scene_api->debug_text_2d(scene, (cog_vec2){8, 8}, text, WHITE, 0);
    scene_api->debug_text_2d(scene, (cog_vec2){8, 24},
                            "click a free tile: the nearest unit walks there; click a unit: it dies", WHITE, 0);
}

// ---- pixels drawn in code

static cog_gfx_atlas atlas;

// Inserts pixel art, one character a pixel: palette[i] for keys[i], clear for any other. Its rows are all as wide.
static cog_gfx_sprite insert_art(const char *const *rows, int height, const char *keys, const cog_color *palette) {
    cog_color pixels[16 * 16] = {};
    int width = (int)strlen(rows[0]);
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            const char *key = strchr(keys, rows[y][x]);
            if (key) pixels[y * width + x] = palette[key - keys];
        }
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas,
                                 (cog_bytes){pixels, (size_t)(width * height) * sizeof(cog_color)},
                                 (cog_size){width, height}, nullptr);   // copied
}

#define ART(rows) rows, (int)(sizeof rows / sizeof rows[0])

// A tile of grass, its edge darker so the grid shows.
static cog_gfx_sprite make_tile(void) {
    static const char *const rows[] = {
        "dddddddddddddddd", "dggggggggggggggd", "dgggggGggggggggd", "dggggggggggGgggd",
        "dggGgggggggggggd", "dggggggggggggggd", "dgggggggGggggggd", "dggggggggggggggd",
        "dggggggggggggGgd", "dgGggggggggggggd", "dggggggGgggggggd", "dggggggggggggggd",
        "dgggggggggggGggd", "dggGgggggggggggd", "dggggggggggggggd", "dddddddddddddddd",
    };
    static const cog_color palette[] = {{86, 150, 70, 255}, {110, 176, 84, 255}, {130, 196, 96, 255}};
    return insert_art(ART(rows), "dgG", palette);
}

// A round unit with eyes, white so its tint colours it.
static cog_gfx_sprite make_unit(void) {
    static const char *const rows[] = {
        "....######....", "..##########..", ".############.", ".###ww###ww##.", "####wk###wk###",
        "####wk###wk###", "##############", "##############", "#s##########s#", ".ss########ss.",
        ".sssssssssss..", "..ssssssssss..", "...ff....ff...",
    };
    static const cog_color palette[] = {{240, 240, 240, 255}, {176, 176, 190, 255}, {255, 255, 255, 255},
                                        {20, 20, 30, 255},    {90, 90, 104, 255}};
    return insert_art(ART(rows), "#swkf", palette);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    tween_api = cog_tween_api_get();

    platform_api->set_window_title("cog: tweens");
    platform_api->set_update_rate(RATE, 0);

    atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST});
    cog_gfx_sprite tile = make_tile(), body = make_unit();

    timeline = tween_api->timeline_create();
    position_path = tween_api->path("units[].position");
    hop_path = tween_api->path("units[].hop");
    color_path = tween_api->path("units[].color");
    scale_path = tween_api->path("units[].scale");

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_camera view = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {30, 34, 52, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->camera_component()}, (const void *[]){&view}, 1,
                                            &camera);

    // The grid, behind the units.
    cog_transform tile_transforms[COLUMNS * ROWS];
    cog_sprite tile_sprites[COLUMNS * ROWS];
    for (int row = 0; row < ROWS; row++)
        for (int column = 0; column < COLUMNS; column++) {
            cog_vec2 at = tile_position((cog_vec2){(float)column, (float)row});
            tile_transforms[row * COLUMNS + column] = (cog_transform){{at.x, at.y, -1}, cog_quat_identity(), {1, 1, 1}};
            tile_sprites[row * COLUMNS + column] = (cog_sprite){tile, {0, 0}, WHITE};
        }
    ecs_api->command_buffer_create_entities(buffer, COLUMNS * ROWS,
                                            (cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
                                            (const void *[]){tile_transforms, tile_sprites}, 2, nullptr);

    // The pool of unit sprites, hidden until the view shows a unit through one.
    cog_transform pool_transforms[MOST_UNITS];
    cog_sprite pool_sprites[MOST_UNITS];
    for (int i = 0; i < MOST_UNITS; i++) {
        pool_transforms[i] = (cog_transform){{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
        pool_sprites[i] = (cog_sprite){body, {0, 0}, {}};
    }
    ecs_api->command_buffer_create_entities(buffer, MOST_UNITS,
                                            (cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
                                            (const void *[]){pool_transforms, pool_sprites}, 2, pool);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    for (int i = 0; i < LIVING; i++) spawn(0.1 * i);
    tween_api->mark(timeline, 1.0, marker_value(MARKER_ACT, 0, 0, 0));

    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
