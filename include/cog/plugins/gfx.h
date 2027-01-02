// cog/plugins/gfx.h: gfx's api: the GPU's buffers, textures, samplers, atlases, fonts, shaders, pipelines, passes,
// drawing and readback. Transcribed from docs/api.md, gfx; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_GFX_H
#define COG_PUBLIC_GFX_H

#include "../core.h"
#include "../math.h"
#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

// Handles and formats
typedef struct cog_gfx_buffer   { uint64_t id; } cog_gfx_buffer;
typedef struct cog_gfx_texture  { uint64_t id; } cog_gfx_texture;
typedef struct cog_gfx_sampler  { uint64_t id; } cog_gfx_sampler;
typedef struct cog_gfx_shader   { uint64_t id; } cog_gfx_shader;
typedef struct cog_gfx_pipeline { uint64_t id; } cog_gfx_pipeline;

typedef enum cog_gfx_format {
    COG_GFX_FORMAT_NONE,
    COG_GFX_FORMAT_R8, COG_GFX_FORMAT_RG8, COG_GFX_FORMAT_RGBA8, COG_GFX_FORMAT_RGBA8_SRGB,
    COG_GFX_FORMAT_BGRA8, COG_GFX_FORMAT_BGRA8_SRGB, COG_GFX_FORMAT_RGB10A2,
    COG_GFX_FORMAT_R16F, COG_GFX_FORMAT_RG16F, COG_GFX_FORMAT_RGBA16F,
    COG_GFX_FORMAT_R32F, COG_GFX_FORMAT_RG32F, COG_GFX_FORMAT_RGBA32F, COG_GFX_FORMAT_R32U,
    COG_GFX_FORMAT_DEPTH16, COG_GFX_FORMAT_DEPTH32F, COG_GFX_FORMAT_DEPTH24_STENCIL8,
    COG_GFX_FORMAT_BC1, COG_GFX_FORMAT_BC1_SRGB, COG_GFX_FORMAT_BC4, COG_GFX_FORMAT_BC5,       // desktop
    COG_GFX_FORMAT_BC7, COG_GFX_FORMAT_BC7_SRGB,
    COG_GFX_FORMAT_ASTC_4X4, COG_GFX_FORMAT_ASTC_4X4_SRGB, COG_GFX_FORMAT_ASTC_6X6,            // mobile
    COG_GFX_FORMAT_ASTC_6X6_SRGB, COG_GFX_FORMAT_ASTC_8X8, COG_GFX_FORMAT_ASTC_8X8_SRGB,
} cog_gfx_format;

// Buffers
#define COG_GFX_BUFFER_ALL      0u          // every usage below the device has
#define COG_GFX_BUFFER_VERTEX   (1u << 0)
#define COG_GFX_BUFFER_INDEX    (1u << 1)
#define COG_GFX_BUFFER_UNIFORM  (1u << 2)
#define COG_GFX_BUFFER_STORAGE  (1u << 3)   // read-only or, in compute, read-write; decided by the WGSL declaration
#define COG_GFX_BUFFER_INDIRECT (1u << 4)   // draw and dispatch arguments, usually written by compute

// Textures
typedef enum cog_gfx_texture_type {
    COG_GFX_TEXTURE_2D, COG_GFX_TEXTURE_2D_ARRAY, COG_GFX_TEXTURE_CUBE, COG_GFX_TEXTURE_3D
} cog_gfx_texture_type;

#define COG_GFX_ALL_MIPS UINT32_MAX

typedef struct cog_gfx_texture_desc {
    cog_gfx_texture_type type;
    cog_gfx_format       format;
    cog_size             size;            // {0, 0}: follows the screen size (render targets only)
    float                screen_scale;    // for screen-sized textures; 0 = 1
    uint32_t             layers;          // array layers or 3D depth; 0 = 1; cube: 0 or 6, faces +X, -X, +Y, -Y, +Z, -Z
    uint32_t             mips;            // 0 = 1; COG_GFX_ALL_MIPS = full chain
    uint32_t             samples;         // 0 = 1; 4 = MSAA
    bool                 render_target;
    bool                 storage;         // writable from compute shaders
    cog_bytes            data;            // mip 0 of every layer, tightly packed, copied; optional; none for DEPTH32F, DEPTH24_STENCIL8 or MSAA
} cog_gfx_texture_desc;

typedef struct cog_gfx_texture_region {
    uint32_t mip, layer;   // layer: an array layer, a cube face or a 3D slice
    int32_t  x, y;
    cog_size size;   // {0, 0} = the whole mip level; compressed: whole blocks of its format, 4, 6 or 8 pixels a side
} cog_gfx_texture_region;

// Samplers
typedef enum cog_gfx_filter  { COG_GFX_FILTER_LINEAR, COG_GFX_FILTER_NEAREST } cog_gfx_filter;
typedef enum cog_gfx_address { COG_GFX_ADDRESS_REPEAT, COG_GFX_ADDRESS_CLAMP, COG_GFX_ADDRESS_MIRROR } cog_gfx_address;
typedef enum cog_gfx_compare {
    COG_GFX_COMPARE_DEFAULT, COG_GFX_COMPARE_NEVER, COG_GFX_COMPARE_LESS, COG_GFX_COMPARE_LESS_EQUAL,
    COG_GFX_COMPARE_EQUAL, COG_GFX_COMPARE_GREATER, COG_GFX_COMPARE_GREATER_EQUAL,
    COG_GFX_COMPARE_NOT_EQUAL, COG_GFX_COMPARE_ALWAYS,
} cog_gfx_compare;

typedef struct cog_gfx_sampler_desc {
    cog_gfx_filter  filter;        // magnification and minification
    cog_gfx_filter  mip_filter;
    cog_gfx_address address;       // u, v and w
    cog_gfx_compare compare;       // DEFAULT = none; set for shadow-map comparison samplers
    uint32_t        anisotropy;    // 0 or 1 = off; above 1 needs filter and mip_filter LINEAR
} cog_gfx_sampler_desc;

// Atlases
typedef struct cog_gfx_atlas  { uint64_t id; } cog_gfx_atlas;    // a resource
typedef struct cog_gfx_sprite { uint64_t id; } cog_gfx_sprite;   // an image in an atlas

typedef struct cog_gfx_atlas_desc {
    cog_gfx_format format;      // uncompressed: R8 (SDF, masks), RG8, RGBA8, RGBA8_SRGB, RGBA16F...
    cog_gfx_filter filter;      // how its sprites are sampled: LINEAR, or NEAREST for pixel art
    uint32_t       page_size;   // square pages, pixels; 0 = 2048; at most 8192
    uint32_t       mips;        // 0 = 1 (none); up to a page's full chain, a color format's but R32U's; N aligns
                                // sprites to 2^(N-1) pixels so no level bleeds, mips regenerated once a frame
    uint32_t       padding;     // pixels around each sprite, filled from its edges; at least what filtering and mips
                                // need, 1 and 2^(N-1); 0 = that
} cog_gfx_atlas_desc;

// An image file's as a texture, which its traits give too. NULL or all zero = defaults: an sRGB image, a full mip chain
typedef struct cog_gfx_image_desc {
    bool linear;    // it is data and not colour, such as a normal map: RGBA8, not RGBA8_SRGB, or a KTX2's format in its
                    // linear form, as BC4 and BC5 are always
    bool no_mips;   // mip 0 alone. Not read for a KTX2, whose own mips it has
} cog_gfx_image_desc;

// A prebaked atlas's. NULL or all zero = defaults: LINEAR, an sRGB image, no mips
typedef struct cog_gfx_atlas_image_desc {
    cog_gfx_filter filter;   // how its sprites are sampled: LINEAR, or NEAREST for pixel art
    bool           linear;   // the image is RGBA8, not RGBA8_SRGB, as cog_gfx_image_desc's linear says
    uint32_t       mips;     // what cog generates, mip 0 counted: 0 = 1 (none); COG_GFX_ALL_MIPS = full chain; more than
                             // the image's full chain fails the atlas. Not read for a KTX2, whose own mips it has. The
                             // sheet pads its sprites for N by 2^(N-1)
} cog_gfx_atlas_image_desc;

#define COG_GFX_SPRITE_NONE 0u
#define COG_GFX_SPRITE_WRAP (1u << 0)   // repeats seamlessly: its padding is filled from the opposite edges; a 9-slice
                                        // one repeats only its edges and centre, between its corners

// Which the traits of its image's file give too. NULL or all zero = defaults: no flags, pivot at the center, no 9-slice,
// its image's own size
typedef struct cog_gfx_sprite_desc {
    uint32_t   flags;        // COG_GFX_SPRITE_*
    cog_vec2   pivot;        // from the center, in sprite sizes, +Y up: (0, -0.5) = bottom center
    cog_insets nine_slice;   // design pixels from each edge that keep their size when stretched, shrunk alike to meet
                             // when drawn smaller than both together; all 0 = none
    float      scale;        // how many times its image's own pixels it draws at, 2 for art shrunk to half, which gives
                             // its design size; 0 = 1
} cog_gfx_sprite_desc;

// Makes a sprite's pixels from its decoded image: rgba, RGBA8, rows from the top, tightly packed, straight alpha, valid
// for the call. Gives the pixels, tightly packed in the atlas's format, from core_api->alloc, which gfx frees, and their
// size, the sprite's; NULL fails the sprite. Called in a background job item, so on any thread, and again by a reload.
typedef void *(*cog_gfx_image_transform_fn)(void *payload, const uint8_t *rgba, cog_size size, cog_size *out_size);

typedef struct cog_gfx_sprite_info {
    cog_gfx_atlas       atlas;
    uint32_t            layer;   // page
    cog_rect            uv;      // 0..1 within the page
    cog_size            size;    // its image's own pixels, which sprite_update takes; 0 until an image is decoded
    cog_size            design_size;   // the size it draws at where none is given, for laying out and drawing: size × its
                                 // desc's scale, each side rounded to a whole pixel, at least 1; 0 while size is
    cog_gfx_sprite_desc desc;    // as given
} cog_gfx_sprite_info;

// Fonts
typedef struct cog_gfx_font { uint64_t id; } cog_gfx_font;   // a resource

typedef enum cog_gfx_font_rendering {
    COG_GFX_FONT_SDF,      // distance field: sharp at any drawn size, cheap outlines
    COG_GFX_FONT_BITMAP,   // antialiased coverage: sharpest when drawn at raster_size
    COG_GFX_FONT_PIXEL,    // hard edges and nearest filtering: pixel fonts, crisp at whole multiples of raster_size
} cog_gfx_font_rendering;

typedef struct cog_gfx_font_desc {
    cog_gfx_font_rendering rendering;     // default SDF
    float                  raster_size;   // em size in pixels glyphs are rasterized at; 0 = 48 for SDF, 16 otherwise
    float                  max_outline;   // SDF: widest outline, in ems, which sets the field's spread; 0 = 1/8
} cog_gfx_font_desc;                      // NULL or zero = defaults

typedef enum cog_gfx_text_align {
    COG_GFX_TEXT_ALIGN_LEFT,
    COG_GFX_TEXT_ALIGN_CENTER,
    COG_GFX_TEXT_ALIGN_RIGHT,
} cog_gfx_text_align;

typedef struct cog_gfx_text_style {
    float              size;             // em size, in the caller's units: world units for text entities
    float              max_width;        // wraps at spaces and beside Chinese and Japanese characters, and is the block's width; 0 = only at '\n'
    cog_gfx_text_align align;
    float              line_height;      // times the font's line height; 0 = 1
    float              letter_spacing;   // extra advance of each character, in ems
    cog_vec2           pivot;            // as for sprites: from the block's center, in block sizes, +Y up
    uint32_t           mask;             // a code point laid out for each character, a line break too, as for a
                                         // password, the real ones never looked up; carets and info keep the real
                                         // string; 0 = none
    bool               markup;           // the string holds markers: `\i{food}` shows the icon gfx_api->icon_register
                                         // named food, `\l{ja}` has the letters after it come from the font
                                         // gfx_api->font_register named ja, until another, `\l{}` or the end, `\_` is
                                         // a space no line breaks at, and `\\` one backslash, so a player's own words
                                         // go into it with each backslash doubled. Any other backslash shows as
                                         // written, as does an icon or a font that cannot be shown, logged once for
                                         // each string and reason. Leave it off for a text field's text, whose player
                                         // types them. A mask reads none
} cog_gfx_text_style;

typedef struct cog_gfx_font_metrics { float ascent, descent, line_height; } cog_gfx_font_metrics;   // in ems: ascent above the baseline and descent below it, both positive; line_height between baselines

typedef struct cog_gfx_text_glyph {
    cog_gfx_sprite sprite;        // 0 for spaces; an icon's own, whose info names its atlas, not the font's
    cog_rect       rect;          // in the block, in the units of size
    uint32_t       byte_offset;   // of its code point, into the text, or of the marker that shows it or starts its run
} cog_gfx_text_glyph;

// Laid-out text as a resource, usable without scene: string and style, copied, laid out by font as
// gfx_api->font_layout_text lays them out, on the main thread before the next render. PENDING while its font's id, or a
// run's, loads and until every glyph it needs, fallbacks' and its icons' sprites included, is uploaded; READY then. An
// update keeps the layout before, READY, until the new one is whole. Once its font has failed or gone it is FAILED, and
// logged; but one in an id's handle or a sub-id's, which would fail its id with it, is READY, the font logged once: it
// draws nothing and measures 0, and an update lays it out again if the font is there by then.
typedef struct cog_gfx_text { uint64_t id; } cog_gfx_text;   // a resource

// A text measured, as a sprite's size is the sprite's: at once, on any thread, from the string and style last asked
// for, not from the layout drawn, kept until either changes, or what its markers name. Its measures are in the units of
// its style's size and max_width, so a height is lines times line height times size, and 0 while its font loads or once
// it has failed.
typedef struct cog_gfx_text_info {
    cog_gfx_font       font;
    cog_gfx_text_style style;            // as last asked for
    cog_vec2           size;             // at its style: max_width wide when it wraps
    cog_vec2           unwrapped_size;   // the exact string's, broken only at '\n', whatever max_width
    float              word_width;       // its widest word, what lies between two places a line may break: the least it wraps to with no word broken
    float              baseline;         // its first baseline, down from its top
    uint64_t           revision;         // moves on each change of its string, its style or what its markers name, and on nothing else
    const char        *string;           // UTF-8, as last asked for; valid until its string changes or it is destroyed
} cog_gfx_text_info;

// Carets, on the layout a text draws, in its units, once READY, and all 0 before: they stand between its characters,
// each a code point with the combining marks (Mn) after it, or an icon, and at its end; a run's marker, `\l{ja}`, is part
// of the character after it. An offset inside a character stands for the character's start, and one past the end, or in
// a run's marker with no character after it, for the end. A caret is 0 wide, at the pen, as high as its line.
typedef struct cog_gfx_text_line {
    uint32_t first, last;   // its first and last caret places, the last before its line break, before its last space where it wraps at one, after its last character where it breaks with none, or at the text's end
    uint32_t index;         // from 0 at the top
} cog_gfx_text_line;

// Shaders
typedef struct cog_gfx_slot { uint32_t group, binding; } cog_gfx_slot;

// Pipelines
// Named as in WebGPU. UNORM/SNORM read as floats 0..1 / -1..1; UINT/SINT as u32/i32; FLOAT16 as f32.
// No 3-component 8- or 16-bit formats. Every value fits in a byte (see cog_mesh_layout).
typedef enum cog_gfx_vertex_format {
    COG_GFX_VERTEX_NONE,
    COG_GFX_VERTEX_FLOAT32,   COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X4,
    COG_GFX_VERTEX_FLOAT16X2, COG_GFX_VERTEX_FLOAT16X4,
    COG_GFX_VERTEX_UNORM8X2,  COG_GFX_VERTEX_UNORM8X4,  COG_GFX_VERTEX_SNORM8X2,  COG_GFX_VERTEX_SNORM8X4,
    COG_GFX_VERTEX_UNORM16X2, COG_GFX_VERTEX_UNORM16X4, COG_GFX_VERTEX_SNORM16X2, COG_GFX_VERTEX_SNORM16X4,
    COG_GFX_VERTEX_UINT8X2,   COG_GFX_VERTEX_UINT8X4,   COG_GFX_VERTEX_SINT8X2,   COG_GFX_VERTEX_SINT8X4,
    COG_GFX_VERTEX_UINT16X2,  COG_GFX_VERTEX_UINT16X4,  COG_GFX_VERTEX_SINT16X2,  COG_GFX_VERTEX_SINT16X4,
    COG_GFX_VERTEX_UINT32,    COG_GFX_VERTEX_UINT32X2,  COG_GFX_VERTEX_UINT32X3,  COG_GFX_VERTEX_UINT32X4,
    COG_GFX_VERTEX_SINT32,    COG_GFX_VERTEX_SINT32X2,  COG_GFX_VERTEX_SINT32X3,  COG_GFX_VERTEX_SINT32X4,
    COG_GFX_VERTEX_UNORM10_10_10_2,
} cog_gfx_vertex_format;

typedef struct cog_gfx_vertex_attribute {
    uint32_t              location;   // @location in the shader, below 16; each used once in a pipeline
    cog_gfx_vertex_format format;     // NONE ends the list
    uint32_t              offset;
} cog_gfx_vertex_attribute;

typedef struct cog_gfx_vertex_layout {
    uint32_t            stride;        // 0 = buffer slot unused; a multiple of 4 holding every attribute
    bool                per_instance;
    bool                per_draw;      // every vertex and instance reads the buffer's first element, of stride bytes; not with per_instance
    cog_gfx_vertex_attribute attributes[8];
} cog_gfx_vertex_layout;

typedef enum cog_gfx_primitive {
    COG_GFX_TRIANGLES, COG_GFX_TRIANGLE_STRIP, COG_GFX_LINES, COG_GFX_LINE_STRIP, COG_GFX_POINTS
} cog_gfx_primitive;

typedef enum cog_gfx_cull  { COG_GFX_CULL_NONE, COG_GFX_CULL_BACK, COG_GFX_CULL_FRONT } cog_gfx_cull;

// Colour: ALPHA src·α + dst·(1−α); PREMULTIPLIED src + dst·(1−α); ADD src·α + dst; MULTIPLY src·dst.
// Alpha: α + dst·(1−α) for ALPHA and PREMULTIPLIED; the target's own for ADD and MULTIPLY.
typedef enum cog_gfx_blend {
    COG_GFX_BLEND_NONE, COG_GFX_BLEND_ALPHA, COG_GFX_BLEND_PREMULTIPLIED, COG_GFX_BLEND_ADD, COG_GFX_BLEND_MULTIPLY
} cog_gfx_blend;

typedef struct cog_gfx_pipeline_desc {
    cog_gfx_shader        shader;
    const char           *vertex;          // entry points, copied
    const char           *fragment;        // NULL = depth only, e.g. shadow maps; colour targets given are left as they are
    const char           *compute;         // set = a compute pipeline; vertex, fragment and everything below are ignored
    cog_gfx_vertex_layout buffers[4];      // per vertex buffer slot
    cog_gfx_primitive     primitive;
    cog_gfx_cull          cull;
    bool                  front_clockwise; // true = faces wound clockwise are in front, as a mirrored mesh's are; false = counter-clockwise
    cog_gfx_format        color[4];        // target formats; NONE = unused; at least one, or a depth
    cog_gfx_blend         blend[4];        // an R32U target takes only NONE
    cog_gfx_format        depth;           // NONE = no depth
    cog_gfx_compare       depth_compare;   // DEFAULT = LESS
    bool                  depth_write;
    float                 depth_bias, depth_bias_slope;   // triangles only
    uint32_t              samples;         // 0 = 1; 1 or 4; must match the targets
    bool alpha_to_coverage;
    uint32_t unwritten; // colour targets not written, a bit each
} cog_gfx_pipeline_desc;

// Passes
typedef struct cog_gfx_attachment {
    cog_gfx_texture texture;   // a render-target texture, or the render callback's target
    uint32_t        mip;
    uint32_t        layer;     // array layer, cube face (+X, -X, +Y, -Y, +Z, -Z) or 3D slice
    cog_gfx_texture resolve;   // MSAA: texture to resolve into, at mip and layer; 0 = none
    bool            keep;      // false: clear first; true: keep the contents
    cog_vec4        clear;     // clear color; for depth, clear.x
    bool            discard;   // not stored at the pass end
} cog_gfx_attachment;

typedef struct cog_gfx_pass {
    cog_gfx_attachment color[4];   // unused ones have texture 0
    cog_gfx_attachment depth;      // texture 0 = no depth
} cog_gfx_pass;

// Drawing
// One binding: set exactly one of buffer, texture, sampler, data.
typedef struct cog_gfx_bind {
    cog_gfx_buffer  buffer;           // uniform or storage buffer
    uint64_t        offset, size;     // range of buffer; size 0 = to the end
    cog_gfx_texture texture;          // sampled or storage texture
    cog_gfx_sampler sampler;
    cog_bytes       data;             // small uniform data, copied into the frame's uniform memory
} cog_gfx_bind;

typedef enum cog_gfx_index_format { COG_GFX_INDEX_U16, COG_GFX_INDEX_U32 } cog_gfx_index_format;

#ifndef __cplusplus
#define COG_GFX_SET_GROUP(group, ...) \
    cog_gfx_api_get()->set_group((group), (cog_gfx_bind[]){ __VA_ARGS__ }, \
                                 sizeof((cog_gfx_bind[]){ __VA_ARGS__ }) / sizeof(cog_gfx_bind))
#else
#define COG_GFX_SET_GROUP(group, ...) \
    do { \
        const cog_gfx_bind cog_gfx_set_group_binds_[] = { __VA_ARGS__ }; \
        cog_gfx_api_get()->set_group((group), cog_gfx_set_group_binds_, \
                                     sizeof(cog_gfx_set_group_binds_) / sizeof(cog_gfx_bind)); \
    } while (0)
#endif

// Readback
typedef struct cog_gfx_readback { uint64_t id; } cog_gfx_readback;

typedef enum cog_gfx_readback_state {
    COG_GFX_READBACK_PENDING, COG_GFX_READBACK_READY, COG_GFX_READBACK_FAILED
} cog_gfx_readback_state;

// What other plugins reach
// gfx's resource types, which gfx_api->resource_type gives: a handle's type checked, and its object got, with
// core_api->resource_object.
typedef enum cog_gfx_resource {
    COG_GFX_RESOURCE_BUFFER, COG_GFX_RESOURCE_TEXTURE, COG_GFX_RESOURCE_SAMPLER, COG_GFX_RESOURCE_ATLAS,
    COG_GFX_RESOURCE_SPRITE, COG_GFX_RESOURCE_FONT, COG_GFX_RESOURCE_TEXT, COG_GFX_RESOURCE_SHADER,
    COG_GFX_RESOURCE_PIPELINE,
} cog_gfx_resource;

// What the pass begun draws into, which the pipelines set in it must match: each colour attachment's format, NONE for
// none, the depth attachment's, NONE for none, and their samples.
typedef struct cog_gfx_targets {
    cog_gfx_format color[4];
    cog_gfx_format depth;
    uint32_t       samples;
} cog_gfx_targets;

// A resource holding GPU objects of the device, listed for a device loss with gfx_api->made_add: released by release,
// which says whether the resource is lost, false where it made its objects again on the new device.
typedef struct cog_gfx_made {
    struct cog_gfx_made *prev, *next;   // NULL while not listed
    uint64_t             handle;
    void                *object;
    bool               (*release)(void *object);
} cog_gfx_made;

// A shader's reflection: what its preprocessed WGSL declares, read at the level of declarations.
typedef enum cog_wgsl_kind {
    COG_WGSL_UNIFORM,              // var<uniform>
    COG_WGSL_STORAGE_READ,         // var<storage> or var<storage, read>
    COG_WGSL_STORAGE_READ_WRITE,   // var<storage, read_write>
    COG_WGSL_TEXTURE,              // sampled: texture_2d<f32>, texture_depth_cube, texture_multisampled_2d<u32>...
    COG_WGSL_STORAGE_TEXTURE,      // texture_storage_2d<rgba8unorm, write>, its _2d_array and _3d
    COG_WGSL_SAMPLER,              // sampler, filtering: declarations don't show how a texture is sampled
    COG_WGSL_SAMPLER_COMPARISON,   // sampler_comparison
} cog_wgsl_kind;

typedef enum cog_wgsl_dimension {   // a texture's or storage texture's view dimension
    COG_WGSL_NO_DIMENSION, COG_WGSL_2D, COG_WGSL_2D_ARRAY, COG_WGSL_CUBE, COG_WGSL_3D,
} cog_wgsl_dimension;

// A sampled texture's sample type. An f32 one is filterable, since declarations don't show how it is sampled, but a
// multisampled one, which WebGPU never filters.
typedef enum cog_wgsl_sample {
    COG_WGSL_NO_SAMPLE, COG_WGSL_F32, COG_WGSL_I32, COG_WGSL_U32,
    COG_WGSL_DEPTH,   // texture_depth_*
} cog_wgsl_sample;

typedef enum cog_wgsl_texel {   // a storage texture's texel format: WGSL's own, which every device takes
    COG_WGSL_NO_TEXEL,
    COG_WGSL_RGBA8UNORM, COG_WGSL_RGBA8SNORM, COG_WGSL_RGBA8UINT, COG_WGSL_RGBA8SINT,
    COG_WGSL_RGBA16UINT, COG_WGSL_RGBA16SINT, COG_WGSL_RGBA16FLOAT,
    COG_WGSL_R32UINT, COG_WGSL_R32SINT, COG_WGSL_R32FLOAT,
    COG_WGSL_RG32UINT, COG_WGSL_RG32SINT, COG_WGSL_RG32FLOAT,
    COG_WGSL_RGBA32UINT, COG_WGSL_RGBA32SINT, COG_WGSL_RGBA32FLOAT,
    COG_WGSL_BGRA8UNORM,
} cog_wgsl_texel;

typedef enum cog_wgsl_access { COG_WGSL_NO_ACCESS, COG_WGSL_READ, COG_WGSL_WRITE, COG_WGSL_READ_WRITE } cog_wgsl_access;

typedef struct cog_wgsl_binding {
    uint32_t           group, binding;
    const char        *name;
    cog_wgsl_kind      kind;
    const char        *type;           // as declared, without spaces: "Camera", "array<vec4f>", "texture_2d<f32>", "sampler"
    cog_wgsl_dimension dimension;      // a texture's or storage texture's, NO_DIMENSION for the other kinds
    cog_wgsl_sample    sample;         // a texture's, NO_SAMPLE for the other kinds
    bool               multisampled;   // a texture's
    cog_wgsl_texel     format;         // a storage texture's, NO_TEXEL for the other kinds
    cog_wgsl_access    access;         // a storage texture's, NO_ACCESS for the other kinds
} cog_wgsl_binding;

typedef enum cog_wgsl_stage { COG_WGSL_VERTEX, COG_WGSL_FRAGMENT, COG_WGSL_COMPUTE } cog_wgsl_stage;

typedef struct cog_wgsl_input {
    uint32_t    location;
    const char *name;   // the parameter's, or the struct member's
    const char *type;   // as declared, without spaces
} cog_wgsl_input;

typedef struct cog_wgsl_entry {
    cog_wgsl_stage        stage;
    const char           *name;
    const cog_wgsl_input *inputs;   // a vertex entry point's @location parameters and struct members, in order; none for the other stages
    uint32_t              input_count;
} cog_wgsl_entry;

// What a uniform's field holds.
typedef enum cog_wgsl_scalar {
    COG_WGSL_NO_SCALAR,   // a matrix, a struct, or an array of either or of arrays: not to be set by its name
    COG_WGSL_SCALAR_F32, COG_WGSL_SCALAR_I32, COG_WGSL_SCALAR_U32
} cog_wgsl_scalar;

// A field of a uniform's struct, one that came by an #include too; or a uniform that is no struct, as one field of its
// own name, at 0. A struct within a struct is one field, NO_SCALAR. Where cog cannot work out how a uniform lies, as
// where an array's count is more than integers and consts under + - * /, each of its fields is NO_SCALAR, all else but
// its slot and name 0.
typedef struct cog_wgsl_field {
    uint32_t        group, binding;   // its uniform's
    const char     *name;
    cog_wgsl_scalar scalar;
    uint32_t        components;     // 1, or 2 to 4 for a vector; 0 = NO_SCALAR
    uint32_t        offset;         // from the uniform's start, in bytes
    uint32_t        count;          // an array's; 0 = no array
    uint32_t        stride;         // bytes from one item of an array to the next; 0 = no array
    uint32_t        uniform_size;   // the whole uniform's, in bytes
} cog_wgsl_field;

// A name that a shader's source, or anything it includes, tests in an #if, or gives a default to by a #const.
typedef struct cog_wgsl_flag {
    const char *name;
    bool        has_value;   // a #const's: given as "NAME=VALUE"
} cog_wgsl_flag;

typedef struct cog_wgsl_reflection {
    const cog_wgsl_binding *bindings;   // the module-scope variables with @group and @binding, in the order declared
    uint32_t                binding_count;
    const cog_wgsl_entry   *entries;    // the @vertex, @fragment and @compute functions, in the order declared
    uint32_t                entry_count;
    uint32_t                group_count;   // groups 0 to the last a binding is in, a bind group layout each; 0 for none
    const char             *error;         // NULL, or the declaration it cannot read, and why
    uint32_t                error_line;    // the module's line of it, from 1
    cog_arena              *arena;         // holds all of it
    const cog_wgsl_field   *fields;        // every uniform's, in the order declared
    uint32_t                field_count;
    const cog_wgsl_flag    *flags;         // each once, in the order first met
    uint32_t                flag_count;
} cog_wgsl_reflection;

// What the objects of gfx's sprite, atlas and font resources begin with, published for the inline readers after the
// struct, which read them from the object core_api->resource_object gives for the type gfx_api->resource_type gives.
typedef struct cog_gfx_sprite_head {
    uint32_t            placed;   // 0 until the sprite is placed in its atlas, then 1, for good, atomically
    cog_gfx_sprite_info info;     // once placed
} cog_gfx_sprite_head;

typedef struct cog_gfx_atlas_head {
    cog_gfx_texture texture;   // as gfx_api->atlas_get_texture gives it
    cog_gfx_filter  filter;
} cog_gfx_atlas_head;

typedef struct cog_gfx_face cog_gfx_face;   // a font file's face, gfx's own

// How a font rasterizes its glyphs: its face, NULL if its file could not be read; its rendering; the pixels to its em;
// and the spread of its SDF, in pixels.
typedef struct cog_gfx_font_face {
    const cog_gfx_face    *face;
    cog_gfx_font_rendering rendering;
    float                  raster_size;
    float                  spread;
} cog_gfx_font_face;

// A place a caret stands in a text's layout: before a character, at the text's end, or at the end of a line broken
// with no space, after its last character.
typedef struct cog_gfx_caret_place {
    uint32_t offset;   // the character's byte offset, the string's length at its end, or the next line's first
    uint32_t line;     // the line it is on, from 0 at the top
    float    x;        // its pen, the place's own character's kerning taken, in the block placed, in the text's units
} cog_gfx_caret_place;

// Where a glyph's sprite lies in its font's atlas, which it keeps for good: all 0 for a glyph that draws nothing, an
// icon, and one not uploaded yet as it was laid out, whose sprite tells it.
typedef struct cog_gfx_glyph_place {
    cog_rect uv;
    uint32_t layer;
} cog_gfx_glyph_place;

// A text's whole layout, which never changes once whole: its glyphs, and its caret places, every character's start
// and the text's end, by offset and so line by line, every line holding one at least. A line broken with no space
// ends with a place at the offset the next line starts at, which stands for that next line's start.
typedef struct cog_gfx_text_layout {
    cog_gfx_font                font;          // the text's font, which laid it out; 0 where it had failed or gone
    uint64_t                    generation;    // 1 for the text's first whole layout, and one more for each after
    uint32_t                    refs;          // its text's and each gfx_api->text_hold_layout's, atomically
    float                       top, line_height;   // its block's top, +Y up, and each line's height, in the text's units
    uint32_t                    place_count;   // 0 only where its font failed or went before it was laid out
    const cog_gfx_caret_place  *places;
    uint32_t                    count;
    const cog_gfx_text_glyph   *glyphs;        // as gfx_api->font_layout_text gives them
    const cog_gfx_glyph_place  *glyph_places;  // one for each glyph
} cog_gfx_text_layout;

// What the system's window gives gfx to draw into, for gfx_api->open_window: its native surface, and its size now.
typedef struct cog_gfx_window {
    void     *metal_layer;       // macOS and iOS: the CAMetalLayer the window's view hosts
    void     *xlib_display;      // Linux on X11: the window's Display, opened after XInitThreads
    uint64_t  xlib_window;       // and its Window
    void     *wayland_display;   // Linux on Wayland: the window's wl_display
    void     *wayland_surface;   // and its wl_surface
    void     *hwnd, *hinstance;  // Windows: the window's HWND, and the HINSTANCE of the module that registered its class
    void     *android_window;    // Android: the activity's ANativeWindow
    cog_size (*pixels)(void);    // the window's drawable size in pixels now
} cog_gfx_window;

typedef struct cog_gfx_api {
    // Handles and formats.
    COG_THREADSAFE bool (*is_format_supported)(cog_gfx_format format);   // false until the device exists; compressed formats vary by device
    COG_THREADSAFE cog_gfx_format (*get_screen_format)(void);   // BGRA8_SRGB or RGBA8_SRGB by platform; NONE until the window exists, or a test's offscreen target

    // Event: the GPU device was lost and recreated, at the start of the first update after the new device exists,
    // before the update callback; the frame of the loss renders nothing. Managed resources reload by themselves;
    // unmanaged ones are lost, and the game creates them again into the same handles; until then, calls with them do
    // nothing. Atlases keep their sprites: managed ones come back through their ids, and the game refills unmanaged
    // ones with gfx_api->sprite_update, but for a prebaked atlas's, which come back with its image: an unmanaged one's
    // the game gives again with gfx_api->atlas_create_image into the same handle. Font atlases are refilled by their
    // fonts. Changes made after loading (buffer, texture, sprite and mesh updates, what the GPU wrote) are lost with
    // the device: make them again here. Updates to a resource still reloading are held and applied after its loader's
    // data.
    COG_THREADSAFE void (*on_lost)(cog_event_fn fn, void *payload);

    // Buffers.
    // usage: COG_GFX_BUFFER_* flags, or COG_GFX_BUFFER_ALL. A device without indirect execution, as the iOS Simulator's
    // Metal is, fails an INDIRECT buffer, its reason logged, and makes an ALL one, as a "*.bin" file's, without
    // INDIRECT, silently: indirect draws and dispatches refuse it there. The web's device has indirect execution.
    // data: initial contents, copied; size is data.size. data.ptr NULL = zero-filled buffer of data.size bytes.
    COG_THREADSAFE cog_gfx_buffer (*buffer_create)(cog_resource res, uint32_t usage, cog_bytes data);
    // Writes data, copied, at offset: both offset and data.size multiples of 4, within the buffer. An update to a
    // buffer still loading, or reloading, is held and applied after its loader's data, in order.
    COG_THREADSAFE void (*buffer_update)(cog_gfx_buffer buffer, uint64_t offset, cog_bytes data);
    COG_THREADSAFE cog_gfx_buffer (*buffer_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*buffer_destroy)(cog_gfx_buffer buffer);   // freed once the GPU is done with it

    // Textures.
    // Returns 0 for a desc WebGPU forbids: a compressed render target, storage or MSAA texture; MSAA other than a 2D
    // render target of one mip; storage in an sRGB, depth or other format no storage texture takes; 3D in a compressed
    // or depth format; compressed sizes off whole blocks of the format, 4, 6 or 8 pixels a side, though a mip below
    // the top may end inside one, stored whole. Size {0, 0} follows the screen, the window or a test's offscreen
    // target, times screen_scale, made again at each resize under the same handle, cleared: only for a render target
    // that is no cube, of one mip and no data, and 0 for a screen_scale below 0. Until there is a screen, its size
    // reads {0, 0}.
    COG_THREADSAFE cog_gfx_texture (*texture_create)(cog_resource res, const cog_gfx_texture_desc *desc);
    // From an image file, copied, read by the decoders the game registered: RGBA8_SRGB, full mip chain, but as desc
    // says. Decoded in the background: PENDING, of size {0, 0}, until then, and FAILED, logged with its id, if it does
    // not decode, or if no registered decoder takes it, naming the call to add. An empty file returns 0.
    // A KTX2's blocks are uploaded as they are, in its format, BC1, BC4, BC5, BC7 or ASTC 4x4, 6x6 or 8x8, with the mips
    // it holds and no others: desc's linear says which form, sRGB or not, whatever the file says, but for BC4 and BC5,
    // which are linear always. It fails, naming the format, where is_format_supported is false for it.
    COG_THREADSAFE cog_gfx_texture (*texture_create_image)(cog_resource res, cog_bytes file, const cog_gfx_image_desc *desc);
    // Reads the traits of the image at path, a loader's traits or "<path>.traits" read by fs_api->resource_read, into
    // desc: JSON, {"linear": true, "mips": false}, each left out leaving desc's own. traits.ptr NULL, as where there
    // are none, leaves it whole. What cog does not know is skipped, logged as a warning with its line, but for a game's
    // own traits, under "game", and a sprite's, "scale", "pivot", "nine_slice" and "wrap". False where they are no JSON
    // or hold a wrong value: res's id has failed, logged with the traits' path and the line, desc is of no use, and a
    // create into the id makes nothing.
    COG_THREADSAFE bool (*image_read_traits)(cog_resource res, const char *path, cog_bytes traits, cog_gfx_image_desc *desc);
    // Writes data, tightly packed and copied, into region (NULL: the whole of mip 0, layer 0). DEPTH16 takes a whole
    // mip at a time; DEPTH32F, DEPTH24_STENCIL8 and MSAA textures take none. An update to a texture still loading, or
    // reloading, is held and applied after its loader's data, in order.
    COG_THREADSAFE void (*texture_update)(cog_gfx_texture texture, const cog_gfx_texture_region *region, cog_bytes data);
    // Fills every mip below mip 0, of each layer, from the one above, averaged in linear space. Queued in order with
    // the texture's updates, and like them applied before the frame's draws. A compressed, integer, depth, MSAA or 3D
    // texture takes none: it does nothing and sets the last error.
    COG_THREADSAFE void (*texture_generate_mips)(cog_gfx_texture texture);
    COG_THREADSAFE cog_size (*texture_get_size)(cog_gfx_texture texture);   // current size, also for screen-sized
    COG_THREADSAFE cog_resource_state (*texture_get_state)(cog_gfx_texture texture);   // PENDING while an image decodes; FAILED if it did not
    COG_THREADSAFE cog_gfx_texture (*texture_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*texture_destroy)(cog_gfx_texture texture);

    // Samplers.
    COG_THREADSAFE cog_gfx_sampler (*sampler_create)(cog_resource res, const cog_gfx_sampler_desc *desc);
    COG_THREADSAFE cog_gfx_sampler (*sampler_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*sampler_destroy)(cog_gfx_sampler sampler);

    // Atlases.
    COG_THREADSAFE cog_gfx_atlas (*atlas_create)(cog_resource res, const cog_gfx_atlas_desc *desc);
    COG_THREADSAFE cog_gfx_texture (*atlas_get_texture)(cog_gfx_atlas atlas);   // 2D array, a layer per page; same handle as it grows; destroyed with the atlas, never on its own
    COG_THREADSAFE cog_gfx_atlas (*atlas_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*atlas_destroy)(cog_gfx_atlas atlas);   // and its sprites

    // A prebaked atlas: its pixels are one image, a sheet packed ahead by the game's own tool, its one page, and its
    // sprites rectangles of it. file: any image texture_create_image takes, copied and decoded in the background; one
    // that does not decode fails the atlas and its sprites, logged. The pixels never change: the inserts below and
    // sprite_update refuse it. What cog fills in an atlas it packs is the tool's to bake in: the border around each
    // sprite, from its own edges, or a WRAP one's from its opposite edges, 1 pixel, or 2^(N-1) for N mips. Several
    // sheets are several atlases. After a device loss a managed one's id is loaded again, and an unmanaged one is
    // created again into its handle by the game: either keeps its handle, sprites, rectangles and first desc, and an
    // image of another size, or a KTX2 of another format or other mips, fails it.
    COG_THREADSAFE cog_gfx_atlas (*atlas_create_image)(cog_resource res, cog_bytes file, const cog_gfx_atlas_image_desc *desc);
    // A sprite of a prebaked atlas: rect, whole pixels of its image from the top left. Copies nothing. At any time,
    // before the image has decoded or after: until then its size is 0, and it reads PENDING until the image is
    // uploaded; a rect that leaves the image fails it, logged. 0 for a rect of parts of pixels or of a side below 1,
    // and for an atlas cog packs, whose sprite fails instead where the atlas's id still loads. Destroying the sprite
    // forgets its rect and changes no pixel. After a device loss it reads PENDING until its atlas's image is back; a
    // managed one's id is loaded again, and another rect then fails it.
    COG_THREADSAFE cog_gfx_sprite (*atlas_add_region)(cog_resource res, cog_gfx_atlas atlas, cog_rect rect,
        const cog_gfx_sprite_desc *desc);

    // pixels: tightly packed, in the atlas format. Returns at once; the upload follows. Placed on the first page with
    // room for it, adding a page when none has; 0 for a sprite larger than a page, and once all 256 pages are full.
    // This, the two below and atlas_add_region return 0 for a scale below 0 or not finite. A design size above 65535 a
    // side returns 0 here, and in those fails the sprite, logged.
    // res: a sprite is a resource, managed in an id's handle and unmanaged in one from core_api->new_resource_id; its
    // atlas may be another id's.
    COG_THREADSAFE cog_gfx_sprite (*atlas_insert)(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size,
        const cog_gfx_sprite_desc *desc);
    // file: an image, decoded in the background, as texture_create_image's is, into an atlas of 8-bit channels (R8, RG8,
    // RGBA8 or BGRA8, sRGB or not), its channels kept in order (R, RG or RGBA). Placed once decoded: until then its size
    // is 0 and it reads PENDING. A KTX2 has no pixels, so it fails the sprite, here and below: atlas_create_image takes
    // it.
    COG_THREADSAFE cog_gfx_sprite (*atlas_insert_image)(cog_resource res, cog_gfx_atlas atlas, cog_bytes file,
        const cog_gfx_sprite_desc *desc);
    // atlas_insert_image, but the sprite is what transform makes of the decoded image, in a background job item: its
    // size, and pixels in the atlas's format, so any uncompressed atlas takes one. NULL, or a size larger than a page,
    // fails the sprite, logged. desc describes the sprite made: its pivot, nine_slice and scale are that sprite's,
    // not the file's. payload is not copied: it stays valid until the sprite reads READY or FAILED, and where the
    // sprite, its id or its atlas goes while it is PENDING, for good, since a transform may still be running.
    COG_THREADSAFE cog_gfx_sprite (*atlas_insert_image_transformed)(cog_resource res, cog_gfx_atlas atlas, cog_bytes file,
        cog_gfx_image_transform_fn transform, void *payload,
        const cog_gfx_sprite_desc *desc);
    // A transform for an R8 atlas alone, ready to pass above, or for a transform of the game's own to call: the image's
    // SDF, the distance to the edge of its alpha, inside from half up. payload: const float *, the spread, above 0: how
    // far the field reaches, in the image's pixels. A side of the field is half the image's, rounded up, plus the
    // spread, rounded up, which leaves the spread's room past every side of the image. A byte of it is 128 on the edge,
    // 0 the spread or more outside it and 255 the spread or more inside it.
    COG_THREADSAFE void *(*image_make_sdf)(void *payload, const uint8_t *rgba, cog_size size, cog_size *out_size);
    // image_read_traits for a sprite, whose loader is a game's own, since only a game knows its atlas: {"scale": 2,
    // "pivot": [0, -0.5], "nine_slice": [6, 6, 6, 6], "wrap": true}, "nine_slice" being the left, top, right and bottom,
    // in design pixels, and "wrap" COG_GFX_SPRITE_WRAP. What it skips silently is a texture's, "linear" and "mips".
    COG_THREADSAFE bool (*sprite_read_traits)(cog_resource res, const char *path, cog_bytes traits, cog_gfx_sprite_desc *desc);
    COG_THREADSAFE cog_gfx_sprite (*sprite_get)(const char *id);   // loads on first use; 0 if the id holds another type
    // pixels: in the atlas format, of its info's size, not the design size. An update of a sprite not placed yet, its
    // image decoding or its atlas loading, is held and applied in order once it is placed, its size checked then.
    // Refused for a prebaked atlas's.
    COG_THREADSAFE void (*sprite_update)(cog_gfx_sprite sprite, cog_bytes pixels);   // refills an unmanaged sprite after device loss
    COG_THREADSAFE void (*sprite_destroy)(cog_gfx_sprite sprite);   // frees its space once its writes have landed

    COG_THREADSAFE cog_gfx_sprite_info (*sprite_get_info)(cog_gfx_sprite sprite);
    COG_THREADSAFE cog_resource_state (*sprite_get_state)(cog_gfx_sprite sprite);   // PENDING while an image decodes or, after device loss, until refilled; FAILED if that fails

    // Fonts.
    COG_THREADSAFE cog_gfx_font (*font_create)(cog_resource res, cog_bytes file, const cog_gfx_font_desc *desc);   // copied
    // image_read_traits for a font: {"rendering": "sdf", "raster_size": 48, "max_outline": 0.125}, "rendering" being
    // "sdf", "bitmap" or "pixel", and the numbers cog_gfx_font_desc's.
    COG_THREADSAFE bool (*font_read_traits)(cog_resource res, const char *path, cog_bytes traits, cog_gfx_font_desc *desc);
    COG_THREADSAFE cog_gfx_font (*font_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*font_destroy)(cog_gfx_font font);   // and its atlas
    // For the glyphs font lacks, drawn from font's atlas; chains. 0 removes it; one closing a cycle is refused.
    // An id's font may be one, loaded or not, giving glyphs while loaded; any other destroyed leaves every chain, its
    // own fallback taking its place.
    COG_THREADSAFE void (*font_set_fallback)(cog_gfx_font font, cog_gfx_font fallback);
    COG_THREADSAFE cog_gfx_atlas (*font_get_atlas)(cog_gfx_font font);
    COG_THREADSAFE cog_resource_state (*font_get_state)(cog_gfx_font font);   // FAILED if the file is not a font it can read
    COG_THREADSAFE void (*font_preload)(cog_gfx_font font, const char *text);   // rasterizes its glyphs ahead, in the background, fallbacks' included

    COG_THREADSAFE cog_gfx_font_metrics (*font_get_metrics)(cog_gfx_font font);
    // Glyph by glyph, for code drawing glyphs its own way, a marker's as the one character it shows, and none for a
    // run's; carets come from a text's caret calls. Returns the count, at most max_glyphs.
    COG_THREADSAFE uint32_t (*font_layout_text)(cog_gfx_font font, const char *text,
        const cog_gfx_text_style *style,
        cog_gfx_text_glyph *glyphs, uint32_t max_glyphs);

    // Names sprite for a text whose style sets markup to show, `\i{food}`, in a text of any font: as tall as the font's
    // line, whatever the style's line_height, and as wide as its design size's shape makes it, a square while its size
    // is not known. A text's icons are all in the atlas of the first it shows. Naming another sprite replaces it, and
    // sprite 0 removes the name; a name is not empty and holds no `}`. Every text whose markers hold the name follows,
    // measured and laid out again with no other call, as it does once the sprite's size is known, and where the sprite
    // fails or is destroyed.
    COG_THREADSAFE void (*icon_register)(const char *name, cog_gfx_sprite sprite);
    // Names font for a text whose style sets markup to take a run of its letters from, `\l{ja}...\l{}`, in a text of any
    // font, which keeps its own line height, baselines and atlas. A character font and its fallbacks lack comes from the
    // text's own, as the whole run does while font loads. Naming another font replaces it, and font 0 removes the name;
    // a name is not empty and holds no `}`, and may be an icon's too. The texts whose markers hold the name follow, as
    // they do an icon's, once font has loaded too, and where it fails or is destroyed.
    COG_THREADSAFE void (*font_register)(const char *name, cog_gfx_font font);

    COG_THREADSAFE cog_gfx_text (*text_create)(cog_resource res, cog_gfx_font font, const char *string,
        const cog_gfx_text_style *style);
    // A NULL string keeps the text's own, as a NULL style keeps its style.
    COG_THREADSAFE void (*text_update)(cog_gfx_text text, const char *string,
        const cog_gfx_text_style *style);
    COG_THREADSAFE void (*text_destroy)(cog_gfx_text text);
    COG_THREADSAFE cog_resource_state (*text_get_state)(cog_gfx_text text);

    COG_THREADSAFE cog_gfx_text_info (*text_get_info)(cog_gfx_text text);   // a string is measured by making a text of it

    COG_THREADSAFE cog_rect (*text_get_caret)(cog_gfx_text text, uint32_t byte_offset);
    COG_THREADSAFE uint32_t (*text_get_offset_at)(cog_gfx_text text, cog_vec2 point);   // the nearest caret place on the nearest line: its last past its end
    COG_THREADSAFE cog_gfx_text_line (*text_get_line)(cog_gfx_text text, uint32_t byte_offset);   // the line holding that caret

    // An IME's composition shown in place: the text laid out, drawn and answering its caret calls with utf8 inserted at
    // byte_offset, an offset inside a character standing for its start and one past the end for the end, while its
    // info, string and measures, stays the committed text's. NULL, or "", clears it; an update keeps it.
    COG_THREADSAFE void (*text_set_composition)(cog_gfx_text text, uint32_t byte_offset, const char *utf8);

    // Shaders.
    // wgsl: copied until compiled; the shader keeps only its reflection, and its source where that has flags. Relative
    // includes resolve against the handle's id, the part before '#' for a sub-id, or the file system's root for an
    // unmanaged shader.
    // defines: "NAME" (a flag) or "NAME=VALUE" (overrides a #const); WGSL text, not interpreted: "16" and "16u" differ.
    // An empty name or value, or a newline, fails the call. Preprocessing and compile errors are logged with file and
    // line, and the shader fails.
    COG_THREADSAFE cog_gfx_shader (*shader_create)(cog_resource res, const char *wgsl,
        const char *const *defines, uint32_t define_count);
    COG_THREADSAFE cog_gfx_shader (*shader_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE cog_resource_state (*shader_get_state)(cog_gfx_shader shader);   // PENDING while includes load and it compiles, and until there is a device, as before the window opens
    COG_THREADSAFE void (*shader_destroy)(cog_gfx_shader shader);

    // Pipelines.
    COG_THREADSAFE cog_gfx_pipeline (*pipeline_create)(cog_resource res, const cog_gfx_pipeline_desc *desc);
    COG_THREADSAFE cog_gfx_pipeline (*pipeline_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE cog_resource_state (*pipeline_get_state)(cog_gfx_pipeline pipeline);   // PENDING until its shader is ready; FAILED with it
    COG_THREADSAFE void (*pipeline_destroy)(cog_gfx_pipeline pipeline);

    // Passes.
    void (*pass_begin)(const cog_gfx_pass *pass);   // one at a time: fails while a pass is begun
    void (*pass_end)(void);   // fails with no pass begun; a pass the render callback leaves begun ends with it

    // Drawing.
    void (*set_pipeline)(cog_gfx_pipeline pipeline);   // one not matching the pass's target formats and samples is refused: in a pass at once, else by each draw
    void (*set_vertex_buffers)(const cog_gfx_buffer *buffers, uint32_t count);
    void (*set_index_buffer)(cog_gfx_buffer buffer, cog_gfx_index_format format);
    void (*set_binding)(cog_gfx_slot slot, cog_gfx_bind bind);
    void (*set_group)(uint32_t group, const cog_gfx_bind *binds, uint32_t count);   // array index = @binding
    void (*set_viewport)(cog_rect rect);   // pixels from the target's top left, +Y down, inside it; each pass starts with the whole target
    void (*set_scissor)(cog_rect rect);   // as the viewport; its edges rounded to whole pixels

    void (*draw)(uint32_t first_vertex, uint32_t vertex_count, uint32_t first_instance, uint32_t instance_count);
    void (*draw_indexed)(uint32_t first_index, uint32_t index_count, uint32_t first_instance, uint32_t instance_count);
    void (*draw_indirect)(cog_gfx_buffer buffer, uint64_t offset);
    void (*draw_indexed_indirect)(cog_gfx_buffer buffer, uint64_t offset);

    // Compute: outside passes, with the pipeline and bindings set outside passes.
    void (*dispatch)(uint32_t x, uint32_t y, uint32_t z);
    void (*dispatch_indirect)(cog_gfx_buffer buffer, uint64_t offset);

    // Readback.
    // Render callback only, outside passes: the region as drawn so far this frame. Elsewhere they return 0.
    // Uncompressed color formats and DEPTH32F; not multisampled textures (read the resolve texture). The region lies
    // inside its mip (NULL: the whole of mip 0, layer 0). A buffer's offset and size are multiples of 4, the range
    // inside it.
    cog_gfx_readback (*read_texture)(cog_gfx_texture texture, const cog_gfx_texture_region *region);
    cog_gfx_readback (*read_buffer)(cog_gfx_buffer buffer, uint64_t offset, uint64_t size);

    COG_THREADSAFE cog_gfx_readback_state (*readback_poll)(cog_gfx_readback readback);   // FAILED for one pending when the device was lost
    COG_THREADSAFE cog_bytes (*readback_get_data)(cog_gfx_readback readback);   // rows tightly packed; valid until closed
    COG_THREADSAFE void (*readback_close)(cog_gfx_readback readback);   // frees the data, or abandons a pending read

    // What other plugins reach of gfx, as cog's scene and ui do, so a renderer in scene's place does the same.
    // gfx's resource types: a handle checked, and its object got for the inline readers, with core_api->resource_object.
    COG_THREADSAFE const cog_resource_type *(*resource_type)(cog_gfx_resource resource);
    // A buffer that is part of another resource, which its owner destroys with itself: res from
    // core_api->new_resource_id. As buffer_create otherwise.
    COG_THREADSAFE cog_gfx_buffer (*buffer_create_part)(cog_resource res, uint32_t usage, cog_bytes data);
    // The main thread's: whether texture is ready and made, the render callback's target included, with its mip's size
    // in *size and its samples in *samples, either NULL where not asked for; false while it is not, and for 0 and a
    // failed one silently, and for a stale one, failing call.
    bool (*texture_ready)(cog_gfx_texture texture, uint32_t mip, const char *call, cog_size *size, uint32_t *samples);
    cog_size (*target_size)(void);   // the main thread's: the render callback's target's, the window's or a test's offscreen one
    bool (*rendering)(void);   // the main thread's: whether the render callback runs
    // The main thread's: what the pass begun draws into, all NONE outside one, and while the one begun draws nothing,
    // refused or waiting for a texture.
    cog_gfx_targets (*pass_targets)(void);
    // The main thread's: whether a device loss has been taken since *seen, the count of losses taken when last asked,
    // starting at 0, which this brings up to date. Objects no id's reload makes again are made again when it says so.
    bool (*lost_since)(uint64_t *seen);
    // The main thread's: lists made, the entry of object, the resource in handle, as holding GPU objects of the device
    // now, released by release at a loss, which takes it off the list first and marks the resource lost with
    // core_api->resource_lost unless release made its objects again; made_remove takes it off as the resource releases
    // them, and does nothing for an entry not listed.
    void (*made_add)(cog_gfx_made *made, uint64_t handle, void *object, bool (*release)(void *object));
    void (*made_remove)(cog_gfx_made *made);
    // A ready shader's reflection, NULL until it is ready, and for 0 and a failed shader; valid until it is destroyed.
    COG_THREADSAFE const cog_wgsl_reflection *(*shader_reflection)(cog_gfx_shader shader);
    COG_THREADSAFE const cog_wgsl_binding *(*wgsl_find_binding)(const cog_wgsl_reflection *reflection, const char *name);   // NULL for none and a NULL reflection
    // Registers text as the embedded WGSL source at path, a "cog:" name, for shaders to include; registering a path
    // again replaces its text. Both stay valid for good.
    COG_THREADSAFE void (*embed_wgsl)(const char *path, const char *text);
    // The whole layout text draws, held until text_layout_drop: NULL before its first, and for 0, a failed text silently
    // and a stale one, failing call. *settled says whether no other is to come for what it was last asked for. NULL is
    // dropped silently.
    COG_THREADSAFE const cog_gfx_text_layout *(*text_hold_layout)(cog_gfx_text text, const char *call, bool *settled);
    COG_THREADSAFE void (*text_layout_drop)(const cog_gfx_text_layout *layout);
    COG_THREADSAFE uint64_t (*text_layouts_made)(void);   // the whole layouts texts have taken so far: unmoved, no text has a new one
    // Whether a glyph of layout is pending, as until it is uploaded or after a device loss until rasterized again, a
    // failed one drawn as none. The main thread's: a layout found whole answers at once until the next loss.
    bool (*text_layout_pending)(const cog_gfx_text_layout *layout);

    // The device and the frames, the main thread's but for the adapter's strings: cog_run and cog_test_run call these;
    // a game does not. open_window makes the device and window's surface once the system's window has opened, or, after
    // drop_surface, which lets go of the surface and keeps the device, only the new surface; acquire_window gives the
    // frame's target, 0 to render nothing, and present_window submits and presents it, returning whether the window's
    // surface took it. On Windows and Linux, and on macOS with vsync off, the next frame follows one it took at once,
    // paced by wait_for_surface, below, and after any other the loop sleeps until the next has something to do;
    // elsewhere the display's ticks pace the frames and nothing reads it. While the window is minimised a frame calls
    // acquire_unseen in place of its acquire: a target drawn offscreen, at the window's size, where read_frame asked
    // for a frame, and else 0; what follows is as ever, but that present_window shows it nowhere and returns false.
    // acquire_window gives such a target itself where the system gives no picture to draw into. open_offscreen makes
    // the device and a target of pixels' size for an offscreen cog_test_run, which acquire_offscreen gives and
    // present_offscreen submits, its readbacks landed. Where the device cannot be made, the engine cannot go on: the
    // reason is logged and the process exits with code 1. has_device says whether the device is made. adapter_vendor
    // and adapter_name are "" until the device exists, then fixed.
    void (*open_window)(const cog_gfx_window *window);
    void (*drop_surface)(void);
    cog_gfx_texture (*acquire_window)(void);
    bool (*present_window)(void);
    void (*open_offscreen)(cog_size (*pixels)(void));
    cog_gfx_texture (*acquire_offscreen)(void);
    void (*present_offscreen)(void);
    bool (*has_device)(void);
    COG_THREADSAFE const char *(*adapter_vendor)(void);
    COG_THREADSAFE const char *(*adapter_name)(void);
    // From any thread: the device is lost at the next acquire, as a real loss; platform_api->test_lose_device asks it.
    COG_THREADSAFE void (*lose_device)(void);

    // A whole frame read back.
    // The main thread's, inside the render callback or out of it: the window's next finished frame, whole, as
    // read_texture gives the target once all of the frame is drawn, in the screen's format. While the window is
    // minimised, or the system gives no picture to draw into, as macOS while it is covered, that one frame is drawn
    // offscreen at the window's size, so the render callback runs though nothing shows it. PENDING until a frame is
    // drawn, however long none is, as while the app is suspended. An update runs on a worker, and queues it with
    // platform_api->loop_queue. On a worker, and on headless gfx, which draws nothing, it returns 0, the reason logged.
    cog_gfx_readback (*read_frame)(void);
    COG_THREADSAFE cog_size (*readback_get_size)(cog_gfx_readback readback);   // a texture's region's or a frame's, in pixels, from its drawing on, PENDING still; {0, 0} before, once FAILED and for a buffer's
    // The loop's, as acquire_window: a minimised window's frame.
    cog_gfx_texture (*acquire_unseen)(void);

    // Vsync, on by default: each frame waits for the display, so none tears and no more are drawn than it shows. Off,
    // the frames follow one another as fast as they are drawn, with nothing to limit them, so the GPU is kept fully
    // busy: for a benchmark, or a player who wants the least delay, who may see tearing. Asked at any time, before the
    // window opens too, and taken at the next frame the window draws. On Windows, Linux and macOS alone: on the web, on
    // phones and on headless gfx set_vsync does nothing, silently.
    COG_THREADSAFE void (*set_vsync)(bool on);
    COG_THREADSAFE bool (*is_vsync_on)(void);   // what holds, not what was asked: true until a frame has taken it off, and where the window's surface offers no other way
    // The loop's, as a frame begins, before it reads input: waits until the window's surface can take a frame, for the
    // display while is_vsync_on reads true, so that what the frame draws is as new as its input. acquire_window then
    // waits for nothing, but where the window or vsync has changed since. Called again before it, it does nothing, as
    // on the web and on headless gfx. An acquire_window with no wait before it waits itself.
    void (*wait_for_surface)(void);

    // The format a texture is in, sRGB or not, so that a loader sees whether an image came out as colour or as data.
    // COG_GFX_FORMAT_NONE for a texture not made yet, failed, or not there. An image's is known before it is decoded,
    // but for a KTX2's.
    COG_THREADSAFE cog_gfx_format (*texture_get_format)(cog_gfx_texture texture);

    // Images.
    // How many bytes the pixels of images being decoded may take, for textures and sprites alike, from the decode's
    // start to the upload: 128 MB until set. The rest wait their turn, in order. At least one always decodes, however
    // large, so 0 is one at a time. At any time: what is decoding goes on, and the next follow it.
    COG_THREADSAFE void (*set_image_decode_memory)(size_t bytes);

    // A 2D array made of image files, a layer for each in their order: 1 to 256, one giving an array of one layer. As
    // texture_create_image in all else: the files are copied, desc's linear and no_mips hold for all of them, and it is
    // PENDING, of size {0, 0}, until every layer is in, updates held meanwhile. All are of one size, one format and one
    // number of mips, and nothing is resized or converted: PNG, JPEG and WebP mix, and a KTX2 goes only with its like.
    // One that differs, or does not decode, fails the whole, logged with res's id and the image's number, from 0: "its
    // image 3 is 512x512, not 1024x1024 as image 0". An empty file, no files or more than 256 return 0 and set the last
    // error.
    COG_THREADSAFE cog_gfx_texture (*texture_create_image_array)(cog_resource res, const cog_bytes *files,
        uint32_t file_count, const cog_gfx_image_desc *desc);
    // A cube made of six image files, faces +X, -X, +Y, -Y, +Z, -Z, each square. As texture_create_image_array in all
    // else, a face named by its number.
    COG_THREADSAFE cog_gfx_texture (*texture_create_cubemap)(cog_resource res, const cog_bytes faces[6],
        const cog_gfx_image_desc *desc);
    // A texture's array layers, 6 for a cube, or a 3D one's depth; 0 for 0, for a stale one and until an image has decoded.
    COG_THREADSAFE uint32_t (*texture_get_layers)(cog_gfx_texture texture);
    // Another shader of shader's source and includes, with defines beside those it was created with, one of the same
    // name taking the place of the old. Only a shader whose reflection has flags keeps its source: of any other, and of
    // one not ready, it returns 0 and sets the last error. defines are shader_create's. It outlives shader.
    COG_THREADSAFE cog_gfx_shader (*shader_create_variant)(cog_resource res, cog_gfx_shader shader,
        const char *const *defines, uint32_t define_count);
} cog_gfx_api;

#define COG_GFX_API         "cog.gfx"
#define COG_GFX_API_VERSION COG_VERSION_NUM(7, 0, 0)

static inline const cog_gfx_api *cog_gfx_api_get(void);   // the registered gfx at this header's version, or NULL

// gfx's inline readers, outside the struct, since they run per entity or glyph. object is what core_api->resource_object
// gave for a handle of the type gfx_api->resource_type gives, NULL for none.
static inline bool cog_gfx_sprite_placement(const void *object, cog_gfx_sprite_info *info);   // whether the sprite is placed, its info then in *info; Zig cannot call it, since it uses the compiler's atomics
static inline cog_gfx_texture cog_gfx_atlas_texture(const void *object);   // 0 for NULL
static inline cog_gfx_filter cog_gfx_atlas_filter(const void *object);   // LINEAR for NULL
static inline cog_gfx_font_face cog_gfx_font_raster(const void *object);   // all 0 for NULL and a font whose file could not be read

// UTF-8 stepping. The code point text starts with, moving text past it: U+FFFD for a byte that starts none, which it
// moves past. And the character text starts with, moving text past it, and its first code point: a code point with the
// combining marks (Mn) after it, which a control character, a line break included, keeps none of.
static inline uint32_t cog_gfx_next_codepoint(const char **text);
static inline uint32_t cog_gfx_next_character(const char **text);

// Registers gfx's plugin, which cog_plugin_register_builtins does after platform's: cog's gfx, under COG_GFX_API, in
// the place of whatever is there, and gfx's loaders for "*.png", "*.jpg", "*.jpeg", "*.webp", "*.ktx2", "*.wgsl", "*.ttf",
// "*.otf" and "*.bin". Requires core and platform.
COG_API void cog_gfx_builtin_register(void);

// Registers headless gfx's plugin, called in the builtin's place, never after it: a gfx that has no GPU, for a server,
// a tool or a test with none, and the same loaders. Resources are decoded and laid out as builtin's
// and READY at the next frame, with a window or without one, and shaders and pipelines once preprocessed and reflected.
// In a real window it draws and presents nothing. Requires core and platform.
COG_API void cog_gfx_headless_register(void);

// Registers "cog:fonts/default", JetBrains Mono, which debug text is drawn in: cog_plugin_register_builtins does it
// after gfx's plugin, and a game that registers its plugins one by one where it wants the font. Without it the id fails
// as it is first asked for, logged once with this call's name, and what would be drawn in it draws nothing; a static or
// web game then links none of it. Called only on main()'s thread, before cog_run or cog_test_run, before or after the
// plugins, and before anything asks for the font: after, it does nothing and sets the last error. Registering it again
// does nothing.
COG_API void cog_gfx_default_font_register(void);

// Registers gfx's tool for an agent, gfx_capture, which gives it the window's next finished frame as a PNG. A game
// calls it after it registers MCP and gfx, whichever gfx it is, under the same flag as MCP, or
// cog_plugin_register_builtin_mcp_tools for every module's; a static game that calls neither links none of it, the
// PNG's encoder included. Requires core, gfx and MCP.
COG_API void cog_gfx_mcp_register(void);

static inline const cog_gfx_api *cog_gfx_api_get(void) {
    return (const cog_gfx_api *)cog_api_get(COG_GFX_API, COG_GFX_API_VERSION);
}

static inline bool cog_gfx_sprite_placement(const void *object, cog_gfx_sprite_info *info) {
    const cog_gfx_sprite_head *head = (const cog_gfx_sprite_head *)object;
    if (!head) return false;
#if defined(_MSC_VER) && !defined(__clang__)
    bool placed = _InterlockedOr((volatile long *)&head->placed, 0) != 0;
#else
    bool placed = __atomic_load_n(&head->placed, __ATOMIC_ACQUIRE) != 0;
#endif
    if (placed) *info = head->info;
    return placed;
}

static inline cog_gfx_texture cog_gfx_atlas_texture(const void *object) {
    cog_gfx_texture none = {0};
    return object ? ((const cog_gfx_atlas_head *)object)->texture : none;
}

static inline cog_gfx_filter cog_gfx_atlas_filter(const void *object) {
    return object ? ((const cog_gfx_atlas_head *)object)->filter : COG_GFX_FILTER_LINEAR;
}

static inline cog_gfx_font_face cog_gfx_font_raster(const void *object) {
    const cog_gfx_font_face *how = (const cog_gfx_font_face *)object;
    cog_gfx_font_face none = {NULL, COG_GFX_FONT_SDF, 0, 0};
    return how && how->face ? *how : none;
}

static inline uint32_t cog_gfx_next_codepoint(const char **text) {
    const unsigned char *s = (const unsigned char *)*text;
    uint32_t length = s[0] < 0x80 ? 1 : s[0] >> 5 == 6 ? 2 : s[0] >> 4 == 14 ? 3 : s[0] >> 3 == 30 ? 4 : 0;
    uint32_t codepoint = length == 1 ? s[0] : length ? s[0] & (0x7Fu >> length) : 0;
    for (uint32_t i = 1; i < length; i++) {
        if (s[i] >> 6 != 2) {
            length = 0;
            break;
        }
        codepoint = codepoint << 6 | (s[i] & 0x3Fu);
    }
    // Overlong forms, surrogates and code points past Unicode's are none.
    static const uint32_t least[] = {0, 0, 0x80, 0x800, 0x10000};
    if (!length || codepoint < least[length] || (codepoint >= 0xD800 && codepoint < 0xE000) || codepoint > 0x10FFFF) {
        *text += 1;
        return 0xFFFD;
    }
    *text += length;
    return codepoint;
}

static inline uint32_t cog_gfx_next_character(const char **text) {
    // Unicode's nonspacing marks, Mn, of the blocks of combining marks and the variation selectors.
    static const uint32_t marks[][2] = {
        {0x0300, 0x036F},     // Combining Diacritical Marks
        {0x0483, 0x0487},     // Cyrillic's
        {0x1AB0, 0x1ABD},     // Combining Diacritical Marks Extended
        {0x1DC0, 0x1DFF},     // Combining Diacritical Marks Supplement
        {0x20D0, 0x20DC},     // Combining Diacritical Marks for Symbols
        {0x20E1, 0x20E1},
        {0x20E5, 0x20F0},
        {0x3099, 0x309A},     // kana's voicing marks
        {0xFE00, 0xFE0F},     // Variation Selectors
        {0xFE20, 0xFE2F},     // Combining Half Marks
        {0xE0100, 0xE01EF},   // Variation Selectors Supplement
    };
    uint32_t codepoint = cog_gfx_next_codepoint(text);
    // A control character, a line break included, keeps no mark, as Unicode's grapheme clusters keep none on one.
    if (codepoint < 0x20) return codepoint;
    const char *at = *text;
    for (;;) {
        uint32_t next = cog_gfx_next_codepoint(&at);
        bool mark = false;
        for (size_t i = 0; next >= 0x300 && !mark && i < sizeof marks / sizeof *marks; i++)
            mark = next >= marks[i][0] && next <= marks[i][1];
        if (!mark) break;
        *text = at;
    }
    return codepoint;
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_GFX_H
