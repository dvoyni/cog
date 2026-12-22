// The library library_tests.c loads, as a store's is loaded: build.zig builds it, and the tests embed it.

#if defined(_WIN32)
__declspec(dllexport)
#else
__attribute__((visibility("default")))
#endif
int carried_get_answer(void);

int carried_get_answer(void) {
    return 42;
}
