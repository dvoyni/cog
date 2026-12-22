// Linux's answers to platform info (api.md, Platform info and locale; architecture.md, Platform info and device;
// base.h): the version is uname's release, since distributions share no version, the device from DMI, or the device
// tree's model on arm64, the CPU's name from /proc/cpuinfo, the cores online, the RAM from /proc/meminfo, and the
// language from LC_ALL, LC_MESSAGES, then LANG.

#include "platform/builtin/base/base.h"
#include "platform/builtin/base/posix/proc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <unistd.h>

// The first line of the file at path into to, the newline and the spaces at its end dropped; "" where it cannot be
// read. The device tree's strings end in a NUL, which ends the line too.
static void read_first_line(const char *path, char *to, size_t size) {
    to[0] = '\0';
    FILE *file = fopen(path, "r");
    if (!file) return;
    if (!fgets(to, (int)size, file)) to[0] = '\0';
    fclose(file);
    size_t length = strcspn(to, "\n");
    while (length && to[length - 1] == ' ') length--;
    to[length] = '\0';
}

// The first of LC_ALL, LC_MESSAGES and LANG that is set, as the C library picks the messages' language, into to; ""
// where none is.
static void read_language(char *to, size_t size) {
    static const char *const names[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    to[0] = '\0';
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        const char *value = getenv(names[i]);
        if (value && *value) {
            snprintf(to, size, "%s", value);
            return;
        }
    }
}

void cog_system_read_info(cog_system_info *info) {
    snprintf(info->os_name, sizeof info->os_name, "Linux");
    struct utsname system;
    if (uname(&system) == 0) snprintf(info->os_version, sizeof info->os_version, "%s", system.release);
    read_first_line("/sys/class/dmi/id/sys_vendor", info->device_vendor, sizeof info->device_vendor);
    read_first_line("/sys/class/dmi/id/product_name", info->device_name, sizeof info->device_name);
    if (!*info->device_name) read_first_line("/proc/device-tree/model", info->device_name, sizeof info->device_name);
    cog_proc_read_field("/proc/cpuinfo", "model name", info->cpu_name, sizeof info->cpu_name);
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    info->cpu_cores = cores > 0 ? (uint32_t)cores : 0;
    info->ram_total = cog_proc_read_memory_field("MemTotal");
    read_language(info->locale, sizeof info->locale);
}

uint64_t cog_system_ram_available(void) {
    return cog_proc_read_memory_field("MemAvailable");
}
