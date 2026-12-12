// Shader includes read through the file space, through gfx's private header: a game file system serves the sources,
// at once or later, and the result is checked against the same sources served from memory.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/core.h"
#include "core/threads.h"
#include "gfx/gfx.h"

#include <stdio.h>
#include <string.h>

// ---- sources, from memory and from a game file system

// A path and its text; a list of them ends at an empty one.
struct file {
    const char *path, *text;
};

#define FILES(...) ((const struct file[]){__VA_ARGS__, {}})

static const struct file *find(const struct file *files, const char *path) {
    for (const struct file *f = files; f && f->path; f++)
        if (strcmp(f->path, path) == 0) return f;
    return nullptr;
}

static cog_file_state from_memory(void *payload, const char *path, cog_bytes *text) {
    const struct file *f = find(payload, path);
    if (!f) return COG_FILE_NOT_FOUND;
    *text = (cog_bytes){f->text, strlen(f->text)};
    return COG_FILE_READY;
}

constexpr int capacity = 32;

// A game file system serving files, mounted at the root.
static struct {
    const struct file *files;
    const char *failing; // a path answered COG_FS_ERROR
    bool later;          // holds its reads for answer_held
    cog_fs fs;
    cog_mutex mutex;
    struct {
        cog_fs_request request;
        char path[64];
    } held[capacity];
    int held_count;
    char reads[capacity][64]; // every path read, in order
    int read_count;
    int releases;
} served;

static void answer(cog_fs_request request, const char *path) {
    const struct file *f = find(served.files, path);
    if (served.failing && strcmp(served.failing, path) == 0)
        cog_fs_complete_read(request, COG_FS_ERROR, (cog_bytes){});
    else if (f)
        cog_fs_complete_read(request, COG_FS_OK, (cog_bytes){f->text, strlen(f->text)});
    else
        cog_fs_complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
}

static void served_read(void *, cog_fs_request request, const char *path) {
    cog_mutex_lock(&served.mutex);
    if (served.read_count < capacity) snprintf(served.reads[served.read_count++], 64, "%s", path);
    bool hold = served.later && served.held_count < capacity;
    if (hold) {
        served.held[served.held_count].request = request;
        snprintf(served.held[served.held_count++].path, 64, "%s", path);
    }
    cog_mutex_unlock(&served.mutex);
    if (!hold) answer(request, path);
}

static void served_stat(void *, cog_fs_request request, const char *) {
    cog_fs_complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void served_list(void *, cog_fs_request, const char *) {}

static void served_release(void *, cog_fs_request) {
    cog_mutex_lock(&served.mutex);
    served.releases++;
    cog_mutex_unlock(&served.mutex);
}

static const cog_fs_reader served_reader = {served_read, served_stat, served_list, served_release, nullptr};

// Answers the reads held, oldest first.
static void answer_held(void) {
    cog_mutex_lock(&served.mutex);
    int count = served.held_count;
    struct {
        cog_fs_request request;
        char path[64];
    } held[capacity];
    memcpy(held, served.held, sizeof held);
    served.held_count = 0;
    cog_mutex_unlock(&served.mutex);
    for (int i = 0; i < count; i++) answer(held[i].request, held[i].path);
}

static int held_count(void) {
    cog_mutex_lock(&served.mutex);
    int count = served.held_count;
    cog_mutex_unlock(&served.mutex);
    return count;
}

// How many times path was read.
static int reads_of(const char *path) {
    int count = 0;
    for (int i = 0; i < served.read_count; i++) count += strcmp(served.reads[i], path) == 0;
    return count;
}

// Mounts a new file system serving files at the root, in place of an earlier test's, whose reads were all answered.
static void serve(const struct file *files, bool later) {
    if (served.fs.id) cog_fs_destroy(served.fs);
    memset(&served, 0, sizeof served);
    served.files = files;
    served.later = later;
    served.fs = cog_fs_create(&served_reader, nullptr);
    cog_fs_mount_read_only(served.fs, "", 0);
}

// ---- stepping

// A frame's background step where no worker runs the job, and otherwise a short sleep while the workers run it.
static void step(void) {
    if (cog_job_get_worker_count() == 0) {
        cog_job_run_background(nullptr);
        return;
    }
#if !defined(__wasm__)
    sleep_ms(1);
#endif
}

// The reading's result once it is done, stepping frames meanwhile and answering held reads after each when asked to;
// NULL if it is not done within some seconds.
static const cog_wgsl *finish(cog_wgsl_reading *r, bool answering) {
    for (int i = 0; i < 5000; i++) {
        const cog_wgsl *w = cog_wgsl_reading_poll(r);
        if (w) return w;
        step();
        if (answering) answer_held();
    }
    return nullptr;
}

// Checks the reading gives what the same sources give from memory: its text and its line map.
static void check_same_as_memory(const cog_wgsl *w, const char *id, const char *root, const struct file *files) {
    cog_wgsl *want = cog_wgsl_preprocess(id, (cog_bytes){root, strlen(root)}, nullptr, 0, from_memory, (void *)files);
    CHECK(w != nullptr);
    CHECK_EQ_STR(nullptr, w->error);
    CHECK_EQ_STR(want->text, w->text);
    CHECK_EQ_UINT(want->line_count, w->line_count);
    for (uint32_t i = 0; i < want->line_count; i++) {
        CHECK_EQ_STR(want->lines[i].source, w->lines[i].source);
        CHECK_EQ_UINT(want->lines[i].line, w->lines[i].line);
    }
    cog_wgsl_destroy(want);
}

static cog_wgsl_reading *read_root(const char *id, const char *root) {
    return cog_wgsl_read(id, (cog_bytes){root, strlen(root)}, nullptr, 0, nullptr, nullptr);
}

// ---- reads

static const char lit_root[] = "#include ./common.wgsl\n#include ../lib/noise.wgsl\n//#include lib/util.wgsl\n"
                               "fn main() {}\n";

// The sources lit_root includes, then their own includes: lib/util.wgsl through two, and a flag one defines.
#define LIT_FILES                                                                                                     \
    FILES({"shaders/common.wgsl", "#include ../lib/math.wgsl\n#if FAST\nfn common() {}\n#endif\n"},                  \
          {"lib/noise.wgsl", "#include ./util.wgsl\nfn noise() {}\n"}, {"lib/util.wgsl", "fn util() {}\n"},          \
          {"lib/math.wgsl", "#define FAST\nfn math() {}\n"})

static void check_lit_reads(const cog_wgsl *w, const struct file *files) {
    check_same_as_memory(w, "shaders/lit.wgsl", lit_root, files);
    CHECK(strstr(w->text, "fn common()") != nullptr);
    CHECK_EQ_INT(4, served.read_count);
    for (const struct file *f = files; f->path; f++) CHECK_EQ_INT(1, reads_of(f->path));
}

// "./", "../" and a plain path, then the includes' own, each read once though lib/util.wgsl is included twice.
TEST(includes_read_through_the_file_space_give_what_memory_gives_each_read_once) {
    const struct file *files = LIT_FILES;
    serve(files, false);
    cog_wgsl_reading *r = read_root("shaders/lit.wgsl", lit_root);
    check_lit_reads(finish(r, false), files);
    cog_wgsl_reading_close(r);
}

// A sub-id's root resolves against the id before its label.
TEST(a_sub_ids_root_resolves_against_the_id_before_its_label) {
    serve(FILES({"shaders/common.wgsl", "fn common() {}\n"}), false);
    cog_wgsl_reading *r = read_root("shaders/lit.wgsl#SKINNED", "#include ./common.wgsl\nfn main() {}\n");
    const cog_wgsl *w = finish(r, false);
    CHECK(w != nullptr);
    CHECK_EQ_STR(nullptr, w->error);
    CHECK_EQ_INT(1, reads_of("shaders/common.wgsl"));
    CHECK_EQ_STR("shaders/lit.wgsl#SKINNED", w->lines[0].source);
    cog_wgsl_reading_close(r);
}

// With no id, as for an unmanaged shader, the root's "./" is the file space's root.
TEST(an_unmanaged_shaders_root_resolves_at_the_file_spaces_root) {
    serve(FILES({"a.wgsl", "fn a() {}\n"}), false);
    cog_wgsl_reading *r = read_root(nullptr, "#include ./a.wgsl\n");
    const cog_wgsl *w = finish(r, false);
    CHECK(w != nullptr);
    CHECK_EQ_STR(nullptr, w->error);
    CHECK_EQ_INT(1, served.read_count);
    CHECK_EQ_INT(1, reads_of("a.wgsl"));
    CHECK(strstr(w->text, "fn a()") != nullptr);
    cog_wgsl_reading_close(r);
}

// cog: sources come from the lookup given, with no read, and their own includes resolve among them.
TEST(cog_sources_come_from_the_lookup_given_with_no_read) {
    serve(FILES({"lib/a.wgsl", "fn a() {}\n"}), false);
    const struct file *embedded =
        FILES({"cog:wgsl/sprite", "#include ./scene\nfn sprite() {}\n"}, {"cog:wgsl/scene", "fn scene() {}\n"});
    const char *root = "#include cog:wgsl/sprite\n#include lib/a.wgsl\n";
    cog_wgsl_reading *r = cog_wgsl_read("s.wgsl", (cog_bytes){root, strlen(root)}, nullptr, 0, from_memory,
                                        (void *)embedded);
    const cog_wgsl *w = finish(r, false);
    CHECK(w != nullptr);
    CHECK_EQ_STR(nullptr, w->error);
    CHECK(strstr(w->text, "fn scene()") && strstr(w->text, "fn sprite()") && strstr(w->text, "fn a()"));
    CHECK_EQ_INT(1, served.read_count);
    cog_wgsl_reading_close(r);
}

// The defines given reach the preprocessing, copied.
TEST(the_defines_given_are_copied_for_the_preprocessing) {
    serve(FILES({"c.wgsl", "#const N=1\n"}), false);
    char define[] = "N=8";
    const char *defines[] = {define, "ON"};
    const char *root = "#include ./c.wgsl\n#if ON\nfn on() {}\n#endif\n";
    cog_wgsl_reading *r = cog_wgsl_read("s.wgsl", (cog_bytes){root, strlen(root)}, defines, 2, nullptr, nullptr);
    define[2] = '9';
    const cog_wgsl *w = finish(r, false);
    CHECK(w != nullptr);
    CHECK(strstr(w->text, "const N = 8;") && strstr(w->text, "fn on()"));
    CHECK_EQ_STR("s.wgsl [N=8 ON]", w->shader);
    cog_wgsl_reading_close(r);
}

// A path no file in the space can have is not found rather than refused at the call, which would log.
TEST(a_path_the_file_space_refuses_is_not_found) {
    serve(FILES({"lib/x.wgsl", "fn x() {}\n"}), false);
    cog_wgsl_reading *r = read_root("s.wgsl", "#include lib/../lib/x.wgsl\n");
    const cog_wgsl *w = finish(r, false);
    CHECK(w != nullptr);
    CHECK(w->error && strstr(w->error, "s.wgsl:1: #include \"lib/../lib/x.wgsl\" not found"));
    CHECK_EQ_INT(0, served.read_count);
    cog_wgsl_reading_close(r);
}

// ---- reads completed later

#if !defined(COG_SINGLE_THREAD)
static void answer_on_helper(int) {
    answer_held();
}

// Every worker holds one item of a job at once, which a worker held by a read never would.
static _Atomic int running;

static bool hold_until_all_run(void *payload, uint32_t) {
    int workers = *(int *)payload;
    running++;
    for (int i = 0; i < 5000 && running < workers; i++) sleep_ms(1);
    return true;
}
#endif

// With reads completing later, preprocessing waits on none of them: in single-thread mode it finishes as frames are
// stepped, and with workers, it finishes once another thread completes them, every worker free meanwhile.
TEST(reads_completed_later_finish_the_preprocessing_with_no_thread_blocked) {
    const struct file *files = LIT_FILES;
    serve(files, true);
    cog_wgsl_reading *r = read_root("shaders/lit.wgsl", lit_root);
    for (int i = 0; i < 5000 && held_count() < 3; i++) step();
    CHECK_EQ_INT(3, held_count());
    // Frames stepped without answers leave it unfinished.
    if (cog_job_get_worker_count() == 0)
        for (int i = 0; i < 3; i++) step();
    CHECK_EQ_PTR(nullptr, cog_wgsl_reading_poll(r));
#if defined(COG_SINGLE_THREAD)
    // Each frame answers what the one before asked.
    check_lit_reads(finish(r, true), files);
#else
    int workers = (int)cog_job_get_worker_count();
    if (workers > 0) {
        running = 0;
        cog_job job = cog_job_run(hold_until_all_run, &workers, (uint32_t)workers, COG_JOB_BACKGROUND);
        for (int i = 0; i < 10000 && !cog_job_is_done(job); i++) sleep_ms(1);
        CHECK(cog_job_is_done(job));
        CHECK_EQ_INT(workers, running);
        cog_job_release(job);
    }
    const cog_wgsl *w = nullptr;
    for (int i = 0; i < 5000 && !(w = cog_wgsl_reading_poll(r)); i++) {
        CHECK(run_threads(1, answer_on_helper));
        step();
    }
    check_lit_reads(w, files);
#endif
    cog_wgsl_reading_close(r);
}

// ---- errors

static const char *const error_root = "\n#include ./a.wgsl\n";

// An include that isn't found and one whose read fails are told apart, each at its #include line with its chain.
TEST(not_found_and_failed_reads_are_different_errors_at_the_include_line_with_its_chain) {
    serve(FILES({"a.wgsl", "\n\n#include ./b.wgsl\n"}), false);
    cog_wgsl_reading *r = read_root("r.wgsl", error_root);
    const cog_wgsl *w = finish(r, false);
    CHECK(w != nullptr);
    CHECK_EQ_STR("a.wgsl:3: #include \"b.wgsl\" not found; included through r.wgsl:2", w->error);
    CHECK_EQ_UINT(1, w->at_count);
    CHECK_EQ_STR("a.wgsl", w->at[0].source);
    CHECK_EQ_UINT(3, w->at[0].line);
    CHECK_EQ_UINT(1, w->chain_count);
    CHECK_EQ_STR("r.wgsl", w->chain[0].source);
    CHECK_EQ_UINT(2, w->chain[0].line);
    cog_wgsl_reading_close(r);

    serve(FILES({"a.wgsl", "\n\n#include ./b.wgsl\n"}, {"b.wgsl", "fn b() {}\n"}), false);
    served.failing = "b.wgsl";
    EXPECT_ERROR("\"b.wgsl\": a file system failed to read it");
    r = read_root("r.wgsl", error_root);
    w = finish(r, false);
    CHECK(w != nullptr);
    CHECK_EQ_STR("a.wgsl:3: #include \"b.wgsl\" could not be read; included through r.wgsl:2", w->error);
    CHECK_EQ_UINT(1, w->chain_count);
    cog_wgsl_reading_close(r);
}

// ---- abandoning

// Closing a reading with reads pending closes them: answered later, their data is released at once, and nothing more
// is read, as nothing reaches the reading's memory.
TEST(abandoning_a_reading_closes_its_pending_reads_and_reads_no_more) {
    serve(LIT_FILES, true);
    cog_wgsl_reading *r = read_root("shaders/lit.wgsl", lit_root);
    for (int i = 0; i < 5000 && held_count() < 3; i++) step();
    CHECK_EQ_INT(3, held_count());
    cog_wgsl_reading_close(r);
    answer_held();
    CHECK_EQ_INT(3, served.releases);
    for (int i = 0; i < 20; i++) step();
    CHECK_EQ_INT(0, held_count());
    CHECK_EQ_INT(3, served.read_count);
}

// Closing a reading that is done frees its result, and closing NULL does nothing.
TEST(closing_a_done_reading_frees_it_and_closing_null_does_nothing) {
    serve(FILES({"a.wgsl", "fn a() {}\n"}), false);
    cog_wgsl_reading *r = read_root("s.wgsl", "#include ./a.wgsl\n");
    CHECK(finish(r, false) != nullptr);
    cog_wgsl_reading_close(r);
    cog_wgsl_reading_close(nullptr);
    CHECK_EQ_INT(1, served.releases);
}
