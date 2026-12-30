// The loader of terrains' files, "*.terrain.json" (architecture.md, Terrain, A terrain): the file's keys, read by the
// loader itself, then its heights and its splat maps, read, unpacked, copied and measured by background jobs of its
// own.
//
// The jobs are no core_api->resource_run's pieces: one of those is dropped with no call where the id is unloaded, and
// heights of 32 MB, half copied, would have nobody to free them. An item of a job is always called, so the last frees
// what is of no use any more.

#include "core/api.h"
#include "gfx/api.h"
#include "platform/api.h"
#include "scene/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// A file being loaded, freed as its load ends.
typedef struct terrain_file {
    float grid_step, lowest, highest; // NAN until read
    uint32_t patch_squares;
    bool has_holes;
    char *heights_path;
    uint32_t splat_map_count;
    char *splat_paths[TERRAIN_MAX_SPLAT_MAPS]; // NULL past the last
    char *material_id;      // NULL for terrain's own
    char *picture_id;       // NULL for none
    terrain_ground_list grounds; // of count 0 until read
    terrain_load load;
    cog_file heights, splats[TERRAIN_MAX_SPLAT_MAPS];
    cog_decoded_image weights[TERRAIN_MAX_SPLAT_MAPS]; // what splats hold
    terrain_resource *terrain; // what the heights are copied into
    uint32_t undone_items;     // of the job copying them, then of the one measuring them; atomically
} terrain_file;

static void free_file(terrain_file *file) {
    core_api->free(file->heights_path);
    for (uint32_t i = 0; i < TERRAIN_MAX_SPLAT_MAPS; i++) core_api->free(file->splat_paths[i]);
    core_api->free(file->material_id);
    core_api->free(file->picture_id);
    core_api->free(file);
}

// ---- its keys

static void read_grid_step(cog_json *in, const char *, terrain_file *file) {
    file->grid_step = cog_json_read_float(in);
    if (!(file->grid_step > 0)) cog_json_fail(in, "grid_step is %g, not above 0", (double)file->grid_step);
}

// Checked at the second of the two.
static void check_range(cog_json *in, const terrain_file *file) {
    if (file->highest <= file->lowest)
        cog_json_fail(in, "highest is %g, not above lowest, %g", (double)file->highest, (double)file->lowest);
}

static void read_lowest(cog_json *in, const char *, terrain_file *file) {
    file->lowest = cog_json_read_float(in);
    check_range(in, file);
}

static void read_highest(cog_json *in, const char *, terrain_file *file) {
    file->highest = cog_json_read_float(in);
    check_range(in, file);
}

static void read_patch_squares(cog_json *in, const char *, terrain_file *file) {
    const uint64_t squares = cog_json_read_uint64(in);
    if (!terrain_is_patch_size(squares)) cog_json_fail(in, "patch_squares is %" PRIu64 ", not 16, 32 or 64", squares);
    file->patch_squares = (uint32_t)squares;
}

// Reads the value of key, a file named from id's folder, as a whole path, core_api->alloc's.
static char *read_path(cog_json *in, const char *key, const char *id) {
    const cog_json_string name = cog_json_read_string(in);
    const char *slash = strrchr(id, '/');
    const size_t folder_size = slash ? (size_t)(slash - id) + 1 : 0;
    char *path = core_api->alloc(folder_size + name.size + 1), *file_name = path + folder_size;
    memcpy(path, id, folder_size);
    cog_json_copy_string(in, name, file_name, name.size + 1);
    const char *problem = fs_api->get_path_problem(file_name);
    if (problem) cog_json_fail(in, "%s is \"%s\", no file of the terrain's folder: %s", key, file_name, problem);
    return path;
}

static bool has_ending(const char *path, const char *ending) {
    const size_t size = strlen(path), ending_size = strlen(ending);
    return size >= ending_size && strcmp(path + size - ending_size, ending) == 0;
}

static void read_heights(cog_json *in, const char *id, terrain_file *file) {
    core_api->free(file->heights_path); // of a key given twice
    file->heights_path = read_path(in, "heights", id);
    if (!has_ending(file->heights_path, ".r16"))
        cog_json_fail(in, "heights is \"%s\", and heights are read from .r16 alone", file->heights_path);
}

static void read_splat_maps(cog_json *in, const char *id, terrain_file *file) {
    for (uint32_t i = 0; i < TERRAIN_MAX_SPLAT_MAPS; i++) { // of a key given twice
        core_api->free(file->splat_paths[i]);
        file->splat_paths[i] = nullptr;
    }
    file->splat_map_count = 0;
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        if (file->splat_map_count == TERRAIN_MAX_SPLAT_MAPS) {
            cog_json_fail(in, "splat_maps has more than 2, of 4 grounds each");
            return;
        }
        file->splat_paths[file->splat_map_count++] = read_path(in, "splat_maps", id);
    }
}

static void read_grounds(cog_json *in, const char *, terrain_file *file) {
    uint32_t numbers[TERRAIN_MAX_GROUNDS], count = 0;
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        const uint64_t number = cog_json_read_uint64(in);
        if (count == TERRAIN_MAX_GROUNDS) {
            cog_json_fail(in, "grounds has more than 8, and a terrain has 8 at most");
            return;
        }
        if (number > UINT32_MAX) cog_json_fail(in, "a ground's number is %" PRIu64 ", past every set", number);
        numbers[count++] = (uint32_t)number;
    }
    if (count) file->grounds = terrain_make_grounds(numbers, count);
    else cog_json_fail(in, "grounds is empty");
}

static void read_material(cog_json *in, const char *, terrain_file *file) {
    const cog_json_string id = cog_json_read_string(in);
    core_api->free(file->material_id); // of a key given twice
    file->material_id = core_api->alloc(id.size + 1);
    cog_json_copy_string(in, id, file->material_id, id.size + 1);
}

static void read_color_picture(cog_json *in, const char *id, terrain_file *file) {
    core_api->free(file->picture_id); // of a key given twice
    file->picture_id = read_path(in, "color_picture", id);
}

static void read_holes(cog_json *in, const char *, terrain_file *file) {
    file->has_holes = cog_json_read_bool(in);
}

static const struct {
    const char *name;
    void (*read)(cog_json *in, const char *id, terrain_file *file); // its value, due
    bool is_required;
} keys[] = {
    {"grid_step", read_grid_step, true},
    {"lowest", read_lowest, true},
    {"highest", read_highest, true},
    {"heights", read_heights, true},
    {"holes", read_holes, false},
    {"patch_squares", read_patch_squares, false},
    {"splat_maps", read_splat_maps, false},
    {"grounds", read_grounds, false},
    {"material", read_material, false},
    {"color_picture", read_color_picture, false},
};
constexpr uint32_t key_count = sizeof keys / sizeof *keys;

// The place in keys of name, key_count for one that is not there.
static uint32_t find_key(cog_json_string name) {
    uint32_t place = 0;
    while (place < key_count && !cog_json_is_equal(name, keys[place].name)) place++;
    return place;
}

// Reads what a terrain's file says. False, failing res's id with the line, where something in it is wrong.
static bool read_keys(terrain_file *file, cog_resource res, const char *id, cog_bytes bytes) {
    cog_json in = cog_json_open(bytes);
    cog_json_string name;
    bool is_given[key_count] = {};
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        const uint32_t place = find_key(name);
        if (place < key_count) {
            is_given[place] = true;
            keys[place].read(&in, id, file);
            continue;
        }
        core_api->log(COG_LOG_WARN, "\"%s\": line %" PRIu32 ": a terrain has no key \"%.*s\"", id,
                      cog_json_get_line(&in), name.size < 64 ? (int)name.size : 64, name.ptr);
        cog_json_skip(&in);
    }
    for (uint32_t i = 0; i < key_count; i++)
        if (keys[i].is_required && !is_given[i]) cog_json_fail(&in, "it has no \"%s\"", keys[i].name);
    const uint32_t ground_count = file->grounds.count, most = file->splat_map_count * TERRAIN_SPLAT_GROUNDS;
    if (ground_count && !most) cog_json_fail(&in, "it has grounds and no splat_maps");
    else if (ground_count > most)
        cog_json_fail(&in, "it has %" PRIu32 " grounds, more than 4 for each splat map", ground_count);
    if (cog_json_close(&in)) return true;
    core_api->resource_fail(res, "%s", in.problem);
    return false;
}

// ---- its heights and its splat maps

// The squares a side of a terrain in patches of patch_squares whose heights are size bytes, 0 for a size that no such
// terrain's are.
static uint32_t find_squares(size_t size, uint32_t patch_squares) {
    for (uint32_t squares = patch_squares; squares <= TERRAIN_MAX_SQUARES; squares *= 2)
        if ((size_t)(squares + 1) * (squares + 1) * sizeof(uint16_t) == size) return squares;
    return 0;
}

// Ends the load with what was made of file, or for why, where it is not NULL.
static void end_file(terrain_file *file, const char *why) {
    fs_api->close(file->heights);
    for (uint32_t i = 0; i < file->splat_map_count; i++) {
        fs_api->close(file->splats[i]);
        cog_decoder_release_image(&file->weights[i]);
    }
    if (why) terrain_fail_load(file->load, why);
    else terrain_end_load(file->load, file->terrain);
    free_file(file);
}

// Has run called for each of item_count items, in the background, the last of which ends with undone_items at 0.
static void run_items(terrain_file *file, cog_job_fn run, uint32_t item_count) {
    file->undone_items = item_count;
    core_api->job_release(core_api->job_run(run, file, item_count, COG_JOB_BACKGROUND));
}

// A job's item: measures a row of patches, once every height is there. The last to end ends the load.
static bool measure_patch_row(void *payload, uint32_t index) {
    terrain_file *file = payload;
    const uint32_t patches = terrain_count_patches(file->terrain, 0);
    if (!terrain_is_load_over(file->load))
        terrain_measure_patches(file->terrain, (terrain_patch_area){0, index, patches, index + 1});
    if (__atomic_sub_fetch(&file->undone_items, 1, __ATOMIC_ACQ_REL)) return true;
    terrain_measure_coarser_patches(file->terrain, (terrain_patch_area){0, 0, patches, patches});
    end_file(file, nullptr);
    return true;
}

constexpr uint32_t rows_at_once = 16; // 128 KB of the widest

// A job's item: copies a group of rows, as they are, every system of cog's being little-endian too. The last to end
// has them measured.
static bool copy_rows(void *payload, uint32_t index) {
    terrain_file *file = payload;
    const size_t side = file->terrain->squares + 1, first = (size_t)index * rows_at_once;
    const size_t row_count = side - first < rows_at_once ? side - first : rows_at_once;
    const size_t row_size = side * sizeof(uint16_t);
    // By bytes, since the file's may begin at an odd address.
    if (!terrain_is_load_over(file->load))
        memcpy(file->terrain->heights + first * side,
               (const uint8_t *)fs_api->get_data(file->heights).ptr + first * row_size, row_count * row_size);
    if (!__atomic_sub_fetch(&file->undone_items, 1, __ATOMIC_ACQ_REL))
        run_items(file, measure_patch_row, terrain_count_patches(file->terrain, 0));
    return true;
}

// How far reading what file names has come.
typedef enum terrain_progress {
    TERRAIN_WAITING, // to be asked again the next round
    TERRAIN_WRONG,
    TERRAIN_READ,
} terrain_progress;

constexpr size_t why_size = 512;

// Whether opened, what of a terrain is at path, is read, or why it is WRONG.
static terrain_progress poll_file(cog_file opened, const char *what, const char *path, char why[why_size]) {
    const cog_file_state state = fs_api->poll(opened);
    if (state == COG_FILE_PENDING) return TERRAIN_WAITING;
    if (state == COG_FILE_READY) return TERRAIN_READ;
    snprintf(why, why_size, "its %s, \"%s\", %s", what, path,
             state == COG_FILE_NOT_FOUND ? "are not found" : "could not be read");
    return TERRAIN_WRONG;
}

// Unpacks the splat map at place in the file of a terrain of squares, which is read.
static terrain_progress unpack_splat_map(terrain_file *file, uint32_t place, uint32_t squares, char why[why_size]) {
    cog_decoded_image *weights = &file->weights[place];
    const char *path = file->splat_paths[place];
    const cog_decoder_answer answer = cog_decoder_read_exact_png(fs_api->get_data(file->splats[place]), weights);
    if (answer == COG_DECODER_WORKING) return TERRAIN_WAITING;
    const cog_size size = weights->size;
    if (answer != COG_DECODER_DONE)
        snprintf(why, why_size, "its splat map, \"%s\": %s", path,
                 answer == COG_DECODER_BROKEN ? weights->why : "it is no PNG");
    else if (size.w != size.h || !terrain_is_splat_size(squares, (uint32_t)size.w))
        snprintf(why, why_size, "its splat map, \"%s\", is %" PRId32 "x%" PRId32 ": that of a terrain of %" PRIu32
                                " squares has 1 point more a side than a power of two from 1 to %" PRIu32,
                 path, size.w, size.h, squares, squares);
    else return TERRAIN_READ;
    return TERRAIN_WRONG;
}

// Reads and unpacks file's splat maps, each once, none waiting for the other.
static terrain_progress read_weights(terrain_file *file, uint32_t squares, char why[why_size]) {
    bool is_waiting = false;
    for (uint32_t i = 0; i < file->splat_map_count; i++) {
        if (file->weights[i].data) continue;
        terrain_progress progress = poll_file(file->splats[i], "splat map's weights", file->splat_paths[i], why);
        if (progress == TERRAIN_READ) progress = unpack_splat_map(file, i, squares, why);
        if (progress == TERRAIN_WRONG) return progress;
        is_waiting |= progress == TERRAIN_WAITING;
    }
    if (is_waiting) return TERRAIN_WAITING;
    const cog_size first = file->weights[0].size, second = file->weights[1].size;
    if (file->splat_map_count < 2 || first.w == second.w) return TERRAIN_READ;
    snprintf(why, why_size, "its splat map, \"%s\", is %" PRId32 "x%" PRId32 ", and the first %" PRId32 "x%" PRId32
                            ": both are of one size",
             file->splat_paths[1], second.w, second.h, first.w, first.h);
    return TERRAIN_WRONG;
}

// Makes file's terrain of what it names, all but its heights, once all of that is read.
static terrain_progress make_terrain(terrain_file *file, char why[why_size]) {
    terrain_progress progress = poll_file(file->heights, "heights", file->heights_path, why);
    if (progress != TERRAIN_READ) return progress;
    const size_t size = fs_api->get_data(file->heights).size;
    const uint32_t squares = find_squares(size, file->patch_squares);
    if (!squares) {
        snprintf(why, why_size, "its heights, \"%s\", are %zu bytes: a terrain in patches of %" PRIu32
                                " has 1 height more a side than a power of two from %" PRIu32 " to %u, of 2 bytes "
                                "each",
                 file->heights_path, size, file->patch_squares, file->patch_squares, TERRAIN_MAX_SQUARES);
        return TERRAIN_WRONG;
    }
    progress = read_weights(file, squares, why);
    if (progress != TERRAIN_READ) return progress;
    file->terrain = terrain_resource_make(squares, file->patch_squares, file->grid_step, file->lowest, file->highest,
                                          file->has_holes);
    if (file->splat_map_count) {
        uint8_t *const splat_maps[] = {file->weights[0].data, file->weights[1].data};
        terrain_take_splat_maps(file->terrain, splat_maps, file->splat_map_count, (uint32_t)file->weights[0].size.w,
                                file->grounds);
        file->weights[0].data = file->weights[1].data = nullptr;
    }
    // Not in the loader, for which the id would wait until these are READY, which with no device they never are.
    if (file->material_id) file->terrain->material = scene_api->material_get(file->material_id);
    if (file->picture_id) file->terrain->color_picture = gfx_api->texture_get(file->picture_id);
    return TERRAIN_READ;
}

// A job's item: once the files are read, has the heights copied; called again the next round until then.
static bool take_files(void *payload, uint32_t) {
    terrain_file *file = payload;
    if (terrain_is_load_over(file->load)) {
        end_file(file, nullptr);
        return true;
    }
    char why[why_size];
    switch (make_terrain(file, why)) {
    case TERRAIN_WAITING: return false;
    case TERRAIN_WRONG: end_file(file, why); return true;
    case TERRAIN_READ: run_items(file, copy_rows, file->terrain->squares / rows_at_once + 1); return true;
    }
    return true;
}

// ---- the loader

static void load_terrain_file(void *, cog_resource res, const char *id, cog_bytes bytes, cog_bytes, bool) {
    terrain_embed(); // for the file's material: a prefab that names the terrain makes no call of terrain_api's
    terrain_file *file = core_api->alloc_zero(sizeof *file);
    file->lowest = file->highest = NAN;
    file->patch_squares = TERRAIN_DEFAULT_PATCH_SQUARES;
    if (read_keys(file, res, id, bytes)) file->load = terrain_begin_load(res);
    if (!file->load.object) {
        free_file(file);
        return;
    }
    file->heights = fs_api->read(file->heights_path);
    for (uint32_t i = 0; i < file->splat_map_count; i++) file->splats[i] = fs_api->read(file->splat_paths[i]);
    core_api->job_release(core_api->job_run(take_files, file, 1, COG_JOB_BACKGROUND));
}

void terrain_register_loader(void) {
    core_api->loader_register("*.terrain.json", COG_LOADER_READ_FILE, load_terrain_file, nullptr);
}
