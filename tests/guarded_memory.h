// Memory whose end is watched, for a test that a reader of files reads nothing past them: natively alone, since the web
// has no page that may not be touched.

#pragma once

#include <stdint.h>
#include <stdlib.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/mman.h>
#endif

// size bytes, a multiple of every system's page, with a page after them that may not be touched. Never freed.
static inline uint8_t *test_allocate_guarded(size_t size) {
    constexpr size_t page_size = 1 << 16;
#if defined(_WIN32)
    uint8_t *memory = VirtualAlloc(nullptr, size + page_size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD before;
    if (!memory || !VirtualProtect(memory + size, page_size, PAGE_NOACCESS, &before)) abort();
#else
    uint8_t *memory = mmap(nullptr, size + page_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED || mprotect(memory + size, page_size, PROT_NONE) != 0) abort();
#endif
    return memory;
}
