// The files' api, which each of platform's plugins registers as it does platform's: the file space, its packs and disks,
// and core's reads for its resources (api.md, fs; architecture.md, Files and Plugins).

#include "platform/builtin/base/base.h"
#include "core/builtin/core.h"
#include "cog.h"

static const cog_fs_api api = {
    .complete_read = platform_fs_complete_read,
    .complete_stat = platform_fs_complete_stat,
    .complete_list = platform_fs_complete_list,
    .complete = platform_fs_complete,
    .create_disk = platform_fs_create_disk,
    .create_memory = platform_fs_create_memory,
    .create_pack = platform_fs_create_pack,
    .create = platform_fs_create,
    .destroy = platform_fs_destroy,
    .rw_create_disk = platform_fs_rw_create_disk,
    .rw_create = platform_fs_rw_create,
    .rw_destroy = platform_fs_rw_destroy,
    .mount_read_only = platform_fs_mount_read_only,
    .get_default = platform_fs_get_default,
    .mount_read_write = platform_fs_mount_read_write,
    .unmount = platform_fs_unmount,
    .rw_unmount = platform_fs_rw_unmount,
    .read = platform_fs_read,
    .stat = platform_fs_stat,
    .list = platform_fs_list,
    .write = platform_fs_write,
    .remove = platform_fs_remove,
    .poll = platform_fs_poll,
    .resource_read = core_resource_read,
    .get_data = platform_fs_get_data,
    .get_info = platform_fs_get_info,
    .get_entries = platform_fs_get_entries,
    .close = platform_fs_close,
    .get_path_problem = platform_fs_get_path_problem,
    .check_path = platform_fs_check_path,
};

// cog's files, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_FS_API_VERSION;
    return (void *)&api;
}

void cog_platform_register_fs(void) {
    cog_api_register(COG_FS_API, construct_api, nullptr);
}
