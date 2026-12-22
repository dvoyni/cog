// macOS's answers to platform info (api.md, Platform info; architecture.md, Platform info and device; base.h): beside
// what iOS reads alike, in base/apple/info.c, the OS version and the model from sysctl, and the RAM available from
// Mach's VM statistics.

#include "platform/builtin/base/base.h"

#include <mach/mach.h>
#include <stdio.h>

void cog_system_read_info(cog_system_info *info) {
    cog_apple_read_info(info);
    snprintf(info->os_name, sizeof info->os_name, "macOS");
    cog_apple_read_sysctl("kern.osproductversion", info->os_version, sizeof info->os_version);
    cog_apple_read_sysctl("hw.model", info->device_name, sizeof info->device_name);
}

// The pages free and inactive, which the system hands out without compressing or swapping others.
uint64_t cog_system_ram_available(void) {
    vm_statistics64_data_t stats;
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    mach_port_t host = mach_host_self();
    kern_return_t read = host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&stats, &count);
    mach_port_deallocate(mach_task_self(), host);
    if (read != KERN_SUCCESS) return 0;
    return ((uint64_t)stats.free_count + stats.inactive_count) * vm_kernel_page_size;
}
