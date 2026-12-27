// Platform info on macOS and iOS, what both read alike (api.md, Platform info and locale; architecture.md, Platform
// info and device; base.h): Apple as the vendor, the CPU's name, the logical cores and the total RAM from sysctl, and
// the language from CoreFoundation's preferred languages. Each system's own info file adds its name, version and model.
// And the process's memory, from Mach.

#include "platform/builtin/base/base.h"

#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach.h>
#include <stdio.h>
#include <sys/sysctl.h>

void cog_apple_read_sysctl(const char *name, char *to, size_t size) {
    if (sysctlbyname(name, to, &size, nullptr, 0) != 0) to[0] = '\0';
}

// A sysctl's number, 32 or 64 bits wide, which arm64 stores little-endian, or 0 where it cannot be read.
static uint64_t read_number(const char *name) {
    uint64_t value = 0;
    size_t size = sizeof value;
    return sysctlbyname(name, &value, &size, nullptr, 0) == 0 ? value : 0;
}

// The first of the user's preferred languages into to, or "" where there is none.
static void read_language(char *to, size_t size) {
    to[0] = '\0';
    CFArrayRef languages = CFLocaleCopyPreferredLanguages();
    if (!languages) return;
    if (CFArrayGetCount(languages) > 0 &&
        !CFStringGetCString(CFArrayGetValueAtIndex(languages, 0), to, (CFIndex)size, kCFStringEncodingUTF8))
        to[0] = '\0';
    CFRelease(languages);
}

void cog_apple_read_info(cog_system_info *info) {
    snprintf(info->device_vendor, sizeof info->device_vendor, "Apple");
    cog_apple_read_sysctl("machdep.cpu.brand_string", info->cpu_name, sizeof info->cpu_name);
    info->cpu_cores = (uint32_t)read_number("hw.logicalcpu");
    info->ram_total = read_number("hw.memsize");
    read_language(info->locale, sizeof info->locale);
}

// The physical footprint, by which iOS judges an app.
uint64_t cog_system_read_process_bytes(void) {
    task_vm_info_data_t memory;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    kern_return_t read = task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&memory, &count);
    return read == KERN_SUCCESS ? memory.phys_footprint : 0;
}
