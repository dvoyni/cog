// What Linux and Android both read from /proc: the fields of its "name : value" files, for platform info (proc.h), and
// the process's resident memory (base.h).

#include "platform/builtin/base/posix/proc.h"
#include "platform/builtin/base/base.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

bool cog_proc_read_field(const char *path, const char *name, char *to, size_t size) {
    FILE *file = fopen(path, "r");
    if (!file) return false;
    char line[512];
    size_t name_length = strlen(name);
    bool found = false;
    while (!found && fgets(line, sizeof line, file)) {
        if (strncmp(line, name, name_length) != 0) continue;
        const char *value = line + name_length;
        value += strspn(value, " \t");
        if (*value != ':') continue;
        value += 1 + strspn(value + 1, " \t");
        snprintf(to, size, "%.*s", (int)strcspn(value, "\n"), value);
        found = true;
    }
    fclose(file);
    return found;
}

uint64_t cog_proc_read_memory_field(const char *name) {
    char value[64];
    return cog_proc_read_field("/proc/meminfo", name, value, sizeof value) ? strtoull(value, nullptr, 10) * 1024 : 0;
}

// The second of statm's numbers, all in pages: those resident.
uint64_t cog_system_read_process_bytes(void) {
    FILE *file = fopen("/proc/self/statm", "r");
    if (!file) return 0;
    unsigned long long pages = 0;
    if (fscanf(file, "%*u %llu", &pages) != 1) pages = 0;
    fclose(file);
    return pages * (uint64_t)sysconf(_SC_PAGESIZE);
}
