// The Wayland window's icon, the pictures beside the executable (bundle.h), through xdg-toplevel-icon-v1 where the
// compositor offers it; elsewhere, as on GNOME, the desktop takes it from the installed .desktop entry the app_id names
// (architecture.md, Window).

// memfd_create, which glibc declares under -std=c23 only when asked, before the first header.
#define _GNU_SOURCE

#include "platform/builtin/linux/bundle.h"
#include "platform/builtin/linux/wayland.h"
#include "core/api.h"

#include <sys/mman.h>
#include <unistd.h>

cog_wayland_icon_calls cog_wayland_icon_requests = {
    .create = xdg_toplevel_icon_manager_v1_create_icon,
    .add_buffer = xdg_toplevel_icon_v1_add_buffer,
    .set = xdg_toplevel_icon_manager_v1_set_icon,
    .destroy = xdg_toplevel_icon_v1_destroy,
};

void cog_wayland_write_icon_pixels(const cog_decoded_image *icon, uint32_t *pixels) {
    const size_t count = (size_t)icon->size.w * (size_t)icon->size.h;
    for (size_t i = 0; i < count; i++) {
        const uint8_t *from = icon->data + 4 * i;
        const uint32_t alpha = from[3];
        uint32_t pixel = alpha;
        for (int channel = 0; channel < 3; channel++) pixel = pixel << 8 | (from[channel] * alpha + 127) / 255;
        pixels[i] = pixel;
    }
}

// Shared memory of size bytes holding the count icons' pixels one after another: its file, or -1.
static int share_pixels(const cog_decoded_image *icons, size_t count, size_t size) {
    int file = memfd_create("cog-icon", MFD_CLOEXEC);
    if (file < 0) return -1;
    void *shared = MAP_FAILED;
    if (ftruncate(file, (off_t)size) == 0) shared = mmap(nullptr, size, PROT_WRITE, MAP_SHARED, file, 0);
    if (shared == MAP_FAILED) {
        close(file);
        return -1;
    }
    uint32_t *pixels = shared;
    for (size_t i = 0; i < count; i++) {
        cog_wayland_write_icon_pixels(&icons[i], pixels);
        pixels += icons[i].data_size / sizeof *pixels;
    }
    munmap(shared, size);
    return file;
}

// Sets the count icons, at least one.
static void set_icons(struct xdg_toplevel *toplevel, const cog_decoded_image *icons, size_t count) {
    size_t size = 0;
    for (size_t i = 0; i < count; i++) size += icons[i].data_size;
    int file = share_pixels(icons, count, size);
    if (file < 0) return;
    struct wl_shm_pool *pool = wl_shm_create_pool(cog_wayland_shm, file, (int32_t)size);
    close(file);
    struct xdg_toplevel_icon_v1 *icon = cog_wayland_icon_requests.create(cog_wayland_icon_manager);
    struct wl_buffer *buffers[cog_linux_icon_count];
    int32_t offset = 0;
    for (size_t i = 0; i < count; i++) {
        const cog_size pixels = icons[i].size;
        buffers[i] = wl_shm_pool_create_buffer(pool, offset, pixels.w, pixels.h, pixels.w * 4, WL_SHM_FORMAT_ARGB8888);
        cog_wayland_icon_requests.add_buffer(icon, buffers[i], 1);
        offset += (int32_t)icons[i].data_size;
    }
    wl_shm_pool_destroy(pool);
    cog_wayland_icon_requests.set(cog_wayland_icon_manager, toplevel, icon);
    // The toplevel keeps its icon, whose buffers have to outlive it.
    cog_wayland_icon_requests.destroy(icon);
    for (size_t i = 0; i < count; i++) wl_buffer_destroy(buffers[i]);
}

void cog_wayland_set_icon(struct xdg_toplevel *toplevel) {
    if (!cog_wayland_icon_manager || !cog_wayland_shm) return;
    cog_decoded_image icons[cog_linux_icon_count];
    const size_t count = cog_linux_read_icons(icons);
    if (count) set_icons(toplevel, icons, count);
    for (size_t i = 0; i < count; i++) cog_decoder_release_image(&icons[i]);
}
