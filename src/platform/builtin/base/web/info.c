// Platform info on the web, where the browser tells little (architecture.md, Platform info and device): the user's OS
// and its version as the user agent gives them, the cores its hardware concurrency, the total RAM its device memory
// where it offers one, and the locale its preferred language; the device, the CPU and the RAM available stay unknown.
// And the process's memory, which is the game's wasm memory.

#include "platform/builtin/base/base.h"

// cog.js's: the user's OS and its version, the browser's preferred language, each written into its size bytes,
// terminated, and left as they are where the browser does not tell; the hardware concurrency; and the device memory
// in bytes, 0 where the browser offers none.
COG_JS("read_user_os") void cog_web_read_user_os(char *name, size_t name_size, char *version, size_t version_size);
COG_JS("read_preferred_language") void cog_web_read_preferred_language(char *locale, size_t size);
COG_JS("hardware_concurrency") uint32_t cog_web_hardware_concurrency(void);
COG_JS("device_memory") double cog_web_device_memory(void);

void cog_system_read_info(cog_system_info *info) {
    cog_web_read_user_os(info->os_name, sizeof info->os_name, info->os_version, sizeof info->os_version);
    cog_web_read_preferred_language(info->locale, sizeof info->locale);
    info->cpu_cores = cog_web_hardware_concurrency();
    info->ram_total = (uint64_t)cog_web_device_memory();
}

uint64_t cog_system_ram_available(void) {
    return 0;
}

// The wasm memory's size, in its pages of 64 KiB.
uint64_t cog_system_read_process_bytes(void) {
    return (uint64_t)__builtin_wasm_memory_size(0) * 65536;
}
