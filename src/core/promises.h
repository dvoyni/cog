// What build.zig promises every cog source, checked where they compile: core/builtin/core.h and core/api.h include it, so a
// source including either checks it.

#ifndef COG_CORE_PROMISES_H
#define COG_CORE_PROMISES_H

static_assert(__STDC_VERSION__ >= 202311L, "cog's sources are C23");

#if defined(__wasm__) && !defined(COG_SINGLE_THREAD)
#error "the web build is always single-threaded"
#endif

#endif
