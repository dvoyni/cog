// The fields of /proc's "name : value" files, such as /proc/cpuinfo and /proc/meminfo, as Linux and Android read them
// for platform info (architecture.md, Platform info and device): posix/proc.c's.

#ifndef COG_PLATFORM_POSIX_PROC_H
#define COG_PLATFORM_POSIX_PROC_H

#include <stddef.h>
#include <stdint.h>

// The value of the first "name : value" line of the file at path into to, its size bytes: whether there is one.
bool cog_proc_read_field(const char *path, const char *name, char *to, size_t size);

// A field of /proc/meminfo, given in kB, in bytes; 0 where it cannot be read.
uint64_t cog_proc_read_memory_field(const char *name);

#endif
