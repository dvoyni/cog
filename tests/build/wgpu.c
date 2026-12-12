// zig build check-wgpu: linked against libcog.a and the system libraries
// alone, wgpu-native answers with the pinned version. Given cog's dynamic
// library, it checks that the library exports no wgpu-native symbol.

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

// From wgpu.h, which vendor/ holds.
uint32_t wgpuGetVersion(void);

// 29.0.1.1, the version of the pinned fork release.
static const uint32_t pinned_version = 0x1D000101;

static void *exported(const char *library, const char *symbol) {
#ifdef _WIN32
    HMODULE handle = LoadLibraryA(library);
    return handle ? (void *)GetProcAddress(handle, symbol) : NULL;
#else
    void *handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    return handle ? dlsym(handle, symbol) : NULL;
#endif
}

int main(int argc, char **argv) {
    uint32_t version = wgpuGetVersion();
    if (version != pinned_version) {
        fprintf(stderr, "wgpuGetVersion: 0x%08X, want 0x%08X\n", version, pinned_version);
        return 1;
    }
    if (argc > 1 && exported(argv[1], "wgpuGetVersion")) {
        fprintf(stderr, "%s exports wgpuGetVersion\n", argv[1]);
        return 1;
    }
    return 0;
}
