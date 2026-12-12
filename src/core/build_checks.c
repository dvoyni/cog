// What build.zig promises every cog source, checked where they compile.

static_assert(__STDC_VERSION__ >= 202311L, "cog's sources are C23");

#if defined(__wasm__) && !defined(COG_SINGLE_THREAD)
#error "the web build is always single-threaded"
#endif
