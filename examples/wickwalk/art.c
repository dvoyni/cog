// Wickwalk's sprites, all drawn in code into one atlas by the loaders the game registers, from no file. Each
// sprite is an id under "art/": the game gets it by id while it still loads and never waits, and after a device loss
// the loaders run again into the same ids, refilling the atlas with no code of the game's.

#include "game.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static cog_gfx_atlas atlas;

const cog_color cloak_color = {46, 128, 140, 255}, wall_outline_color = {14, 12, 22, 255};

// Pixel art, one character a pixel: palette[i] for keys[i], clear for any other. Its rows are all as wide, at most 16
// pixels and 16 rows.
static cog_gfx_sprite insert_art(cog_resource res, const char *const *rows, int h, const char *keys,
                                 const cog_color *palette, const cog_gfx_sprite_desc *desc) {
    cog_color pixels[16 * 16] = {};
    int w = (int)strlen(rows[0]);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const char *key = strchr(keys, rows[y][x]);
            if (key) pixels[y * w + x] = palette[key - keys];
        }
    return gfx_api->atlas_insert(res, atlas, (cog_bytes){pixels, (size_t)(w * h) * sizeof(cog_color)}, (cog_size){w, h},
                                 desc);   // copied
}

#define ROWS(rows) rows, (int)(sizeof rows / sizeof rows[0])

// ---- the lamplighter's walk

const float walk_durations[WALK_FRAMES] = {0.14f, 0.1f, 0.14f, 0.1f};

// Frame i of the lamplighter facing right, 12 by 16, its pivot at its centre: a hat, a teal cloak whose middle is the
// same in every frame, a lantern in its right hand that bobs up a pixel as its legs pass each other, and its legs.
static cog_gfx_sprite insert_walk_frame(cog_resource res, int i) {
    static const char *const body[] = {
        "....hhhh....",
        "...hhhhhh...",
        ".bbbbbbbbbb.",
        "....sssk....",
        "....ssss....",
        "...cccccc...",
        "..cccccccc..",
        "..ccccccccs.",
        "..cccccccc.y",
        "..cccccccc.Y",
        "..cccccccc.Y",
        "...cccccc..y",
    };
    static const char *const legs[WALK_FRAMES][4] = {
        {"...pp..pp...", "..pp....pp..", ".pp......pp.", ".ff......ff."},   // striding
        {"....pppp....", "....pp.pp...", "....pp..pp..", "....ff..ff.."},   // passing
        {"...pp..pp...", "..pp....pp..", ".pp......pp.", ".ff......ff."},   // striding
        {"....pppp....", "...pp.pp....", "..pp..pp....", "..ff..ff...."},   // passing
    };
    bool bob = i % 2;
    const char *rows[16];
    for (int y = 0; y < 12; y++) rows[y] = body[y];
    if (bob) {
        // The lantern a row higher: its rows rise past the hand, which holds it from above.
        static const char *const raised[] = {"..ccccccccsy", "..cccccccc.Y", "..cccccccc.Y", "..cccccccc.y",
                                             "...cccccc..."};
        for (int y = 0; y < 5; y++) rows[7 + y] = raised[y];
    }
    for (int y = 0; y < 4; y++) rows[12 + y] = legs[i][y];
    const cog_color palette[] = {
        {60, 44, 80, 255}, {40, 30, 56, 255}, {240, 196, 150, 255}, {20, 16, 24, 255},   {255, 214, 110, 255},
        cloak_color,       {70, 62, 90, 255}, {34, 26, 30, 255},    {150, 116, 64, 255},
    };
    return insert_art(res, rows, 16, "hbskYcpfy", palette, nullptr);
}

// The sheet's loader: draws and inserts each frame into its sub-id, then creates the flipbook of them into the sheet's
// own handle, which waits until they are placed. On a reload after device loss, the same calls refill what was lost.
static void load_walk(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    cog_gfx_sprite frames[WALK_FRAMES];
    for (int i = 0; i < WALK_FRAMES; i++) {
        char sub_id[64];
        snprintf(sub_id, sizeof sub_id, WALK_SHEET "#walk/%d", i);
        frames[i] = insert_walk_frame(core_api->resource_id(sub_id), i);
    }
    scene_api->animation_create_flipbook(res, frames, WALK_FRAMES, walk_durations, 0);
}

// ---- everything else, one sprite an id

// A shadow wisp, 10 by 10, see-through at its edges.
static void draw_wisp(cog_resource res) {
    static const char *const rows[] = {
        "...wwww...", "..wWWWWw..", ".wWWWWWWw.", ".wWkWWkWw.", "wWWWWWWWWw",
        "wWWWWWWWWw", "wWWWWWWWWw", ".wWWWWWWw.", ".wWw.wWWw.", "..w...w.w.",
    };
    static const cog_color palette[] = {{120, 100, 220, 130}, {176, 156, 255, 210}, {30, 20, 60, 255}};
    insert_art(res, ROWS(rows), "wWk", palette, nullptr);
}

// A lantern on its post, 8 by 14, its pivot at its centre; dark, or lit with its glass glowing.
static void draw_lantern(cog_resource res, bool lit) {
    static const char *const rows[] = {
        "...yy...", "..yyyy..", ".yggggy.", ".yggggy.", ".yggggy.", ".yggggy.", "..yyyy..",
        "...pp...", "...pp...", "...pp...", "...pp...", "...pp...", "..pppp..", ".pppppp.",
    };
    const cog_color palette[] = {lit ? (cog_color){214, 170, 90, 255} : (cog_color){96, 84, 70, 255},
                                 lit ? (cog_color){255, 230, 140, 255} : (cog_color){40, 44, 60, 255},
                                 {52, 48, 62, 255}};
    insert_art(res, ROWS(rows), "ygp", palette, nullptr);
}

// The spark the lamplighter throws, 6 by 6: even, so its centre pivot falls on a pixel's edge.
static void draw_spark(cog_resource res) {
    static const char *const rows[] = {"..oo..", ".oYYo.", "oYWWYo", "oYWWYo", ".oYYo.", "..oo.."};
    static const cog_color palette[] = {{255, 140, 40, 200}, {255, 214, 110, 255}, {255, 255, 240, 255}};
    insert_art(res, ROWS(rows), "oYW", palette, nullptr);
}

// A life: a small flame, 6 by 8.
static void draw_life(cog_resource res) {
    static const char *const rows[] = {"...o..", "..oo..", "..oYo.", ".oYYo.", ".oYWYo", "oYWWYo", "oYWWYo", ".oYYo."};
    static const cog_color palette[] = {{255, 120, 40, 255}, {255, 214, 110, 255}, {255, 255, 240, 255}};
    insert_art(res, ROWS(rows), "oYW", palette, nullptr);
}

// A 16 by 16 tile of the yard's cobbles, staggered rows of 8 by 8 stones with mortar between, wrapped to repeat at its
// pixel size: its ends meet.
static void draw_floor(cog_resource res) {
    static const cog_color mortar = {22, 22, 34, 255}, stones[] = {{38, 40, 58, 255}, {44, 46, 64, 255}};
    cog_color pixels[16 * 16];
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            int row = y / 8, sx = (x + row * 4) % 16;
            bool joint = y % 8 == 7 || sx % 8 == 7;
            pixels[y * 16 + x] = joint ? mortar : stones[(sx / 8 + row) % 2];
        }
    gfx_api->atlas_insert(res, atlas, COG_BYTES(pixels), (cog_size){16, 16},
                          &(cog_gfx_sprite_desc){.flags = COG_GFX_SPRITE_WRAP});
}

// The yard's wall, a 24 by 24 9-slice whose WALL-pixel border keeps its size: an outline, stone with a mortar line,
// and a dark inner edge. The middle is clear; the floor fills it.
static void draw_wall(cog_resource res) {
    enum { SIZE = 24, LAST = SIZE - 1 };
    static const cog_color stone = {78, 72, 96, 255}, mortar = {58, 52, 74, 255}, inner = {30, 28, 44, 255};
    cog_color pixels[SIZE * SIZE] = {};
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++) {
            int from_x = x < LAST - x ? x : LAST - x, from_y = y < LAST - y ? y : LAST - y;
            int edge = from_x < from_y ? from_x : from_y;
            if (edge >= WALL) continue;
            pixels[y * SIZE + x] = edge == 0           ? wall_outline_color
                                   : edge == WALL - 1  ? inner
                                   : edge == WALL / 2  ? mortar
                                                       : stone;
        }
    gfx_api->atlas_insert(res, atlas, COG_BYTES(pixels), (cog_size){SIZE, SIZE},
                          &(cog_gfx_sprite_desc){.nine_slice = {WALL, WALL, WALL, WALL}});
}

// A disc size pixels across, its middle on a pixel's corner: its outer ring_width pixels in ring, the rest in fill,
// and the button's middle, within core of it, in button_color.
static void draw_disc(cog_resource res, int size, int ring_width, cog_color ring, cog_color fill, float core) {
    cog_color pixels[CONTROL_PIXELS * CONTROL_PIXELS] = {};
    float radius = (float)size / 2;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            float from_middle = hypotf((float)x + 0.5f - radius, (float)y + 0.5f - radius);
            if (from_middle > radius) continue;
            pixels[y * size + x] = from_middle <= core                  ? button_color
                                   : from_middle > radius - (float)ring_width ? ring
                                                                       : fill;
        }
    gfx_api->atlas_insert(res, atlas, (cog_bytes){pixels, (size_t)(size * size) * sizeof(cog_color)},
                          (cog_size){size, size}, nullptr);   // copied
}

// The touch controls: the stick, a ring the knob moves in; the knob; and the button, a spark's colours.
static const cog_color control_ring = {206, 198, 228, 200}, control_fill = {40, 36, 60, 110};

// The loader of every "art/" id but the sheet's, by its name; the most literal pattern wins, so the sheet's own loader
// takes its id.
static void load_art(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    const char *name = id + strlen("art/");
    if (!strcmp(name, "wisp")) draw_wisp(res);
    else if (!strcmp(name, "lantern")) draw_lantern(res, false);
    else if (!strcmp(name, "lantern-lit")) draw_lantern(res, true);
    else if (!strcmp(name, "spark")) draw_spark(res);
    else if (!strcmp(name, "life")) draw_life(res);
    else if (!strcmp(name, "floor")) draw_floor(res);
    else if (!strcmp(name, "wall")) draw_wall(res);
    else if (!strcmp(name, "stick")) draw_disc(res, CONTROL_PIXELS, 2, control_ring, control_fill, 0);
    else if (!strcmp(name, "knob"))
        draw_disc(res, CONTROL_PIXELS / 2, 1, control_ring, (cog_color){206, 198, 228, 160}, 0);
    else if (!strcmp(name, "button")) draw_disc(res, CONTROL_PIXELS, 2, (cog_color){255, 140, 40, 220},
                                                (cog_color){255, 140, 40, 120}, 4);
    else core_api->resource_fail(res, "no sprite is drawn for %s", id);
}

void art_register(cog_gfx_atlas into) {
    atlas = into;
    core_api->loader_register("art/*", 0, load_art, nullptr);
    core_api->loader_register(WALK_SHEET, 0, load_walk, nullptr);
}
