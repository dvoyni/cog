// Android's answers to platform info (api.md, Platform info and locale; architecture.md, Platform info and device;
// base.h): the version, the device, the SoC and the language are system properties, and the CPU's name, where the
// kernel gives one, and the RAM are read from /proc as on Linux, so a plain executable run through adb shell tells them
// too; the cores are those the system has, online or not.

#include "platform/builtin/base/base.h"
#include "platform/builtin/base/posix/proc.h"

#include <stdio.h>
#include <sys/system_properties.h>
#include <unistd.h>

// The value of the system property name into to, "" where it has none.
static void read_property(const char *name, char *to, size_t size) {
    char value[PROP_VALUE_MAX] = "";
    __system_property_get(name, value);
    snprintf(to, size, "%s", value);
}

// The SoC's maker and model, as "Mediatek MT6769V/CB", where the system names its model (API 31 and later), into to;
// "" where it does not.
static void read_soc_name(char *to, size_t size) {
    char maker[PROP_VALUE_MAX], model[PROP_VALUE_MAX];
    read_property("ro.soc.manufacturer", maker, sizeof maker);
    read_property("ro.soc.model", model, sizeof model);
    snprintf(to, size, "%s%s%s", *model ? maker : "", *maker && *model ? " " : "", model);
}

void cog_system_read_info(cog_system_info *info) {
    snprintf(info->os_name, sizeof info->os_name, "Android");
    read_property("ro.build.version.release", info->os_version, sizeof info->os_version);
    read_property("ro.product.manufacturer", info->device_vendor, sizeof info->device_vendor);
    read_property("ro.product.model", info->device_name, sizeof info->device_name);
    // arm64's kernels name no model; x86_64's, as the emulator's, do.
    if (!cog_proc_read_field("/proc/cpuinfo", "model name", info->cpu_name, sizeof info->cpu_name))
        read_soc_name(info->cpu_name, sizeof info->cpu_name);
    // Phones take cores offline and back as their load changes, so those online are a passing count.
    long cores = sysconf(_SC_NPROCESSORS_CONF);
    info->cpu_cores = cores > 0 ? (uint32_t)cores : 0;
    info->ram_total = cog_proc_read_memory_field("MemTotal");
    // The first of the user's languages, as Settings keeps it; the build's own where the user never chose one.
    read_property("persist.sys.locale", info->locale, sizeof info->locale);
    if (!*info->locale) read_property("ro.product.locale", info->locale, sizeof info->locale);
}

uint64_t cog_system_ram_available(void) {
    return cog_proc_read_memory_field("MemAvailable");
}
