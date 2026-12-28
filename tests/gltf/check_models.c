// Loads every model of a folder, "<model>/<variant>/<file>.gltf" or .glb, as a game loads it, on headless, several at
// once on the workers, and prints for each whether it loaded, how long that took beside the others, and what cog
// warned of; last, those that did not load, one of which fails it (architecture.md, Testing). zig build check-models
// gives it Khronos' sample models, where tests/gltf/fetch_models.sh has fetched them.

#include "cog.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cog_core_api *core_api;
static const cog_platform_api *platform_api;
static const cog_fs_api *fs_api;

static const char *folder;

static char *join_texts(const char *first, const char *second, const char *third) {
    const size_t size = strlen(first) + strlen(second) + strlen(third) + 1;
    char *text = malloc(size);
    if (!text) abort();
    snprintf(text, size, "%s%s%s", first, second, third);
    return text;
}

// ---- the folder's files

typedef struct checked_model {
    const char *id;     // "Duck/glTF/Duck.gltf"
    size_t folder_length; // of "Duck/glTF/", which the paths of what is beside it begin with
    double began, seconds;
    char *lines; // what was logged of it, NULL for nothing
    bool has_failed;
} checked_model;

static checked_model *models;
static uint32_t model_count;

static void add_model(const char *path) {
    const char *extension = strrchr(path, '.');
    if (!extension || (strcmp(extension, ".gltf") != 0 && strcmp(extension, ".glb") != 0)) return;
    models = realloc(models, (model_count + (size_t)1) * sizeof *models);
    if (!models) abort();
    models[model_count++] =
        (checked_model){.id = join_texts(path, "", ""), .folder_length = (size_t)(strrchr(path, '/') + 1 - path)};
}

// Finds the models that many folders below path, "" for the folder itself and else ending in '/'.
static void find_models(const char *path, int depth) {
    char *full_path = join_texts(folder, "/", path);
    DIR *entries = opendir(full_path);
    free(full_path);
    if (!entries) return; // a file, or nothing is fetched
    for (const struct dirent *entry; (entry = readdir(entries));) {
        if (entry->d_name[0] == '.') continue;
        char *inner = join_texts(path, entry->d_name, depth ? "/" : "");
        if (depth) find_models(inner, depth - 1);
        else add_model(inner);
        free(inner);
    }
    closedir(entries);
}

static int compare_models(const void *a, const void *b) {
    return strcmp(((const checked_model *)a)->id, ((const checked_model *)b)->id);
}

// ---- reading them

// A file's bytes, from its read until cog lets go of them.
typedef struct held_read {
    struct held_read *next;
    uint64_t request;
    uint8_t bytes[];
} held_read;

static held_read *held_reads;
static cog_mutex lock; // of the reads, and of what is logged, both of which any thread adds to

// Reads the whole of a file, with the size of it in *size; NULL where that fails.
static held_read *read_whole(FILE *file, size_t *size) {
    if (fseek(file, 0, SEEK_END) != 0) return nullptr;
    const long end = ftell(file);
    rewind(file);
    held_read *read = end < 0 ? nullptr : malloc(sizeof *read + (size_t)end);
    if (!read) return nullptr;
    *size = (size_t)end;
    if (fread(read->bytes, 1, *size, file) == *size) return read;
    free(read);
    return nullptr;
}

static void read_file(void *, cog_fs_request request, const char *path) {
    char *full_path = join_texts(folder, "/", path);
    FILE *file = fopen(full_path, "rb");
    free(full_path);
    if (!file) {
        fs_api->complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
        return;
    }
    size_t size;
    held_read *read = read_whole(file, &size);
    fclose(file);
    if (!read) {
        fs_api->complete_read(request, COG_FS_ERROR, (cog_bytes){});
        return;
    }
    read->request = request.id;
    core_api->mutex_lock(&lock);
    read->next = held_reads;
    held_reads = read;
    core_api->mutex_unlock(&lock);
    fs_api->complete_read(request, COG_FS_OK, (cog_bytes){read->bytes, size});
}

static void release_file(void *, cog_fs_request request) {
    core_api->mutex_lock(&lock);
    held_read **at = &held_reads;
    while (*at && (*at)->request != request.id) at = &(*at)->next;
    held_read *read = *at;
    if (read) *at = read->next;
    core_api->mutex_unlock(&lock);
    free(read);
}

static void stat_file(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void list_files(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

// ---- what is logged

// The model that a line of the log is about, by the folder that its path or an image's beside it names; NULL for none.
static checked_model *find_logged(const char *line) {
    for (uint32_t i = 0; i < model_count; i++)
        for (const char *at = line; (at = strchr(at, models[i].id[0])); at++)
            // At a path's beginning, since "Cube/glTF/" is in "AnimatedCube/glTF/" too.
            if ((at == line || strchr("\" ", at[-1])) && strncmp(at, models[i].id, models[i].folder_length) == 0)
                return &models[i];
    return nullptr;
}

// Keeps a warning or an error for its model's outcome. An error fails the model, though it may have loaded, as one does
// without an image that is not there.
static void keep_log(void *, cog_log_level level, const char *text) {
    if (level < COG_LOG_WARN) return;
    const bool is_error = level >= COG_LOG_ERROR;
    core_api->mutex_lock(&lock);
    checked_model *model = find_logged(text);
    if (model) {
        char *lines = join_texts(model->lines ? model->lines : "", is_error ? "    error: " : "    warning: ", text);
        free(model->lines);
        model->lines = join_texts(lines, "\n", "");
        free(lines);
        model->has_failed |= is_error;
    } else printf("%s\n", text);
    core_api->mutex_unlock(&lock);
}

// ---- loading them

static uint32_t next_model; // the first not begun
static uint32_t loading_models[8]; // those begun, few enough at once for any machine's memory: about 1 GB for Khronos'
static uint32_t loading_count;

static void end_model(checked_model *model, cog_resource_state state) {
    model->seconds = core_api->get_time() - model->began;
    core_api->resources_unload(&model->id, 1);
    core_api->mutex_lock(&lock);
    model->has_failed |= state != COG_RESOURCE_READY;
    printf("%s %6.3f s  %s\n%s", model->has_failed ? "FAILED" : "loaded", model->seconds, model->id,
           model->lines ? model->lines : "");
    fflush(stdout);
    core_api->mutex_unlock(&lock);
}

static void load_models(void *) {
    for (uint32_t i = 0; i < loading_count;) {
        checked_model *model = &models[loading_models[i]];
        const cog_resource_state state = core_api->get_resource_state(model->id);
        if (state == COG_RESOURCE_PENDING) {
            i++;
            continue;
        }
        end_model(model, state);
        loading_models[i] = loading_models[--loading_count];
    }
    while (loading_count < sizeof loading_models / sizeof *loading_models && next_model < model_count) {
        checked_model *model = &models[next_model];
        model->began = core_api->get_time();
        core_api->resources_load(&model->id, 1);
        loading_models[loading_count++] = next_model++;
    }
    if (!loading_count) platform_api->quit();
}

static int report_failures(void) {
    uint32_t failed_count = 0;
    for (uint32_t i = 0; i < model_count; i++) failed_count += models[i].has_failed;
    printf("%u files, %u of which failed\n", model_count, failed_count);
    for (uint32_t i = 0; i < model_count; i++)
        if (models[i].has_failed) printf("  %s\n", models[i].id);
    return failed_count ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    folder = argv[1];
    find_models("", 2);
    if (!model_count) {
        printf("nothing is fetched, so nothing is loaded: "
               "tests/gltf/fetch_models.sh fetches Khronos' samples, 656 MB\n");
        return 0;
    }
    qsort(models, model_count, sizeof *models, compare_models);

    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_decoder_register_builtins();
    cog_plugin_register_builtins_3d();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();

    core_api->on_log(keep_log, nullptr);
    fs_api->unmount(fs_api->get_default());
    fs_api->mount_read_only(
        fs_api->create(&(cog_fs_reader){read_file, stat_file, list_files, release_file, nullptr}, nullptr), "", 0);
    platform_api->set_update_rate(1000, 0); // so that a model's time is told to the millisecond
    platform_api->on_update(load_models, nullptr);
    cog_run();
    return report_failures();
}
