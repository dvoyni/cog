// The executable's name and the icons its bundle has beside it, for Linux's windows (bundle.h; architecture.md, Window
// and Shipping). They are found from the executable's folder, never the current one, and read by
// cog_decoder_read_exact_png, which the game registers no decoder for, as the windows open.

// readlink and PATH_MAX, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/linux/bundle.h"
#include "core/api.h"
#include "platform/builtin/base/base.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// The executable's path, "" where it cannot be read.
static const char *get_executable_path(void) {
    static char path[PATH_MAX];
    if (path[0]) return path;
    ssize_t length = readlink("/proc/self/exe", path, sizeof path - 1);
    path[length > 0 ? length : 0] = '\0';
    return path;
}

const char *cog_linux_get_app_name(void) {
    const char *slash = strrchr(get_executable_path(), '/');
    return slash && slash[1] ? slash + 1 : "cog";
}

// Reads file, a PNG, into icon: false, with why, where it is none of size pixels a side that can be read.
static bool read_icon(cog_bytes file, int32_t size, cog_decoded_image *icon) {
    if (cog_decoder_read_exact_png(file, icon) != COG_DECODER_DONE) return false;
    if (icon->size.w != size || icon->size.h != size) {
        snprintf(icon->why, sizeof icon->why, "the PNG is %d x %d pixels", (int)icon->size.w, (int)icon->size.h);
        return false;
    }
    // A PNG with no alpha, whose header's colour type is RGB, reads as alpha 0, and is opaque.
    constexpr size_t colour_type_at = 25;
    constexpr uint8_t rgb = 2;
    if (((const uint8_t *)file.ptr)[colour_type_at] == rgb)
        for (size_t i = 3; i < icon->data_size; i += 4) icon->data[i] = UINT8_MAX;
    return true;
}

size_t cog_linux_read_icons(cog_decoded_image icons[static cog_linux_icon_count]) {
    static const int32_t sizes[cog_linux_icon_count] = {16, 24, 32, 48, 64, 128, 256, 512};
    const char *executable = get_executable_path(), *name = cog_linux_get_app_name();
    const char *slash = strrchr(executable, '/');
    if (!slash) return 0;
    size_t count = 0;
    for (size_t i = 0; i < cog_linux_icon_count; i++) {
        char path[2 * PATH_MAX];
        snprintf(path, sizeof path, "%.*s/icons/hicolor/%dx%d/apps/%s.png", (int)(slash - executable), executable,
                 (int)sizes[i], (int)sizes[i], name);
        void *bytes;
        size_t size;
        cog_decoded_image icon = {};
        static_assert(sizeof icon.why >= cog_disk_reason_size);
        const cog_fs_result found = cog_disk_read_file(path, &bytes, &size, icon.why);
        if (found == COG_FS_NOT_FOUND) continue;
        if (found == COG_FS_OK && read_icon((cog_bytes){bytes, size}, sizes[i], &icon)) {
            icons[count++] = icon;
        } else {
            core_api->log(COG_LOG_WARN, "cog_run: the window does without its icon of %d pixels, %s: %s", (int)sizes[i],
                          path, icon.why);
            cog_decoder_release_image(&icon);
        }
        if (found == COG_FS_OK) core_api->free(bytes);
    }
    return count;
}
