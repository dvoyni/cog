// core's private header: what core offers the other modules. Every cog source includes it, so it checks the build's promises too.

#ifndef COG_CORE_H
#define COG_CORE_H

// What build.zig promises every cog source, checked where they compile.

static_assert(__STDC_VERSION__ >= 202311L, "cog's sources are C23");

#if defined(__wasm__) && !defined(COG_SINGLE_THREAD)
#error "the web build is always single-threaded"
#endif

#endif // COG_CORE_H
