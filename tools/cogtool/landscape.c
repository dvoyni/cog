// cogtool cut-landscape (architecture.md, Terrain: For artists): one large land cut into terrains side by side, a file,
// heights, splat maps of the grounds it uses and a part of the colour picture for each, and a prefab that places them
// all. Its numbers are copied and never worked out again, so the row or the column two terrains share is the same in
// both. All that may be wrong in what it is given is found before anything is written.

#include "cogtool.h"
#include "cog/json.h"
#include "platform/builtin/base/pack_format.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

// The fewest and the most squares a side of a terrain (architecture.md, Terrain: Size and heights).
constexpr uint64_t least_squares = 16, most_squares = 4096;

// A height that is a hole, where the landscape says it has holes.
constexpr uint16_t hole = 65535;

// The channels of a splat map, a ground's weight in each, and the most grounds of a terrain, in two of them.
constexpr uint32_t splat_channels = 4, most_grounds = 8;

// A key that goes into each terrain's file as it stands: both point into the landscape's file.
typedef struct passed_key {
    cog_json_string name; // between its quotes, its escapes as written
    cog_bytes value;
} passed_key;

// A channel of the landscape's splat maps.
typedef struct land_channel {
    bool is_empty;   // it holds no ground, whatever it says
    uint32_t ground; // else its number in the material's set
} land_channel;

// A landscape's file, read and checked.
typedef struct landscape {
    const char *path;
    char *name; // the file's, without its ending
    uint32_t squares, patch_squares; // a side of each terrain, and of its patches
    float grid_step, lowest, highest;
    bool has_holes;
    char *heights_path;     // beside the landscape's file, NULL until read
    cog_json_string folder; // as it stands in the file, empty for the game's root
    passed_key *passed;
    size_t passed_count, passed_capacity;
    char **splat_paths; // beside the landscape's file
    size_t splat_count, splat_capacity;
    land_channel *channels; // 4 for each splat map at most, and those past the last hold none
    size_t channel_count, channel_capacity;
    bool has_grounds;   // the file says which ground each channel is
    char *picture_path; // beside the landscape's file, NULL for none
} landscape;

// ---- the landscape's file

static bool has_ending(const char *path, const char *ending) {
    const size_t size = strlen(path), ending_size = strlen(ending);
    return size >= ending_size && strcmp(path + size - ending_size, ending) == 0;
}

// The name of the landscape whose file is at path, from allocate. Fails where cog could not read ids made from it.
static char *read_name(const char *path) {
    static const char ending[] = ".landscape.json";
    char *name = join("", base_name(path));
    if (!has_ending(name, ending)) fail("%s: a landscape's file is named <name>%s", path, ending);
    name[strlen(name) - strlen(ending)] = '\0'; // one with nothing left is refused below, as empty
    const char *problem = cog_pack_path_problem(name, strlen(name));
    // What JSON writes with an escape, which no name of a file needs.
    for (const char *at = name; *at && !problem; at++)
        if (*at == '"' || *at == '\\' || (unsigned char)*at < ' ') problem = "holds a quote, a backslash or a control";
    if (problem) fail("%s: cog refuses a file's name that %s", path, problem);
    return name;
}

static void read_squares(cog_json *in, landscape *land) {
    const uint64_t squares = cog_json_read_uint64(in);
    if (squares < least_squares || squares > most_squares || (squares & (squares - 1)))
        cog_json_fail(in, "squares is %" PRIu64 ", not a power of two from %" PRIu64 " to %" PRIu64, squares,
                      least_squares, most_squares);
    land->squares = (uint32_t)squares;
}

static void read_patch_squares(cog_json *in, landscape *land) {
    const uint64_t squares = cog_json_read_uint64(in);
    if (squares != 16 && squares != 32 && squares != 64)
        cog_json_fail(in, "patch_squares is %" PRIu64 ", not 16, 32 or 64", squares);
    land->patch_squares = (uint32_t)squares;
}

static void read_grid_step(cog_json *in, landscape *land) {
    land->grid_step = cog_json_read_float(in);
    if (!(land->grid_step > 0)) cog_json_fail(in, "grid_step is %g, not above 0", (double)land->grid_step);
}

static void read_lowest(cog_json *in, landscape *land) {
    land->lowest = cog_json_read_float(in);
}

static void read_highest(cog_json *in, landscape *land) {
    land->highest = cog_json_read_float(in);
}

// Reads the string due, its escapes read, from allocate.
static char *read_text(cog_json *in, cog_json_string *string) {
    *string = cog_json_read_string(in);
    char *text = allocate(string->size + 1);
    cog_json_copy_string(in, *string, text, string->size + 1);
    return text;
}

// Reads the name due, of a file beside the landscape's, as a path, from allocate.
static char *read_path(cog_json *in, const landscape *land) {
    cog_json_string string;
    char *name = read_text(in, &string), *folder = join("", land->path);
    folder[base_name(folder) - folder] = '\0';
    char *path = join(folder, name);
    free(folder);
    free(name);
    return path;
}

static void read_heights(cog_json *in, landscape *land) {
    free(land->heights_path); // of a key given twice
    land->heights_path = read_path(in, land);
}

static void read_holes(cog_json *in, landscape *land) {
    land->has_holes = cog_json_read_bool(in);
}

static void read_folder(cog_json *in, landscape *land) {
    char *folder = read_text(in, &land->folder);
    const char *problem = folder[0] ? cog_pack_path_problem(folder, strlen(folder)) : nullptr;
    if (problem) cog_json_fail(in, "folder is \"%s\", and cog refuses a path that %s", folder, problem);
    free(folder);
}

static void read_splat_maps(cog_json *in, landscape *land) {
    land->splat_count = 0; // of a key given twice
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        land->splat_paths = grow(land->splat_paths, &land->splat_capacity, land->splat_count, sizeof(char *));
        land->splat_paths[land->splat_count++] = read_path(in, land);
    }
}

static void add_channel(landscape *land, land_channel channel) {
    land->channels = grow(land->channels, &land->channel_capacity, land->channel_count, sizeof *land->channels);
    land->channels[land->channel_count++] = channel;
}

static void read_grounds(cog_json *in, landscape *land) {
    land->channel_count = 0; // of a key given twice
    land->has_grounds = true;
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        if (cog_json_get_type(in) == COG_JSON_NULL) {
            cog_json_read_null(in);
            add_channel(land, (land_channel){.is_empty = true});
            continue;
        }
        const uint64_t number = cog_json_read_uint64(in);
        if (number > UINT32_MAX) cog_json_fail(in, "a ground's number is %" PRIu64 ", past every set", number);
        add_channel(land, (land_channel){.ground = (uint32_t)number});
    }
}

static void read_color_picture(cog_json *in, landscape *land) {
    free(land->picture_path); // of a key given twice
    land->picture_path = read_path(in, land);
}

// The keys it reads. Every other goes into each terrain's file.
static const struct {
    const char *name;
    void (*read)(cog_json *in, landscape *land); // its value, due
    bool is_required, is_passed; // is_passed: it goes into each terrain's file too
} keys[] = {
    {"squares", read_squares, true, false},
    {"patch_squares", read_patch_squares, false, true},
    {"grid_step", read_grid_step, true, true},
    {"lowest", read_lowest, true, true},
    {"highest", read_highest, true, true},
    {"heights", read_heights, true, false},
    {"holes", read_holes, false, false},
    {"folder", read_folder, false, false},
    {"splat_maps", read_splat_maps, false, false},
    {"grounds", read_grounds, false, false},
    {"color_picture", read_color_picture, false, false},
};
constexpr size_t key_count = sizeof keys / sizeof *keys;

// The place in keys of name, key_count for one that is not there.
static size_t find_key(cog_json_string name) {
    size_t place = 0;
    while (place < key_count && !cog_json_is_equal(name, keys[place].name)) place++;
    return place;
}

// The place of the first channel that holds a ground, the count of them for none.
static size_t find_first_ground(const landscape *land) {
    size_t place = 0;
    while (place < land->channel_count && land->channels[place].is_empty) place++;
    return place;
}

// Checks grounds against splat_maps, once both are read. Left out, they are 0, 1, 2 and so on, one for each channel.
static void check_grounds(cog_json *in, landscape *land) {
    const size_t most = land->splat_count * splat_channels;
    for (size_t i = 0; i < most && !land->has_grounds; i++) add_channel(land, (land_channel){.ground = (uint32_t)i});
    if (land->channel_count && !most) cog_json_fail(in, "it has grounds and no splat_maps");
    else if (land->channel_count > most)
        cog_json_fail(in, "it has %zu grounds, more than 4 for each splat map", land->channel_count);
    else if (most && find_first_ground(land) == land->channel_count) cog_json_fail(in, "its grounds name none");
}

// Reads the landscape's file at path, which stays in memory; fails naming it and the line where it is wrong.
static landscape read_landscape(const char *path) {
    landscape land = {.path = path, .name = read_name(path), .folder = {"", 0}};
    size_t size;
    const uint8_t *bytes = read_whole(path, &size);
    cog_json in = cog_json_open((cog_bytes){bytes, size});
    cog_json_string name;
    bool is_given[key_count] = {};
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        const size_t place = find_key(name);
        cog_json_get_type(&in); // moves to the value, past the spaces before it
        const char *value = in.at;
        if (place < key_count) {
            is_given[place] = true;
            keys[place].read(&in, &land);
            if (!keys[place].is_passed) continue;
        } else {
            cog_json_skip(&in);
        }
        land.passed = grow(land.passed, &land.passed_capacity, land.passed_count, sizeof *land.passed);
        land.passed[land.passed_count++] = (passed_key){name, {value, (size_t)(in.at - value)}};
    }
    for (size_t i = 0; i < key_count; i++)
        if (keys[i].is_required && !is_given[i]) cog_json_fail(&in, "it has no \"%s\"", keys[i].name);
    if (land.highest <= land.lowest)
        cog_json_fail(&in, "highest is %g, not above lowest, %g", (double)land.highest, (double)land.lowest);
    if (land.squares < land.patch_squares)
        cog_json_fail(&in, "squares is %" PRIu32 ", fewer than one patch's %" PRIu32, land.squares, land.patch_squares);
    check_grounds(&in, &land);
    if (!cog_json_close(&in)) fail("%s: %s", path, in.problem);
    return land;
}

// ---- the whole land's heights

// The whole land's heights, taken row by row: from a raw file as they are asked for, from a PNG unpacked at once.
typedef struct land_heights {
    const char *path;
    uint32_t width, depth; // how many heights along x and along z
    FILE *raw;
    uint16_t *picture; // NULL for a raw file's
    size_t taken_rows;
} land_heights;

static land_heights open_heights(const char *path) {
    land_heights heights = {.path = path};
    if (!has_ending(path, ".r16")) {
        heights.picture = png_read_grey_16(path, &heights.width, &heights.depth);
        return heights;
    }
    heights.raw = system_open(path, "rb");
    uint64_t size;
    if (!heights.raw || !system_size(heights.raw, &size)) fail("%s: cannot read it: %s", path, system_error());
    uint32_t side = 0;
    while ((uint64_t)side * side * sizeof(uint16_t) < size) side++;
    if (!size || (uint64_t)side * side * sizeof(uint16_t) != size)
        fail("%s: its %" PRIu64 " bytes are no square of 16-bit heights; a raw file tells no shape, so a land that is "
             "not square is read from a 16-bit grey PNG", path, size);
    heights.width = heights.depth = side;
    return heights;
}

// Copies the next row of the land into row, as it is, every system cogtool runs on being little-endian as .r16 is.
static void take_row(land_heights *heights, uint16_t *row) {
    const size_t width = heights->width;
    if (heights->picture) memcpy(row, heights->picture + heights->taken_rows * width, width * sizeof *row);
    else if (fread(row, sizeof *row, width, heights->raw) != width)
        fail("%s: cannot read it: %s", heights->path,
             ferror(heights->raw) ? system_error() : "it changed while it was read");
    heights->taken_rows++;
}

// ---- sizes

typedef char size_text[32];

// Writes into text the nearest numbers of points a side, below and above points or points itself, that are one more
// than a multiple of step.
static void describe_nearest(size_text text, uint32_t points, uint32_t step) {
    const uint32_t below = (points - 1) / step * step + 1;
    if (below == 1) snprintf(text, sizeof(size_text), "%" PRIu32, step + 1);
    else if (below == points) snprintf(text, sizeof(size_text), "%" PRIu32, points);
    else snprintf(text, sizeof(size_text), "%" PRIu32 " or %" PRIu32, below, below + step);
}

static void warn_of_missing(const char *path, uint32_t width, uint32_t depth) {
    warn("%s: %" PRIu32 " x %" PRIu32 " points, a row and a column short of whole terrains, so the last ones are "
         "written twice, a flat strip at the far edges", path, width, depth);
}

// Fails where width by depth points, read from path, are not one more a side than a multiple of across and of down, as
// those of terrains that share their edges are: exactly one row and one column may be missing, whose last are then
// written twice, which it says. Whether they are missing.
static bool check_size(const char *path, uint32_t width, uint32_t depth, uint32_t across, uint32_t down) {
    if (width > 1 && depth > 1 && (width - 1) % across == 0 && (depth - 1) % down == 0) return false;
    if (width % across == 0 && depth % down == 0) {
        warn_of_missing(path, width, depth);
        return true;
    }
    size_text wide, deep;
    describe_nearest(wide, width, across);
    describe_nearest(deep, depth, down);
    fail("%s: %" PRIu32 " x %" PRIu32 " points do not cut into whole terrains, which share their edges; the nearest "
         "that do are %s wide and %s deep", path, width, depth, wide, deep);
}

// ---- the whole land's paint

// The name of a terrain's file, by its place from the land's corner counted in terrains, from allocate.
static char *make_terrain_name(const landscape *land, uint32_t x, uint32_t z, const char *ending) {
    const size_t size = strlen(land->name) + strlen(ending) + sizeof "_x4294967295_z4294967295";
    char *name = allocate(size);
    snprintf(name, size, "%s_x%" PRIu32 "_z%" PRIu32 "%s", land->name, x, z, ending);
    return name;
}

// A ground of a terrain's and its weight at each splat point, row by row, from allocate.
typedef struct painted_ground {
    uint32_t number;
    uint8_t *weights;
    double covered; // how many points it covers, a part of one where it shares it
} painted_ground;

// A terrain's grounds, in the order of the land's channels.
typedef struct terrain_paint {
    painted_ground *grounds;
    size_t count, capacity;
} terrain_paint;

// What is laid over the land, for columns by rows terrains.
typedef struct land_paint {
    uint32_t columns, rows;
    uint32_t splat_squares; // a side of a terrain, between its splat points
    terrain_paint *terrains;
    picture colors;                     // samples NULL for none
    uint32_t color_columns, color_rows; // of a terrain's part of it, but for the last ones, which the next one has too
} land_paint;

// The squares between the splat points of a side of each terrain, from the splat map's size: a power of two up to the
// terrain's own squares, as cog takes. Fails for another size, naming the nearest that fit.
static uint32_t find_splat_squares(const landscape *land, const char *path, const picture *map, uint32_t columns,
                                   uint32_t rows) {
    uint32_t below = 1; // the most squares whose points the map has
    for (uint32_t squares = 1; squares <= land->squares; squares *= 2) {
        const uint32_t across = columns * squares, down = rows * squares;
        if (map->width == across + 1 && map->depth == down + 1) return squares;
        if (map->width == across && map->depth == down) {
            warn_of_missing(path, map->width, map->depth);
            return squares;
        }
        if (map->width > across && map->depth > down) below = squares;
    }
    char above[64] = "";
    if (below < land->squares)
        snprintf(above, sizeof above, " or %" PRIu32 " x %" PRIu32, columns * below * 2 + 1, rows * below * 2 + 1);
    fail("%s: %" PRIu32 " x %" PRIu32 " points: each terrain takes one more a side than a power of two up to its %"
         PRIu32 " squares, sharing its edges, so the nearest that fit are %" PRIu32 " x %" PRIu32 "%s",
         path, map->width, map->depth, land->squares, columns * below + 1, rows * below + 1, above);
}

// The sample that map, short of its last row and column where they are missing, has first at x and z.
static const uint8_t *get_pixel(const picture *map, uint32_t x, uint32_t z) {
    const uint32_t column = x < map->width ? x : map->width - 1, row = z < map->depth ? z : map->depth - 1;
    return map->samples + ((size_t)row * map->width + column) * map->channels;
}

// Copies what a channel of map holds for the terrain at x and z, 0 for the fourth of an RGB one, from allocate: NULL
// where that is nothing but 0 and it is not needed.
static uint8_t *copy_weights(const picture *map, uint32_t channel, uint32_t x, uint32_t z, uint32_t squares,
                             bool is_needed) {
    const size_t side = squares + 1;
    uint8_t *weights = allocate(side * side), *to = weights, any = 0;
    for (uint32_t i = 0; i <= squares; i++)
        for (uint32_t j = 0; j <= squares; j++, any |= *to++)
            *to = channel < map->channels ? get_pixel(map, x * squares + j, z * squares + i)[channel] : 0;
    if (any || is_needed) return weights;
    free(weights);
    return nullptr;
}

// Adds to each terrain what the splat map at place says of it. The land's first ground, whose channel is the first that
// is taken, is added to every one, so it is each one's first until choose_grounds.
static void take_splat_map(const landscape *land, land_paint *paint, const picture *map, size_t place) {
    const size_t first_ground = find_first_ground(land);
    for (uint32_t i = 0; i < paint->columns * paint->rows; i++) {
        terrain_paint *terrain = &paint->terrains[i];
        for (uint32_t channel = 0; channel < splat_channels; channel++) {
            const size_t at = place * splat_channels + channel;
            if (at >= land->channel_count || land->channels[at].is_empty) continue;
            uint8_t *weights = copy_weights(map, channel, i % paint->columns, i / paint->columns, paint->splat_squares,
                                            at == first_ground);
            if (!weights) continue;
            terrain->grounds = grow(terrain->grounds, &terrain->capacity, terrain->count, sizeof *terrain->grounds);
            terrain->grounds[terrain->count++] = (painted_ground){land->channels[at].ground, weights, 0};
        }
    }
}

// Works out how many of the points each ground covers. One with no weight at all is the first's, as cog has it.
static void measure_grounds(terrain_paint *terrain, size_t points) {
    for (size_t point = 0; point < points; point++) {
        uint32_t sum = 0;
        for (size_t i = 0; i < terrain->count; i++) sum += terrain->grounds[i].weights[point];
        if (!sum) terrain->grounds[0].covered++;
        for (size_t i = 0; i < terrain->count && sum; i++)
            terrain->grounds[i].covered += (double)terrain->grounds[i].weights[point] / sum;
    }
}

static void remove_ground(terrain_paint *terrain, size_t place) {
    free(terrain->grounds[place].weights);
    terrain->count--;
    memmove(&terrain->grounds[place], &terrain->grounds[place + 1],
            (terrain->count - place) * sizeof *terrain->grounds);
}

// Leaves a terrain, named name, the grounds it uses, those with the most paint where they are more than it may have,
// and says which others it had.
static void choose_grounds(terrain_paint *terrain, const char *name, size_t points) {
    measure_grounds(terrain, points);
    // The land's first ground, kept until now for points with no weight.
    if (terrain->grounds[0].covered == 0) remove_ground(terrain, 0);
    if (terrain->count <= most_grounds) return;
    const size_t used = terrain->count, size = (used - most_grounds) * sizeof ", 4294967295 on 100.00 %";
    char *left_out = allocate(size);
    size_t length = 0;
    while (terrain->count > most_grounds) {
        size_t least = 0;
        for (size_t i = 1; i < terrain->count; i++)
            if (terrain->grounds[i].covered <= terrain->grounds[least].covered) least = i;
        length += (size_t)snprintf(left_out + length, size - length, "%s%" PRIu32 " on %.2f %%", length ? ", " : "",
                                   terrain->grounds[least].number,
                                   100 * terrain->grounds[least].covered / (double)points);
        remove_ground(terrain, least);
    }
    warn("%s: it uses %zu grounds and a terrain has %" PRIu32 " at most, so those with the least paint are left out, "
         "%s of it: a seam may show there", name, used, most_grounds, left_out);
    free(left_out);
}

// Reads the land's splat maps, one at a time, keeping of each what the terrains use, and its colour picture.
static land_paint read_paint(const landscape *land, uint32_t columns, uint32_t rows) {
    land_paint paint = {.columns = columns, .rows = rows};
    const size_t terrain_count = (size_t)columns * rows;
    paint.terrains = allocate(terrain_count * sizeof *paint.terrains);
    for (size_t i = 0; i < terrain_count; i++) paint.terrains[i] = (terrain_paint){};
    uint32_t width = 0, depth = 0; // of the first
    for (size_t i = 0; i < land->splat_count; i++) {
        const char *path = land->splat_paths[i];
        const picture map = png_read_weights(path);
        if (!i) {
            paint.splat_squares = find_splat_squares(land, path, &map, columns, rows);
            width = map.width, depth = map.depth;
        } else if (map.width != width || map.depth != depth) {
            fail("%s: %" PRIu32 " x %" PRIu32 " points, and %s has %" PRIu32 " x %" PRIu32
                 ": splat maps are of one size",
                 path, map.width, map.depth, land->splat_paths[0], width, depth);
        }
        take_splat_map(land, &paint, &map, i);
        free(map.samples);
    }
    const size_t splat_side = paint.splat_squares + 1;
    for (uint32_t i = 0; i < terrain_count && land->splat_count; i++) {
        char *name = make_terrain_name(land, i % columns, i / columns, "");
        choose_grounds(&paint.terrains[i], name, splat_side * splat_side);
        free(name);
    }
    if (!land->picture_path) return paint;
    paint.colors = png_read_colors(land->picture_path);
    const uint32_t shared = !check_size(land->picture_path, paint.colors.width, paint.colors.depth, columns, rows);
    paint.color_columns = (paint.colors.width - shared) / columns;
    paint.color_rows = (paint.colors.depth - shared) / rows;
    return paint;
}

// ---- what it writes

static FILE *open_output(const char *path) {
    FILE *out = system_open(path, "wb");
    if (!out) fail("%s: cannot write it: %s", path, system_error());
    return out;
}

static void close_output(FILE *out, const char *path) {
    const bool is_written = !ferror(out);
    if (fclose(out) != 0 || !is_written) fail("%s: cannot write it: %s", path, system_error());
}

// Writes the heights of a terrain at corner, in rows stride apart, to path: whether it has a hole.
static bool write_heights(const landscape *land, const char *path, const uint16_t *corner, size_t stride) {
    FILE *out = open_output(path);
    bool has_hole = false;
    for (uint32_t z = 0; z <= land->squares; z++) {
        const uint16_t *row = corner + z * stride;
        for (uint32_t x = 0; x <= land->squares && land->has_holes && !has_hole; x++) has_hole = row[x] == hole;
        put_bytes(out, path, row, (land->squares + 1) * sizeof *row);
    }
    close_output(out, path);
    return has_hole;
}

// Writes pixels as a PNG into folder, named for the terrain at x and z and ending, that name into out in quotes, and
// frees them.
static void write_picture(const landscape *land, const char *folder, uint32_t x, uint32_t z, const char *ending,
                          picture pixels, FILE *out) {
    char *name = make_terrain_name(land, x, z, ending), *path = join(folder, name);
    size_t size;
    uint8_t *png = png_encode_picture(pixels, &size);
    if (!png) fail("%s: too large for a PNG", path);
    write_whole(path, png, size);
    fprintf(out, "\"%s\"", name);
    free(png);
    free(pixels.samples);
    free(path);
    free(name);
}

// Writes the splat maps of the terrain at x and z, 4 grounds in each, into folder, and into out, its file, the keys
// that name them. Its weights are freed.
static void write_splat_maps(const landscape *land, const char *folder, uint32_t x, uint32_t z, const land_paint *paint,
                             FILE *out) {
    terrain_paint *terrain = &paint->terrains[z * paint->columns + x];
    const uint32_t side = paint->splat_squares + 1;
    const size_t points = (size_t)side * side;
    fputs(",\n  \"splat_maps\": [", out);
    for (size_t first = 0; first < terrain->count; first += splat_channels) {
        uint8_t *samples = allocate(points * splat_channels);
        memset(samples, 0, points * splat_channels);
        for (size_t i = first; i < terrain->count && i < first + splat_channels; i++) {
            uint8_t *weights = terrain->grounds[i].weights, *to = samples + (i - first);
            for (size_t point = 0; point < points; point++) to[point * splat_channels] = weights[point];
            free(weights);
        }
        if (first) fputs(", ", out);
        write_picture(land, folder, x, z, first ? "_splat_1.png" : "_splat_0.png",
                      (picture){side, side, splat_channels, samples}, out);
    }
    fputs("],\n  \"grounds\": [", out);
    for (size_t i = 0; i < terrain->count; i++) fprintf(out, "%s%" PRIu32, i ? ", " : "", terrain->grounds[i].number);
    fputs("]", out);
    free(terrain->grounds);
}

// Writes the part of the colour picture that the terrain at x and z has into folder, and the key that names it into
// out.
static void write_colors(const landscape *land, const char *folder, uint32_t x, uint32_t z, const land_paint *paint,
                         FILE *out) {
    const picture *whole = &paint->colors;
    picture part = {paint->color_columns + 1, paint->color_rows + 1, whole->channels, nullptr};
    uint8_t *to = part.samples = allocate((size_t)part.width * part.depth * part.channels);
    for (uint32_t row = 0; row < part.depth; row++)
        for (uint32_t column = 0; column < part.width; column++, to += part.channels)
            memcpy(to, get_pixel(whole, x * paint->color_columns + column, z * paint->color_rows + row), part.channels);
    fputs(",\n  \"color_picture\": ", out);
    write_picture(land, folder, x, z, "_color.png", part, out);
}

// Writes the files of the terrain at x and z, its heights at corner, in rows stride apart, into folder.
static void write_terrain(const landscape *land, const char *folder, const land_paint *paint, uint32_t x, uint32_t z,
                          const uint16_t *corner, size_t stride) {
    char *heights_name = make_terrain_name(land, x, z, ".r16"), *heights_path = join(folder, heights_name);
    const bool has_hole = write_heights(land, heights_path, corner, stride);
    char *name = make_terrain_name(land, x, z, ".terrain.json"), *path = join(folder, name);
    FILE *out = open_output(path);
    fputs("{\n", out);
    for (size_t i = 0; i < land->passed_count; i++) {
        const passed_key *key = &land->passed[i];
        fprintf(out, "  \"%.*s\": ", (int)key->name.size, key->name.ptr);
        put_bytes(out, path, key->value.ptr, key->value.size);
        fputs(",\n", out);
    }
    fprintf(out, "  \"heights\": \"%s\"%s", heights_name, has_hole ? ",\n  \"holes\": true" : "");
    if (land->splat_count) write_splat_maps(land, folder, x, z, paint, out);
    if (land->picture_path) write_colors(land, folder, x, z, paint, out);
    fputs("\n}\n", out);
    close_output(out, path);
    free(path);
    free(name);
    free(heights_path);
    free(heights_name);
}

// Writes the prefab of columns by rows terrains into folder: a root, and an entity for each terrain at its place.
static void write_prefab(const landscape *land, const char *folder, uint32_t columns, uint32_t rows) {
    // The folder as the game names it, its escapes as written.
    char *id_start = allocate(land->folder.size + 2), *stem = join(folder, land->name);
    snprintf(id_start, land->folder.size + 2, "%.*s%s", (int)land->folder.size, land->folder.ptr,
             land->folder.size ? "/" : "");
    char *path = allocate(strlen(stem) + sizeof ".prefab.json");
    strcat(strcpy(path, stem), ".prefab.json");
    FILE *out = open_output(path);
    fprintf(out, "[\n  {\"entity\": 1, \"name\": \"%s\", \"cog_node\": {}, \"cog_transform\": {}}", land->name);
    uint64_t entity = 2;
    for (uint32_t z = 0; z < rows; z++) {
        for (uint32_t x = 0; x < columns; x++) {
            char *terrain = make_terrain_name(land, x, z, "");
            // As cog works out a place in its floats; 9 digits read back as the same one.
            const float place_x = (float)(x * land->squares) * land->grid_step;
            const float place_z = (float)(z * land->squares) * land->grid_step;
            fprintf(out, ",\n  {\"entity\": %" PRIu64 ", \"name\": \"%s\", \"cog_node\": {\"parent\": 1},\n"
                         "   \"cog_transform\": {\"position\": [%.9g, 0, %.9g]},\n"
                         "   \"cog_terrain\": {\"id\": \"%s%s.terrain.json\"}}",
                    entity++, terrain, (double)place_x, (double)place_z, id_start, terrain);
            free(terrain);
        }
    }
    fputs("\n]\n", out);
    close_output(out, path);
    free(path);
    free(stem);
    free(id_start);
}

// Fills row, stride heights, with the land's next one. A missing column is the one before it again, and a missing row
// the one before it, which stands right before row.
static void fill_row(land_heights *heights, uint16_t *row, size_t stride) {
    if (heights->taken_rows == heights->depth) {
        memcpy(row, row - stride, stride * sizeof *row);
        return;
    }
    take_row(heights, row);
    if (heights->width < stride) row[stride - 1] = row[stride - 2];
}

// Cuts the land into the terrains of paint. It holds the heights of one row of them at a time, whose last row of
// heights is the next one's first.
static void write_terrains(const landscape *land, const char *folder, land_heights *heights, const land_paint *paint) {
    const size_t squares = land->squares, stride = paint->columns * squares + 1;
    uint16_t *band = allocate((squares + 1) * stride * sizeof *band);
    fill_row(heights, band, stride);
    for (uint32_t z = 0; z < paint->rows; z++) {
        for (size_t i = 1; i <= squares; i++) fill_row(heights, band + i * stride, stride);
        for (uint32_t x = 0; x < paint->columns; x++)
            write_terrain(land, folder, paint, x, z, band + x * squares, stride);
        memcpy(band, band + squares * stride, stride * sizeof *band);
    }
    free(band);
}

int cut_landscape_command(const char *path, const char *folder) {
    const landscape land = read_landscape(path);
    land_heights heights = open_heights(land.heights_path);
    check_size(land.heights_path, heights.width, heights.depth, land.squares, land.squares);
    const uint32_t columns = heights.width / land.squares, rows = heights.depth / land.squares;
    const land_paint paint = read_paint(&land, columns, rows);
    make_folders(folder);
    write_terrains(&land, folder, &heights, &paint);
    write_prefab(&land, folder, columns, rows);
    return 0;
}
