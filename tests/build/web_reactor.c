// zig build check-web: a reactor linked from libcog.a as a game links game.wasm. Beside it, api_check's calls.c
// holds a table of every function in cog.h and cog_test.h; exporting the table keeps them all in the module, so
// whatever any of them reaches is checked for imports.

typedef void (*any_fn)(void);

extern any_fn const functions[];

__attribute__((export_name("functions"))) const any_fn *exported_functions(void) {
    return functions;
}
