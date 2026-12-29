// cogtool cut-landscape (architecture.md, Terrain: For artists): one large land cut into terrains side by side, a file
// and heights for each, and a prefab that places them all. Its numbers are copied and never worked out again, so the
// row or the column two terrains share is the same in both. All that may be wrong in what it is given is found before
// anything is written.

#include "cogtool.h"
#include "cog/json.h"
#include "platform/builtin/base/pack_path.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

// The fewest and the most squares a side of a terrain (architecture.md, Terrain: Size and heights).
constexpr uint64_t least_squares = 16, most_squares = 4096;

// A height that is a hole, where the landscape says it has holes.
constexpr uint16_t hole = 65535;

// A key that goes into each terrain's file as it stands: both point into the landscape's file.
typedef struct passed_key {
    cog_json_string name; // between its quotes, its escapes as written
    cog_bytes value;
} passed_key;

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

static void read_squares(cog_json *in, const char *, landscape *land) {
    const uint64_t squares = cog_json_read_uint64(in);
    if (squares < least_squares || squares > most_squares || (squares & (squares - 1)))
        cog_json_fail(in, "squares is %" PRIu64 ", not a power of two from %" PRIu64 " to %" PRIu64, squares,
                      least_squares, most_squares);
    land->squares = (uint32_t)squares;
}

static void read_patch_squares(cog_json *in, const char *, landscape *land) {
    const uint64_t squares = cog_json_read_uint64(in);
    if (squares != 16 && squares != 32 && squares != 64)
        cog_json_fail(in, "patch_squares is %" PRIu64 ", not 16, 32 or 64", squares);
    land->patch_squares = (uint32_t)squares;
}

static void read_grid_step(cog_json *in, const char *, landscape *land) {
    land->grid_step = cog_json_read_float(in);
    if (!(land->grid_step > 0)) cog_json_fail(in, "grid_step is %g, not above 0", (double)land->grid_step);
}

static void read_lowest(cog_json *in, const char *, landscape *land) {
    land->lowest = cog_json_read_float(in);
}

static void read_highest(cog_json *in, const char *, landscape *land) {
    land->highest = cog_json_read_float(in);
}

// Reads the string due, its escapes read, from allocate.
static char *read_text(cog_json *in, cog_json_string *string) {
    *string = cog_json_read_string(in);
    char *text = allocate(string->size + 1);
    cog_json_copy_string(in, *string, text, string->size + 1);
    return text;
}

static void read_heights(cog_json *in, const char *, landscape *land) {
    cog_json_string string;
    char *name = read_text(in, &string), *folder = join("", land->path);
    folder[base_name(folder) - folder] = '\0';
    free(land->heights_path); // of a key given twice
    land->heights_path = join(folder, name);
    free(folder);
    free(name);
}

static void read_holes(cog_json *in, const char *, landscape *land) {
    land->has_holes = cog_json_read_bool(in);
}

static void read_folder(cog_json *in, const char *, landscape *land) {
    char *folder = read_text(in, &land->folder);
    const char *problem = folder[0] ? cog_pack_path_problem(folder, strlen(folder)) : nullptr;
    if (problem) cog_json_fail(in, "folder is \"%s\", and cog refuses a path that %s", folder, problem);
    free(folder);
}

// Leaves out what is laid over the whole land and is not cut yet: a terrain that took it as it stands would show all of
// it.
static void leave_out(cog_json *in, const char *key, landscape *land) {
    cog_json_skip(in);
    warn("%s: %s is not cut yet, so the terrains' files are without it", land->path, key);
}

// The keys it reads. Every other goes into each terrain's file.
static const struct {
    const char *name;
    void (*read)(cog_json *in, const char *key, landscape *land); // its value, due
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
    {"splat_maps", leave_out, false, false},
    {"grounds", leave_out, false, false},
    {"color_picture", leave_out, false, false},
};
constexpr size_t key_count = sizeof keys / sizeof *keys;

// The place in keys of name, key_count for one that is not there.
static size_t find_key(cog_json_string name) {
    size_t place = 0;
    while (place < key_count && !cog_json_is_equal(name, keys[place].name)) place++;
    return place;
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
            keys[place].read(&in, keys[place].name, &land);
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

// ---- its size

typedef char size_text[32];

// Writes into text the nearest numbers of points a side that make whole terrains, below and above points, or points.
static void describe_nearest(size_text text, uint32_t points, uint32_t squares) {
    const uint32_t below = (points - 1) / squares * squares + 1;
    if (below == points) snprintf(text, sizeof(size_text), "%" PRIu32, points);
    else if (below == 1) snprintf(text, sizeof(size_text), "%" PRIu32, squares + 1);
    else snprintf(text, sizeof(size_text), "%" PRIu32 " or %" PRIu32, below, below + squares);
}

// Fails where width by depth points, read from path, are no whole number of terrains, each of squares and a point more
// a side: exactly one row and one column may be missing, whose last are then written twice, which it says.
static void check_size(const char *path, uint32_t width, uint32_t depth, uint32_t squares) {
    if (width > 1 && depth > 1 && width % squares == 1 && depth % squares == 1) return;
    if (width % squares == 0 && depth % squares == 0) {
        warn("%s: %" PRIu32 " x %" PRIu32 " points, a row and a column short of whole terrains, so the last ones are "
             "written twice: a flat strip one square wide at the far edges", path, width, depth);
        return;
    }
    size_text wide, deep;
    describe_nearest(wide, width, squares);
    describe_nearest(deep, depth, squares);
    fail("%s: %" PRIu32 " x %" PRIu32 " points are no whole number of terrains of %" PRIu32 " squares, which share "
         "their edges; the nearest that fit are %s wide and %s deep", path, width, depth, squares, wide, deep);
}

// ---- what it writes

// The name of a terrain's file, by its place from the land's corner counted in terrains, from allocate.
static char *make_terrain_name(const landscape *land, uint32_t x, uint32_t z, const char *ending) {
    const size_t size = strlen(land->name) + strlen(ending) + sizeof "_x4294967295_z4294967295";
    char *name = allocate(size);
    snprintf(name, size, "%s_x%" PRIu32 "_z%" PRIu32 "%s", land->name, x, z, ending);
    return name;
}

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

// Writes the files of the terrain at x and z, its heights at corner, in rows stride apart, into folder.
static void write_terrain(const landscape *land, const char *folder, uint32_t x, uint32_t z, const uint16_t *corner,
                          size_t stride) {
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
    fprintf(out, "  \"heights\": \"%s\"%s\n}\n", heights_name, has_hole ? ",\n  \"holes\": true" : "");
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

// Cuts the land's heights into columns by rows terrains. It holds one row of terrains at a time, whose last row of
// heights is the next one's first.
static void write_terrains(const landscape *land, const char *folder, land_heights *heights, uint32_t columns,
                           uint32_t rows) {
    const size_t squares = land->squares, stride = columns * squares + 1;
    uint16_t *band = allocate((squares + 1) * stride * sizeof *band);
    fill_row(heights, band, stride);
    for (uint32_t z = 0; z < rows; z++) {
        for (size_t i = 1; i <= squares; i++) fill_row(heights, band + i * stride, stride);
        for (uint32_t x = 0; x < columns; x++) write_terrain(land, folder, x, z, band + x * squares, stride);
        memcpy(band, band + squares * stride, stride * sizeof *band);
    }
    free(band);
}

int cut_landscape_command(const char *path, const char *folder) {
    const landscape land = read_landscape(path);
    land_heights heights = open_heights(land.heights_path);
    check_size(land.heights_path, heights.width, heights.depth, land.squares);
    const uint32_t columns = heights.width / land.squares, rows = heights.depth / land.squares;
    make_folders(folder);
    write_terrains(&land, folder, &heights, columns, rows);
    write_prefab(&land, folder, columns, rows);
    return 0;
}
