// A stand-in for Binaryen's wasm-opt, which cogtool's tests give bundle web's --wasm-opt, so they need no Binaryen. It
// takes its command line as wasm-opt does, and refuses one without -O3 and --enable-simd. It writes the module with an
// empty custom section named "optimized" added, but for a module whose path holds "broken": of that it writes half the
// module, complains as wasm-opt does and exits with 1.

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *in_path = nullptr, *out_path = nullptr;
    bool optimizes = false, has_simd = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) out_path = argv[++i];
        else if (strcmp(argv[i], "-O3") == 0) optimizes = true;
        else if (strcmp(argv[i], "--enable-simd") == 0) has_simd = true;
        else if (argv[i][0] != '-') in_path = argv[i];
    }
    if (!in_path || !out_path || !optimizes || !has_simd) {
        fprintf(stderr, "wrong arguments\n");
        return 2;
    }
    static unsigned char module[4096];
    FILE *in = fopen(in_path, "rb");
    if (!in) return 2;
    size_t size = fread(module, 1, sizeof module, in);
    fclose(in);
    FILE *out = fopen(out_path, "wb");
    if (!out) return 2;
    bool is_broken = strstr(in_path, "broken");
    fwrite(module, 1, is_broken ? size / 2 : size, out);
    static const unsigned char section[] = {0, 10, 9, 'o', 'p', 't', 'i', 'm', 'i', 'z', 'e', 'd'};
    if (!is_broken) fwrite(section, 1, sizeof section, out);
    if (fclose(out) != 0) return 2;
    if (is_broken) fprintf(stderr, "[wasm-validator error in function 3] unexpected false\n");
    return is_broken;
}
