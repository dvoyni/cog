// Wickwalk's levels, read from data.pack by the loaders the game registers. A level's id is its level file, a line a
// setting, its name, a space and its value:
//
//   name    the level's name, which the floor's top left shows
//   map     the path of its map, read with fs_api->resource_read
//   wisps   how many wisps its first round has
//   speed   how fast they drift then, in art pixels a second
//   cube    the material of its cube stones, an id under materials/
//   sphere  the material of its sphere stones
//
// Lines starting with '#' are comments. Its materials are its dependencies: gotten by the loader, they load with the
// level, and a material no other level holds goes when it is unloaded. The map lays the lanterns and the stones out
// (game.h). What the two files give is made into the level's id as CPU data, a level, once the map is read.

#include "game.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const level_ids[LEVEL_COUNT] = {"levels/1.level", "levels/2.level", "levels/3.level"};

// ---- materials

// The uniform data of cog:shaders/lit's "material" binding, as WGSL lays out its CogLitMaterial: a vec4f, a vec3f
// with the f32 after it in its last 4 bytes, one more f32, and padding to a multiple of 16 bytes.
typedef struct lit_material {
    float base_color[4];   // linear RGBA
    float emissive[3];     // linear RGB
    float metallic, roughness;
    float padding[3];
} lit_material;

// The stones' materials, by name: rough stone in greens and greys, which the moon and the lantern light alike.
static const struct {
    const char *name;
    float base_color[3];
} stone_materials[] = {
    {"granite", {0.40f, 0.42f, 0.45f}},
    {"moss", {0.22f, 0.42f, 0.18f}},
    {"jade", {0.16f, 0.50f, 0.36f}},
    {"verdigris", {0.22f, 0.48f, 0.44f}},
};

// The loader of "materials/<name>": a cog:shaders/lit material of the name's colour, from no file.
static void load_material(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    const char *name = id + strlen("materials/");
    for (size_t i = 0; i < sizeof stone_materials / sizeof stone_materials[0]; i++) {
        if (strcmp(name, stone_materials[i].name) != 0) continue;
        const float *color = stone_materials[i].base_color;
        cog_material material = scene_api->material_create(res, &(cog_material_desc){
            .shader = gfx_api->shader_get("cog:shaders/lit")});
        lit_material data = {.base_color = {color[0], color[1], color[2], 1}, .roughness = 0.85f};
        scene_api->material_set_binding(material, "material", (cog_gfx_bind){.data = COG_BYTES(data)});   // copied
        return;
    }
    core_api->resource_fail(res, "no stone is made of %s", name);
}

// ---- levels

// What a level's loader has read of its level file, kept for its map's read, and the level made of both. One per
// level, since an id loads once at a time; the reads' callbacks run after the loader returns.
typedef struct level_draft {
    level level;
    char map[64];
} level_draft;

static level_draft drafts[LEVEL_COUNT];

// Copies the n bytes at from into a string of size bytes: false if they don't fit.
static bool copy_value(char *to, size_t size, const char *from, size_t n) {
    if (n == 0 || n >= size) return false;
    memcpy(to, from, n);
    to[n] = '\0';
    return true;
}

// The next line of text, from *at up to its end, which it moves past: its length without its '\n' or "\r\n".
static size_t next_line(const char **at, const char *end, const char **line) {
    *line = *at;
    const char *stop = memchr(*at, '\n', (size_t)(end - *at));
    *at = stop ? stop + 1 : end;
    size_t length = (size_t)((stop ? stop : end) - *line);
    if (length && (*line)[length - 1] == '\r') length--;
    return length;
}

// Reads the map into draft's level: false, failing res with the reason, if it is not one.
static bool read_map(cog_resource res, level_draft *draft, cog_bytes file) {
    level *l = &draft->level;
    int lanterns = 0, row = 0;
    l->stone_count = 0;
    const char *at = file.ptr, *end = at + file.size;
    while (at < end) {
        const char *line;
        size_t length = next_line(&at, end, &line);
        if (length == 0 || line[0] == '#') continue;
        if (row == MAP_ROWS || length != MAP_COLUMNS) {
            core_api->resource_fail(res, "its map %s is not %d rows of %d cells", draft->map, MAP_ROWS, MAP_COLUMNS);
            return false;
        }
        for (int column = 0; column < MAP_COLUMNS; column++) {
            cog_vec2 cell = {((float)column - (MAP_COLUMNS - 1) / 2.0f) * MAP_CELL,
                             ((MAP_ROWS - 1) / 2.0f - (float)row) * MAP_CELL};
            char c = line[column];
            if (c == 'L' && lanterns < LANTERNS) l->lanterns[lanterns++] = cell;
            else if ((c == 'C' || c == 'O') && l->stone_count < MOST_STONES)
                l->stones[l->stone_count++] = (stone){c == 'C' ? STONE_CUBE : STONE_SPHERE, cell};
            else if (c != '.') {
                core_api->resource_fail(res, "its map %s has a '%c' too many or unknown at row %d, column %d", draft->map,
                                  c, row + 1, column + 1);
                return false;
            }
        }
        row++;
    }
    if (row != MAP_ROWS || lanterns != LANTERNS) {
        core_api->resource_fail(res, "its map %s is not %d rows of %d cells with %d lanterns", draft->map, MAP_ROWS,
                          MAP_COLUMNS, LANTERNS);
        return false;
    }
    return true;
}

// The map's read: the level is made of both files once it is read.
static void map_read(void *payload, cog_resource res, cog_file_state state, cog_bytes file) {
    level_draft *draft = payload;
    if (state != COG_FILE_READY) {
        core_api->resource_fail(res, "its map %s %s", draft->map,
                          state == COG_FILE_NOT_FOUND ? "is missing" : "is unreadable");
        return;
    }
    if (read_map(res, draft, file)) core_api->data_create(res, COG_BYTES(draft->level));   // copied
}

// Whether the key of key_length bytes is name.
static bool key_is(const char *key, size_t key_length, const char *name) {
    return key_length == strlen(name) && !memcmp(key, name, key_length);
}

// Reads one setting, its key of key_length bytes and its value, a string, into draft: false, failing res with the
// reason, if it is not one.
static bool read_setting(cog_resource res, level_draft *draft, const char *key, size_t key_length, const char *value) {
    level *l = &draft->level;
    char *rest;
    if (key_is(key, key_length, "name")) {
        if (copy_value(l->name, sizeof l->name, value, strlen(value))) return true;
    } else if (key_is(key, key_length, "map")) {
        if (copy_value(draft->map, sizeof draft->map, value, strlen(value))) return true;
    } else if (key_is(key, key_length, "wisps")) {
        l->wisps = (int)strtol(value, &rest, 10);
        if (!*rest && l->wisps >= 1 && l->wisps <= MOST_WISPS) return true;
    } else if (key_is(key, key_length, "speed")) {
        l->wisp_speed = strtof(value, &rest);
        if (!*rest && l->wisp_speed > 0) return true;
    } else if (key_is(key, key_length, "cube") || key_is(key, key_length, "sphere")) {
        if (!strncmp(value, "materials/", strlen("materials/"))) {
            // A dependency: it loads with the level, and its handle draws once it is ready.
            l->materials[key_is(key, key_length, "cube") ? STONE_CUBE : STONE_SPHERE] = scene_api->material_get(value);
            return true;
        }
    }
    core_api->resource_fail(res, "its setting \"%.*s %s\" is unknown or out of range", (int)key_length, key, value);
    return false;
}

// The loader of the game's levels: reads the level file's settings, then its map.
static void load_level(void *, cog_resource res, const char *id, cog_bytes file, cog_bytes, bool) {
    level_draft *draft = nullptr;
    for (int i = 0; i < LEVEL_COUNT; i++)
        if (!strcmp(id, level_ids[i])) draft = &drafts[i];
    if (!draft) {
        core_api->resource_fail(res, "it is none of the game's levels");
        return;
    }
    *draft = (level_draft){};
    const char *at = file.ptr, *end = at + file.size;
    while (at < end) {
        const char *line;
        size_t length = next_line(&at, end, &line);
        if (length == 0 || line[0] == '#') continue;
        const char *space = memchr(line, ' ', length);
        size_t key_length = space ? (size_t)(space - line) : length;
        char value[64] = "";
        if (space && !copy_value(value, sizeof value, space + 1, length - key_length - 1)) {
            core_api->resource_fail(res, "its %.*s is empty or too long", (int)key_length, line);
            return;
        }
        if (!read_setting(res, draft, line, key_length, value)) return;
    }
    if (!draft->level.name[0] || !draft->map[0] || !draft->level.wisps || !draft->level.wisp_speed ||
        !draft->level.materials[STONE_CUBE].id || !draft->level.materials[STONE_SPHERE].id) {
        core_api->resource_fail(res, "it lacks one of its settings: name, map, wisps, speed, cube and sphere");
        return;
    }
    fs_api->resource_read(res, draft->map, map_read, draft);
}

void levels_register(void) {
    core_api->loader_register("levels/*.level", COG_LOADER_READ_FILE, load_level, nullptr);
    core_api->loader_register("materials/*", 0, load_material, nullptr);
}
