// How cog compiles meshoptimizer, the file that makes tangents alone, from vendor/meshoptimizer/ as it is
// (architecture.md, Libraries): build.zig's vendor_libraries includes this ahead of each of its files, and meshopt.c,
// the one file that calls it, before its header.
//
// It is C++, and needs no C++ library: its two operators, all that it takes from one, are meshopt.c's here. Each of its
// names is after cog, and so clashes with no copy a game links. check-vendor links such a copy beside cog's, and fails
// on a name left out; llvm-nm --extern-only --defined-only lists them, in Debug its templates' too.

#ifndef COG_GLTF_MESHOPT_CONFIG_H
#define COG_GLTF_MESHOPT_CONFIG_H

#include <stddef.h>

// Its asserts are left out in Debug too: a failed one writes to stderr, which the web has only through WASI.
#if defined(__cplusplus) && !defined(NDEBUG)
#define NDEBUG
#endif

#define meshopt cog_meshopt // its namespace
#define meshopt_Allocator cog_meshopt_Allocator
#define meshopt_generateNormals cog_meshopt_generateNormals
#define meshopt_generateTangents cog_meshopt_generateTangents

// meshopt.c's: meshoptimizer allocates through cog's allocator (architecture.md, Errors).
#ifdef __cplusplus
#define COG_MESHOPT_TEXT_OF(name) #name
#define COG_MESHOPT_TEXT(name) COG_MESHOPT_TEXT_OF(name)
#define COG_MESHOPT_SYMBOL(name) COG_MESHOPT_TEXT(__USER_LABEL_PREFIX__) name
void *operator new(size_t size) __asm__(COG_MESHOPT_SYMBOL("cog_meshopt_allocate"));
void operator delete(void *ptr) noexcept __asm__(COG_MESHOPT_SYMBOL("cog_meshopt_free"));
#else
void *cog_meshopt_allocate(size_t size);
void cog_meshopt_free(void *ptr);
#endif

#endif // COG_GLTF_MESHOPT_CONFIG_H
