// Damaged models loaded (architecture.md, Models, What of a file is read): the files of loader_tests.c,
// skeleton_tests.c, clip_tests.c and target_tests.c, a few of their bytes, numbers, names and values changed at random,
// each of which loads or fails, and neither ends the process nor reads past its files.
//
// Each file is read twice. First its structure alone, by src/gltf/'s own calls, its files and what is unpacked of them
// each placed against a page that may not be touched, so that one byte too far ends the process. Then by the loader, as
// a game loads it, through copies that core makes.
//
// The suite does so for half a second from a fixed seed. zig build fuzz-gltf runs the same child for as long as it is
// asked, by COG_FUZZ_SECONDS, from a seed of the clock's, or COG_FUZZ_SEED, and keeps the files that broke it in
// COG_FUZZ_FOLDER. The n-th file is made of the seed and n added, so a run from the seed that a failure names begins
// with its file.

#include "test.h"

// On the host alone: the web has no page that may not be touched, and reads the same code.
#if !defined(__wasm__)

#include "gltf/gltf.h"
#include "gltf/good_files.h"
#include "guarded_memory.h"
#include "text_files.h"

#include "cog/test.h"

#include <inttypes.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#include <direct.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

// ---- chance

static uint64_t chance;

// SplitMix64, whose every seed is as good as the next.
static uint64_t draw(void) {
    uint64_t bits = chance += 0x9e3779b97f4a7c15;
    bits = (bits ^ bits >> 30) * 0xbf58476d1ce4e5b9;
    bits = (bits ^ bits >> 27) * 0x94d049bb133111eb;
    return bits ^ bits >> 31;
}

static size_t draw_below(size_t count) {
    return (size_t)(draw() % count);
}

// ---- memory whose end is watched

constexpr size_t guarded_size = 1 << 18; // of each, a multiple of every system's page

static uint8_t *guarded[16];
static uint32_t guarded_count; // in use by the file being read

// size bytes that end where the page begins; NULL where there are none of that size left.
static uint8_t *take_guarded(uint64_t size) {
    constexpr uint32_t most = sizeof guarded / sizeof *guarded;
    if (size > guarded_size || guarded_count == most) return nullptr;
    if (!guarded[guarded_count]) guarded[guarded_count] = test_allocate_guarded(guarded_size);
    return guarded[guarded_count++] + (guarded_size - size);
}

// ---- the damage

typedef struct damaged_bytes {
    uint8_t bytes[1 << 16];
    size_t size;
    bool is_there;
} damaged_bytes;

// The model being read, and the files beside it.
static struct {
    damaged_bytes model, data, traits;
} damaged;

static cog_bytes get_bytes(const damaged_bytes *from) {
    return from->is_there ? (cog_bytes){from->bytes, from->size} : (cog_bytes){};
}

static void copy_bytes(damaged_bytes *to, cog_bytes from) {
    if (from.size > sizeof to->bytes) abort();
    if (from.size) memcpy(to->bytes, from.ptr, from.size);
    to->size = from.size;
    to->is_there = from.ptr;
}

static bool is_packed(const damaged_bytes *file) {
    return file->size >= 20 && memcmp(file->bytes, "glTF", 4) == 0;
}

// The JSON of a file: a .glb's first chunk, or the whole of another.
static cog_json_string find_json(const damaged_bytes *file) {
    if (!is_packed(file)) return (cog_json_string){(const char *)file->bytes, file->size};
    uint32_t size;
    memcpy(&size, file->bytes + 12, sizeof size);
    const size_t room = file->size - 20;
    return (cog_json_string){(const char *)file->bytes + 20, size < room ? size : room};
}

// Puts text in the place of the size bytes at at of the file's JSON, a .glb's sizes changed to match.
static void replace(damaged_bytes *file, size_t at, size_t size, const char *text, size_t text_size) {
    if (file->size - size + text_size > sizeof file->bytes) return;
    static char copy[sizeof file->bytes]; // since text may lie in what moves
    memcpy(copy, text, text_size);
    memmove(file->bytes + at + text_size, file->bytes + at + size, file->size - at - size);
    memcpy(file->bytes + at, copy, text_size);
    file->size += text_size - size;
    if (!is_packed(file)) return;
    for (size_t field = 8; field <= 12; field += 4) {
        uint32_t written;
        memcpy(&written, file->bytes + field, sizeof written);
        written += (uint32_t)(text_size - size);
        memcpy(file->bytes + field, &written, sizeof written);
    }
}

typedef enum token_kind { NUMBER_TOKEN, STRING_TOKEN, CONTAINER_TOKEN } token_kind;

static bool is_number_part(char c) {
    return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E';
}

// Where the token that begins at at ends: a string past its quote, an object or an array past its bracket.
static size_t find_token_end(cog_json_string json, size_t at, token_kind kind) {
    if (kind == NUMBER_TOKEN) {
        while (at < json.size && is_number_part(json.ptr[at])) at++;
        return at;
    }
    uint32_t depth = 0;
    bool is_in_string = false;
    for (; at < json.size; at++) {
        const char c = json.ptr[at];
        if (is_in_string && c == '\\') at++;
        else if (c == '"') is_in_string = !is_in_string;
        else if (is_in_string) continue;
        else if (c == '{' || c == '[') depth++;
        else if (c == '}' || c == ']') depth--;
        if (!is_in_string && depth == 0 && at < json.size) return at + 1;
    }
    return json.size;
}

// A token of that kind, one of those there at random; size 0 for none. at is its place in the JSON.
static cog_json_string pick_token(cog_json_string json, token_kind kind, size_t *at) {
    uint32_t seen = 0;
    cog_json_string picked = {};
    for (size_t i = 0; i < json.size;) {
        const char c = json.ptr[i];
        const bool is_container = c == '{' || c == '[';
        const token_kind here = c == '"' ? STRING_TOKEN : is_container ? CONTAINER_TOKEN : NUMBER_TOKEN;
        if (here == NUMBER_TOKEN && !(c == '-' || (c >= '0' && c <= '9'))) {
            i++;
            continue;
        }
        const size_t end = here == CONTAINER_TOKEN ? i + 1 : find_token_end(json, i, here);
        if (here == kind && draw_below(++seen) == 0) {
            picked = (cog_json_string){json.ptr + i, find_token_end(json, i, kind) - i};
            *at = i;
        }
        i = end;
    }
    return picked;
}

static const good_file *good_files;
static uint32_t good_file_count;

// Puts another number in the place of one: near it, one that glTF has a meaning for, or one at an edge.
static void change_number(damaged_bytes *file) {
    static const char *const numbers[] = {
        "0", "1", "2", "3", "4", "5", "6", "7", "8", "12", "16", "36", "-1", "-0", "0.5", "1e-45", "1e38", "-1e38",
        "1e309", "127", "128", "255", "256", "257", "65535", "65536", "2147483647", "2147483648", "4294967294",
        "4294967295", "4294967296", "9223372036854775808", "18446744073709551600", "18446744073709551615",
        "18446744073709551616", "5120", "5121", "5122", "5123", "5125", "5126", "9728", "33071", "33648"};
    const cog_json_string json = find_json(file);
    size_t at;
    const cog_json_string number = pick_token(json, NUMBER_TOKEN, &at);
    if (!number.size) return;
    char text[32];
    if (draw_below(3) == 0)
        snprintf(text, sizeof text, "%" PRId64,
                 (int64_t)((uint64_t)strtoll(number.ptr, nullptr, 10) + draw_below(17) - 8));
    else snprintf(text, sizeof text, "%s", numbers[draw_below(sizeof numbers / sizeof *numbers)]);
    replace(file, (size_t)(json.ptr - (const char *)file->bytes) + at, number.size, text, strlen(text));
}

// Puts a token of one of the good files, or of this one, in the place of another of its kind.
static void change_token(damaged_bytes *file, token_kind kind) {
    const cog_json_string json = find_json(file);
    size_t at, from_at;
    const cog_json_string token = pick_token(json, kind, &at);
    cog_json_string from = json;
    if (draw_below(2)) {
        const cog_bytes other = good_files[draw_below(good_file_count)].bytes;
        from = (cog_json_string){other.ptr, other.size};
    }
    const cog_json_string put = pick_token(from, kind, &from_at);
    if (token.size && put.size)
        replace(file, (size_t)(json.ptr - (const char *)file->bytes) + at, token.size, put.ptr, put.size);
}

// Puts copies of an object or an array after it, as items or, senselessly, as fields.
static void repeat_container(damaged_bytes *file) {
    const cog_json_string json = find_json(file);
    size_t at;
    const cog_json_string token = pick_token(json, CONTAINER_TOKEN, &at);
    if (!token.size) return;
    static char copies[1 << 14];
    size_t used = 0;
    for (size_t left = 1 + draw_below(20); left && used + token.size + 1 <= sizeof copies; left--) {
        copies[used++] = ',';
        memcpy(copies + used, token.ptr, token.size);
        used += token.size;
    }
    replace(file, (size_t)(json.ptr - (const char *)file->bytes) + at + token.size, 0, copies, used);
}

static void change_byte(damaged_bytes *file) {
    if (!file->size) return;
    uint8_t *byte = &file->bytes[draw_below(file->size)];
    *byte = draw_below(2) ? (uint8_t)draw() : (uint8_t)(*byte ^ 1u << draw_below(8));
}

static void damage(damaged_bytes *file) {
    switch (draw_below(16)) {
    case 0:
    case 1:
    case 2: change_byte(file); break;
    case 3: file->size = draw_below(file->size + 1); break;
    case 4:
    case 5: change_token(file, STRING_TOKEN); break;
    case 6:
    case 7: change_token(file, CONTAINER_TOKEN); break;
    case 8: repeat_container(file); break;
    default: change_number(file);
    }
}

static void copy_good(const good_file *good) {
    copy_bytes(&damaged.model, good->bytes);
    copy_bytes(&damaged.data, good->data);
    copy_bytes(&damaged.traits, good->traits);
}

// Makes the damaged files that a seed stands for.
static void make_damaged(uint64_t seed) {
    chance = seed;
    const good_file *good = &good_files[draw_below(good_file_count)];
    copy_good(good);
    for (size_t left = 1 + draw_below(4); left; left--) {
        const size_t which = draw_below(8);
        if (which == 0 && good->data.ptr) change_byte(&damaged.data);
        else if (which == 1 && good->traits.ptr) damage(&damaged.traits);
        else damage(&damaged.model);
    }
}

// ---- a failure

static uint64_t seed;      // of the file being read
static const char *folder; // where the files that broke are kept; NULL for nowhere

// Makes the folder and those above it, where they are not there.
static void make_folder(void) {
    char path[256];
    snprintf(path, sizeof path, "%s", folder);
    for (char *at = path;; at++) {
        const char c = *at;
        if (c && c != '/') continue;
        *at = '\0';
#if defined(_WIN32)
        _mkdir(path);
#else
        mkdir(path, 0777);
#endif
        if (!c) return;
        *at = c;
    }
}

static void keep_file(const char *name, const damaged_bytes *file) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    FILE *out = file->is_there ? fopen(path, "wb") : nullptr;
    if (!out) return;
    fwrite(file->bytes, 1, file->size, out);
    fclose(out);
    printf("kept %s\n", path);
}

// Says which file broke, and keeps it where there is a folder.
static void report_failure(const char *what) {
    printf("the file of seed %" PRIu64 " %s: COG_FUZZ_SEED=%" PRIu64 " zig build fuzz-gltf begins with it\n", seed,
           what, seed);
    if (!folder) return;
    make_folder();
    keep_file(is_packed(&damaged.model) ? "damaged.glb" : "damaged.gltf", &damaged.model);
    keep_file("data.bin", &damaged.data);
    keep_file(is_packed(&damaged.model) ? "damaged.glb.traits" : "damaged.gltf.traits", &damaged.traits);
}

// A crash's signal, or an end asked for while a file hangs. What it calls is not safe in every signal, but the process
// is lost anyway.
static void end_by_signal(int number) {
    char what[64];
    snprintf(what, sizeof what, "ended the process by signal %d", number);
    report_failure(what);
    fflush(stdout);
    _Exit(1);
}

static void catch_signals(void) {
    static const int signals[] = {SIGSEGV, SIGABRT, SIGILL, SIGFPE, SIGINT, SIGTERM,
#if !defined(_WIN32)
                                  SIGBUS, SIGTRAP,
#endif
    };
    for (size_t i = 0; i < sizeof signals / sizeof *signals; i++) signal(signals[i], end_by_signal);
}

// ---- the structure alone

typedef struct memory_block {
    struct memory_block *next;
    _Alignas(max_align_t) uint8_t bytes[];
} memory_block;

static void *allocate_block(void *payload, size_t size) {
    memory_block **blocks = payload, *block = malloc(sizeof *block + size);
    if (!block) abort();
    block->next = *blocks;
    *blocks = block;
    return block->bytes;
}

static void free_blocks(memory_block *block) {
    while (block) {
        memory_block *next = block->next;
        free(block);
        block = next;
    }
}

static volatile uint8_t last_read; // so that no read is left out

static void read_bytes(cog_bytes bytes) {
    uint8_t all = 0;
    for (size_t i = 0; i < bytes.size; i++) all ^= ((const uint8_t *)bytes.ptr)[i];
    last_read = all;
}

static void read_accessor(const gltf_file *file, uint32_t index) {
    gltf_element_array elements;
    char problem[GLTF_PROBLEM_SIZE];
    if (!gltf_read_elements(file, index, &elements, problem)) return;
    const gltf_accessor *accessor = &file->accessors[index];
    const size_t size = (size_t)gltf_get_component_size(accessor->component) * accessor->component_count;
    // The first ones and the last: those of zeros may be billions, all the one.
    for (size_t i = 0; i < elements.count && i < 4096; i++)
        read_bytes((cog_bytes){elements.at + i * elements.stride, size});
    if (elements.count) read_bytes((cog_bytes){elements.at + (elements.count - (size_t)1) * elements.stride, size});
}

// Reads what a target moves, as the loader does. One of more vertices than there is room for is left.
static void read_moves(const gltf_file *file, uint32_t index) {
    static float moves[4096][3];
    char problem[GLTF_PROBLEM_SIZE];
    if (index == GLTF_NONE || file->accessors[index].count > sizeof moves / sizeof *moves) return;
    gltf_read_floats(file, index, moves[0], problem);
}

// Gives each buffer its bytes, exactly as many as the file says, at the end of a watched stretch. False where one has
// none, or more than there is room for.
static bool set_buffers(gltf_file *file) {
    for (uint32_t i = 0; i < file->buffer_count; i++) {
        const gltf_buffer *buffer = &file->buffers[i];
        if (!buffer->is_read) continue;
        const char *problem;
        const bool is_data = buffer->uri.ptr && gltf_is_data_uri(buffer->uri);
        if (buffer->uri.ptr && !is_data) gltf_make_path(file, "models/damaged.gltf", buffer->uri, &problem);
        const cog_bytes bytes = is_data            ? gltf_decode_data_uri(file, buffer->uri)
                                : buffer->uri.ptr ? get_bytes(&damaged.data)
                                                  : file->packed;
        if (!bytes.ptr || bytes.size < buffer->size) return false;
        uint8_t *watched = take_guarded(buffer->size);
        if (!watched) return false;
        memcpy(watched, bytes.ptr, (size_t)buffer->size);
        if (!gltf_set_buffer(file, i, (cog_bytes){watched, (size_t)buffer->size})) return false;
    }
    return true;
}

static bool unpack_views(gltf_file *file) {
    for (uint32_t i = 0; i < file->view_count; i++) {
        gltf_view *view = &file->views[i];
        if (view->packing == GLTF_NOT_PACKED || !view->is_used) continue;
        uint8_t *unpacked = take_guarded((view->size + 3) / 4 * 4); // where they begin aligned
        if (!unpacked || !gltf_unpack_view(file, i, unpacked)) return false;
        view->unpacked = unpacked;
    }
    return true;
}

// Notes the views of the targets and the clips, which a file's structure alone does not say are read.
static bool note_views(gltf_file *file) {
    for (uint32_t i = 0; i < file->primitive_count; i++)
        gltf_note_target_views(file, &file->primitives[i], UINT32_MAX);
    for (uint32_t i = 0; i < file->clip_count; i++) gltf_note_clip_views(file, i);
    return true;
}

static void read_structure(void) {
    guarded_count = 0;
    memory_block *blocks = nullptr;
    gltf_file file;
    uint8_t *bytes = take_guarded(damaged.model.size);
    memcpy(bytes, damaged.model.bytes, damaged.model.size);
    if (gltf_open(&file, (cog_bytes){bytes, damaged.model.size}, (gltf_memory){allocate_block, &blocks}) &&
        note_views(&file) && set_buffers(&file) && unpack_views(&file)) {
        for (uint32_t i = 0; i < file.primitive_count; i++) {
            const gltf_primitive *primitive = &file.primitives[i];
            if (!gltf_has_triangles(primitive)) continue;
            for (uint32_t j = 0; j < primitive->attribute_count; j++)
                read_accessor(&file, file.attributes[primitive->first_attribute + j].accessor);
            if (primitive->indices != GLTF_NONE) read_accessor(&file, primitive->indices);
        }
        for (uint32_t i = 0; i < file.target_count; i++) {
            read_moves(&file, file.targets[i].positions);
            read_moves(&file, file.targets[i].normals);
        }
        for (uint32_t i = 0; i < file.skin_count; i++)
            if (file.skins[i].inverse_binds != GLTF_NONE) read_accessor(&file, file.skins[i].inverse_binds);
        for (uint32_t i = 0; i < file.channel_count; i++) {
            const gltf_clip_sampler *sampler = &file.clip_samplers[file.channels[i].sampler];
            read_accessor(&file, sampler->times);
            read_accessor(&file, sampler->values);
        }
        for (uint32_t i = 0; i < file.image_count; i++) {
            const gltf_image *image = &file.images[i];
            const char *problem;
            if (image->slots && image->view != GLTF_NONE) read_bytes(gltf_get_view_bytes(&file, image->view));
            else if (image->uri.ptr && gltf_is_data_uri(image->uri)) gltf_decode_data_uri(&file, image->uri);
            else if (image->uri.ptr) gltf_make_path(&file, "models/damaged.gltf", image->uri, &problem);
        }
    }
    free_blocks(blocks);
}

// ---- the whole loader

static const char *const model_id = "models/damaged.gltf"; // a .glb too, since its bytes tell it

static cog_bytes get_file(const char *path) {
    if (strcmp(path, model_id) == 0) return get_bytes(&damaged.model);
    if (strcmp(path, "models/damaged.gltf.traits") == 0) return get_bytes(&damaged.traits);
    if (strstr(path, "data.bin")) return get_bytes(&damaged.data);
    return strstr(path, "damaged.gltf") ? (cog_bytes){} : read_file_beside(path);
}

// Every line is written, down to the debug ones, and only what ends the process is shown.
static void show_fatal_log(void *, cog_log_level level, const char *text) {
    if (level == COG_LOG_FATAL) printf("%s\n", text);
}

// Loads the file in damaged to its end as a game does, and unloads it. Gives whether it loaded.
static bool load_model(void) {
    core_api->resources_load(&model_id, 1);
    cog_resource_state state;
    while ((state = core_api->get_resource_state(model_id)) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    core_api->resources_unload(&model_id, 1);
    platform_api->test_step();
    return state == COG_RESOURCE_READY;
}

static double get_seconds(void) {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec * 1e-9;
}

static int fuzz_loader(void *) {
    constexpr double slow = 20; // seconds that no file may take
    mount_file_bytes(get_file);
    describe_good_components();
    core_api->on_log(show_fatal_log, nullptr);
    core_api->set_log_level(COG_LOG_DEBUG);
    good_file_count = get_good_files(&good_files);
    for (uint32_t i = 0; i < good_file_count; i++) { // or their damage would test little
        copy_good(&good_files[i]);
        if (!load_model()) printf("the good file %" PRIu32 " does not load\n", i);
    }
    const char *seconds = getenv("COG_FUZZ_SECONDS"), *first_seed = getenv("COG_FUZZ_SEED");
    folder = getenv("COG_FUZZ_FOLDER");
    seed = first_seed ? strtoull(first_seed, nullptr, 10) : seconds ? (uint64_t)time(nullptr) << 20 : 1;
    if (seconds) printf("from seed %" PRIu64 "\n", seed);
    const double began = get_seconds(), end = began + (seconds ? atof(seconds) : 0.5);
    uint64_t count = 0;
    double most_seconds = 0;
    uint64_t slowest = seed;
    catch_signals();
    for (double now = began, next; now < end; now = next, seed++, count++) {
        make_damaged(seed);
        read_structure();
        load_model();
        next = get_seconds();
        if (next - now > most_seconds) {
            most_seconds = next - now;
            slowest = seed;
        }
        if (next - now < slow) continue;
        report_failure("took too long");
        return 1;
    }
    if (seconds)
        printf("%" PRIu64 " files, none of which broke; the slowest, of seed %" PRIu64 ", took %.3f s\n", count,
               slowest, most_seconds);
    return 0;
}

TEST_CHILD(loads_damaged_files) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN); // without the version's line
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {64, 64}, .offscreen = true, .no_audio = true}, fuzz_loader,
                                 nullptr));
}

TEST(a_damaged_file_loads_or_fails_and_is_never_read_past_its_end) {
    struct test_child child;
    SPAWN(loads_damaged_files, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

#endif
