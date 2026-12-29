// The loader of terrains' files, "*.terrain.json" (architecture.md, Terrain, A terrain): the file's keys, read by the
// loader itself, then its heights, read, copied and measured by background jobs of its own.
//
// The jobs are no core_api->resource_run's pieces: one of those is dropped with no call where the id is unloaded, and
// heights of 32 MB, half copied, would have nobody to free them. An item of a job is always called, so the last frees
// what is of no use any more.

#include "core/api.h"
#include "platform/api.h"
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
    terrain_load load;
    cog_file heights;
    terrain_resource *terrain; // what the heights are copied into
    uint32_t undone_items;     // of the job copying them, then of the one measuring them; atomically
} terrain_file;

static void free_file(terrain_file *file) {
    core_api->free(file->heights_path);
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
    if (cog_json_close(&in)) return true;
    core_api->resource_fail(res, "%s", in.problem);
    return false;
}

// ---- its heights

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

// A job's item: once the heights' file is read, has it copied; called again the next round until then.
static bool take_heights(void *payload, uint32_t) {
    terrain_file *file = payload;
    const cog_file_state state = fs_api->poll(file->heights);
    if (terrain_is_load_over(file->load)) {
        end_file(file, nullptr);
        return true;
    }
    if (state == COG_FILE_PENDING) return false;
    char why[512];
    if (state != COG_FILE_READY) {
        snprintf(why, sizeof why, "its heights, \"%s\", %s", file->heights_path,
                 state == COG_FILE_NOT_FOUND ? "are not found" : "could not be read");
        end_file(file, why);
        return true;
    }
    const size_t size = fs_api->get_data(file->heights).size;
    const uint32_t squares = find_squares(size, file->patch_squares);
    if (!squares) {
        snprintf(why, sizeof why, "its heights, \"%s\", are %zu bytes: a terrain in patches of %" PRIu32
                                  " has 1 height more a side than a power of two from %" PRIu32 " to %u, of 2 bytes "
                                  "each",
                 file->heights_path, size, file->patch_squares, file->patch_squares, TERRAIN_MAX_SQUARES);
        end_file(file, why);
        return true;
    }
    file->terrain = terrain_resource_make(squares, file->patch_squares, file->grid_step, file->lowest, file->highest,
                                          file->has_holes);
    run_items(file, copy_rows, squares / rows_at_once + 1);
    return true;
}

// ---- the loader

static void load_terrain_file(void *, cog_resource res, const char *id, cog_bytes bytes, cog_bytes, bool) {
    terrain_file *file = core_api->alloc_zero(sizeof *file);
    file->lowest = file->highest = NAN;
    file->patch_squares = TERRAIN_DEFAULT_PATCH_SQUARES;
    if (read_keys(file, res, id, bytes)) file->load = terrain_begin_load(res);
    if (!file->load.object) {
        free_file(file);
        return;
    }
    file->heights = fs_api->read(file->heights_path);
    core_api->job_release(core_api->job_run(take_heights, file, 1, COG_JOB_BACKGROUND));
}

void terrain_register_loader(void) {
    core_api->loader_register("*.terrain.json", COG_LOADER_READ_FILE, load_terrain_file, nullptr);
}
