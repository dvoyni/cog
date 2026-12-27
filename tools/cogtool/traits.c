// cogtool write-traits (architecture.md, Files: Pack files): the traits a folder of models lacks, {"linear": true}
// beside each image that their materials use as data. A model is read by the loader's own source, src/gltf/structure.c,
// so the two agree on which image is data and on what a uri names. Every model is read before anything is written,
// since one image may be colour in one and data in another.

#include "cogtool.h"
#include "gltf/gltf.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static const char linear_traits[] = "{\"linear\": true}\n";

// An image beside a model, which the model's materials use.
typedef struct image_use {
    char *path;        // relative to the folder, from allocate
    const char *model; // where it is read from
    uint32_t slots;    // a gltf_image's
} image_use;

typedef struct image_use_list {
    image_use *uses;
    size_t count, capacity;
} image_use_list;

// Prints the message as one line on stderr, after what stdout holds.
[[gnu::format(printf, 1, 2)]] static void warn(const char *format, ...) {
    fflush(stdout);
    fputs("cogtool: warning: ", stderr);
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

// ---- the models

// A block of a structure's memory, on the list of them that payload points to.
typedef struct memory_block {
    struct memory_block *next;
    alignas(max_align_t) uint8_t bytes[];
} memory_block;

static void *allocate_block(void *payload, size_t size) {
    memory_block **blocks = payload, *block = allocate(sizeof *block + size);
    block->next = *blocks;
    *blocks = block;
    return block->bytes;
}

static bool is_model(const char *path) {
    const char *dot = strrchr(path, '.');
    return dot && (strcmp(dot, ".gltf") == 0 || strcmp(dot, ".glb") == 0);
}

// Adds the images beside the model at model, under folder, that it uses. False where the model is damaged, which it
// prints.
static bool add_image_uses(image_use_list *list, const char *folder, const found_file *model) {
    size_t size;
    uint8_t *bytes = read_whole(model->source, &size);
    memory_block *blocks = nullptr;
    gltf_file file;
    const bool is_read = gltf_open(&file, (cog_bytes){bytes, size}, (gltf_memory){allocate_block, &blocks});
    if (!is_read) fprintf(stderr, "cogtool: %s: %s\n", model->source, file.problem);
    for (uint32_t i = 0; is_read && i < file.image_count; i++) {
        const gltf_image *image = &file.images[i];
        if (!image->slots || gltf_is_image_inside(image)) continue;
        const char *problem = "is left out";
        const char *path = image->uri.ptr ? gltf_make_path(&file, model->path, image->uri, &problem) : nullptr;
        if (path) {
            list->uses = grow(list->uses, &list->capacity, list->count, sizeof *list->uses);
            list->uses[list->count++] = (image_use){join("", path), model->source, image->slots};
        } else if (image->slots & GLTF_DATA_SLOTS) {
            warn("%s: images[%u]: its uri %s, so it gets no traits; the game's root is taken to be %s", model->source,
                 i, problem, folder);
        }
    }
    while (blocks) {
        memory_block *next = blocks->next;
        free(blocks);
        blocks = next;
    }
    free(bytes);
    return is_read;
}

// ---- the traits

// By the image's path, then by the model's.
static int compare_image_uses(const void *a, const void *b) {
    const image_use *first = a, *second = b;
    const int order = strcmp(first->path, second->path);
    return order ? order : strcmp(first->model, second->model);
}

// Says so where the traits at path, which are there, do not make the image data, as model uses it.
static void check_traits(const char *path, const char *model) {
    size_t size;
    uint8_t *bytes = read_whole(path, &size);
    cog_json in = cog_json_open((cog_bytes){bytes, size});
    cog_json_string name;
    bool is_linear = false;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        if (cog_json_is_equal(name, "linear")) is_linear = cog_json_read_bool(&in);
        else cog_json_skip(&in);
    }
    if (!cog_json_close(&in)) warn("%s: %s", path, in.problem);
    else if (!is_linear) warn("%s: it lacks \"linear\": true, and %s uses its image as data: add it", path, model);
    free(bytes);
}

// Writes the traits of the image that the count uses at uses are of, where it lacks them, or, where is_dry_run, only
// prints their path.
static void write_image_traits(const char *folder, const image_use *uses, size_t count, bool is_dry_run) {
    const char *color_model = nullptr, *data_model = nullptr;
    for (size_t i = count; i-- > 0;) {
        if (uses[i].slots & ~GLTF_DATA_SLOTS) color_model = uses[i].model;
        if (uses[i].slots & GLTF_DATA_SLOTS) data_model = uses[i].model;
    }
    if (!data_model) return;
    char *image = join(folder, uses->path), *traits = allocate(strlen(image) + sizeof ".traits");
    strcat(strcpy(traits, image), ".traits");
    if (color_model) {
        warn("%s: it is colour in %s and data in %s, so it is left alone", image, color_model, data_model);
    } else if (system_kind(image) != entry_file) {
        warn("%s: %s uses it as data, and it is not there, so it gets no traits", image, data_model);
    } else if (system_kind(traits) != entry_missing) {
        check_traits(traits, data_model);
    } else {
        if (!is_dry_run) write_new(traits, linear_traits, sizeof linear_traits - 1);
        printf("%s\n", traits);
    }
    free(traits);
    free(image);
}

int write_traits_command(const char *folder, bool is_dry_run) {
    size_t file_count;
    found_file *files = find_files(folder, &file_count);
    image_use_list list = {};
    bool has_damaged_model = false;
    for (size_t i = 0; i < file_count; i++)
        if (is_model(files[i].path) && !add_image_uses(&list, folder, &files[i])) has_damaged_model = true;
    // With no use the array is NULL, which qsort may not be given.
    if (list.count) qsort(list.uses, list.count, sizeof *list.uses, compare_image_uses);
    for (size_t first = 0, end; first < list.count; first = end) {
        for (end = first + 1; end < list.count && strcmp(list.uses[end].path, list.uses[first].path) == 0;) end++;
        write_image_traits(folder, &list.uses[first], end - first, is_dry_run);
    }
    return has_damaged_model ? 1 : 0;
}
