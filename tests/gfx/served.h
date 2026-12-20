// A game file system for gfx's and scene's tests, mounted at the root of the file space, serving files from memory: at
// once, or held until the test answers them, with the paths it was asked for and its releases counted.

#pragma once

#include "cog.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// A path and its text, of size bytes, or terminated where size is 0; a list of them ends at an empty one.
struct file {
    const char *path, *text;
    size_t size;
};

#define FILES(...) ((const struct file[]){__VA_ARGS__, {}})

// A file of an array's bytes, such as an image's.
#define BINARY(path, bytes) {path, (const char *)(bytes), sizeof(bytes)}

static const struct file *find(const struct file *files, const char *path) {
    for (const struct file *f = files; f && f->path; f++)
        if (strcmp(f->path, path) == 0) return f;
    return nullptr;
}

constexpr int served_capacity = 32;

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
    } held[served_capacity];
    int held_count;
    char reads[served_capacity][64]; // every path read, in order
    int read_count;
    int releases;
} served;

static void answer(cog_fs_request request, const char *path) {
    const struct file *f = find(served.files, path);
    if (served.failing && strcmp(served.failing, path) == 0)
        platform_api->fs_complete_read(request, COG_FS_ERROR, (cog_bytes){});
    else if (f)
        platform_api->fs_complete_read(request, COG_FS_OK, (cog_bytes){f->text, f->size ? f->size : strlen(f->text)});
    else
        platform_api->fs_complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
}

static void served_read(void *, cog_fs_request request, const char *path) {
    core_api->mutex_lock(&served.mutex);
    if (served.read_count < served_capacity) snprintf(served.reads[served.read_count++], 64, "%s", path);
    bool hold = served.later && served.held_count < served_capacity;
    if (hold) {
        served.held[served.held_count].request = request;
        snprintf(served.held[served.held_count++].path, 64, "%s", path);
    }
    core_api->mutex_unlock(&served.mutex);
    if (!hold) answer(request, path);
}

static void served_stat(void *, cog_fs_request request, const char *) {
    platform_api->fs_complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void served_list(void *, cog_fs_request, const char *) {}

static void served_release(void *, cog_fs_request) {
    core_api->mutex_lock(&served.mutex);
    served.releases++;
    core_api->mutex_unlock(&served.mutex);
}

static const cog_fs_reader served_reader = {served_read, served_stat, served_list, served_release, nullptr};

// Answers the reads held, oldest first.
static void answer_held(void) {
    core_api->mutex_lock(&served.mutex);
    int count = served.held_count;
    struct {
        cog_fs_request request;
        char path[64];
    } held[served_capacity];
    memcpy(held, served.held, sizeof held);
    served.held_count = 0;
    core_api->mutex_unlock(&served.mutex);
    for (int i = 0; i < count; i++) answer(held[i].request, held[i].path);
}

static int held_count(void) {
    core_api->mutex_lock(&served.mutex);
    int count = served.held_count;
    core_api->mutex_unlock(&served.mutex);
    return count;
}

// How many times path was read.
static int reads_of(const char *path) {
    int count = 0;
    for (int i = 0; i < served.read_count; i++) count += strcmp(served.reads[i], path) == 0;
    return count;
}

// Mounts a new file system serving files at the root, in place of an earlier test's, whose reads were all answered,
// and alone there: the default mount, which reads over HTTP on the web and answers only once the browser has a turn,
// is unmounted.
static void serve(const struct file *files, bool later) {
    platform_api->fs_unmount(platform_api->fs_get_default());
    if (served.fs.id) platform_api->fs_destroy(served.fs);
    memset(&served, 0, sizeof served);
    served.files = files;
    served.later = later;
    served.fs = platform_api->fs_create(&served_reader, nullptr);
    platform_api->fs_mount_read_only(served.fs, "", 0);
}
