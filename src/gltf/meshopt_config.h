// How cog compiles meshoptimizer, the files alone that unpack views, make tangents, simplify, and order triangles and
// vertices, from vendor/meshoptimizer/ as it is (architecture.md, Libraries): build.zig's vendor_libraries includes this ahead of each of its files, and
// meshopt.c, the one file that calls it, before its header.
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
#define meshopt_decodeFilterColor cog_meshopt_decodeFilterColor
#define meshopt_decodeFilterExp cog_meshopt_decodeFilterExp
#define meshopt_decodeFilterOct cog_meshopt_decodeFilterOct
#define meshopt_decodeFilterQuat cog_meshopt_decodeFilterQuat
#define meshopt_decodeIndexBuffer cog_meshopt_decodeIndexBuffer
#define meshopt_decodeIndexSequence cog_meshopt_decodeIndexSequence
#define meshopt_decodeIndexVersion cog_meshopt_decodeIndexVersion
#define meshopt_decodeVertexBuffer cog_meshopt_decodeVertexBuffer
#define meshopt_decodeVertexVersion cog_meshopt_decodeVertexVersion
#define meshopt_encodeFilterColor cog_meshopt_encodeFilterColor
#define meshopt_encodeFilterExp cog_meshopt_encodeFilterExp
#define meshopt_encodeFilterOct cog_meshopt_encodeFilterOct
#define meshopt_encodeFilterQuat cog_meshopt_encodeFilterQuat
#define meshopt_encodeIndexBuffer cog_meshopt_encodeIndexBuffer
#define meshopt_encodeIndexBufferBound cog_meshopt_encodeIndexBufferBound
#define meshopt_encodeIndexSequence cog_meshopt_encodeIndexSequence
#define meshopt_encodeIndexSequenceBound cog_meshopt_encodeIndexSequenceBound
#define meshopt_encodeIndexVersion cog_meshopt_encodeIndexVersion
#define meshopt_encodeVertexBuffer cog_meshopt_encodeVertexBuffer
#define meshopt_encodeVertexBufferBound cog_meshopt_encodeVertexBufferBound
#define meshopt_encodeVertexBufferLevel cog_meshopt_encodeVertexBufferLevel
#define meshopt_encodeVertexVersion cog_meshopt_encodeVertexVersion
#define meshopt_filterIndexBuffer cog_meshopt_filterIndexBuffer
#define meshopt_filterIndexBufferMulti cog_meshopt_filterIndexBufferMulti
#define meshopt_generateAdjacencyIndexBuffer cog_meshopt_generateAdjacencyIndexBuffer
#define meshopt_generateNormals cog_meshopt_generateNormals
#define meshopt_generatePositionRemap cog_meshopt_generatePositionRemap
#define meshopt_generateProvokingIndexBuffer cog_meshopt_generateProvokingIndexBuffer
#define meshopt_generateShadowIndexBuffer cog_meshopt_generateShadowIndexBuffer
#define meshopt_generateShadowIndexBufferMulti cog_meshopt_generateShadowIndexBufferMulti
#define meshopt_generateTangents cog_meshopt_generateTangents
#define meshopt_generateTessellationIndexBuffer cog_meshopt_generateTessellationIndexBuffer
#define meshopt_generateVertexRemap cog_meshopt_generateVertexRemap
#define meshopt_generateVertexRemapCustom cog_meshopt_generateVertexRemapCustom
#define meshopt_generateVertexRemapMulti cog_meshopt_generateVertexRemapMulti
#define meshopt_optimizeVertexCache cog_meshopt_optimizeVertexCache
#define meshopt_optimizeVertexCacheFifo cog_meshopt_optimizeVertexCacheFifo
#define meshopt_optimizeVertexCacheStrip cog_meshopt_optimizeVertexCacheStrip
#define meshopt_optimizeVertexCacheTable cog_meshopt_optimizeVertexCacheTable
#define meshopt_optimizeVertexFetch cog_meshopt_optimizeVertexFetch
#define meshopt_optimizeVertexFetchRemap cog_meshopt_optimizeVertexFetchRemap
#define meshopt_quantizeSnorm cog_meshopt_quantizeSnorm
#define meshopt_quantizeUnorm cog_meshopt_quantizeUnorm
#define meshopt_remapIndexBuffer cog_meshopt_remapIndexBuffer
#define meshopt_remapVertexBuffer cog_meshopt_remapVertexBuffer
#define meshopt_simplify cog_meshopt_simplify
#define meshopt_simplifyEdge cog_meshopt_simplifyEdge
#define meshopt_simplifyPoints cog_meshopt_simplifyPoints
#define meshopt_simplifyPrune cog_meshopt_simplifyPrune
#define meshopt_simplifyScale cog_meshopt_simplifyScale
#define meshopt_simplifySloppy cog_meshopt_simplifySloppy
#define meshopt_simplifyWithAttributes cog_meshopt_simplifyWithAttributes
#define meshopt_simplifyWithUpdate cog_meshopt_simplifyWithUpdate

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
