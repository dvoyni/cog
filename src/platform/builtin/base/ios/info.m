// iOS's answers to platform info (api.md, Platform info; architecture.md, Platform info and device; base.h). Beside what
// macOS reads alike, in base/apple/info.c: the version from NSProcessInfo, which in the Simulator gives its runtime's
// where sysctl gives the Mac's; the model identifier from sysctl's hw.machine, or in the Simulator from its
// environment; and the RAM available as what the app may still use before iOS ends it, os_proc_available_memory, which
// is 0 in the Simulator, where no limit is set.

#import <Foundation/Foundation.h>

#include "platform/builtin/base/base.h"

#include <os/proc.h>
#include <stdio.h>
#include <stdlib.h>

void cog_system_read_info(cog_system_info *info) {
    cog_apple_read_info(info);
    snprintf(info->os_name, sizeof info->os_name, "iOS");
    NSOperatingSystemVersion version;
    @autoreleasepool {
        version = NSProcessInfo.processInfo.operatingSystemVersion;
    }
    // iOS's own form, as Settings shows it: "27.2", "18.1.1".
    snprintf(info->os_version, sizeof info->os_version, version.patchVersion ? "%ld.%ld.%ld" : "%ld.%ld",
             (long)version.majorVersion, (long)version.minorVersion, (long)version.patchVersion);
#if TARGET_OS_SIMULATOR
    const char *model = getenv("SIMULATOR_MODEL_IDENTIFIER");
    snprintf(info->device_name, sizeof info->device_name, "%s", model ? model : "");
#else
    cog_apple_read_sysctl("hw.machine", info->device_name, sizeof info->device_name);
#endif
}

uint64_t cog_system_ram_available(void) {
    return os_proc_available_memory();
}
