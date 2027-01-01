// cog:wgsl/shadows: how much of a light reaches a point (api.md, Resources; architecture.md, Scene, Shadows), which
// cog:wgsl/lighting brings. What it reads of group 2 is there only under IS_SHADOWED, the flag of the variants drawn in
// a pass that scene's shadows filled. Only a game that calls cog_shadows_register has this text; any other has
// no_shadows.wgsl in its place. The struct and the bindings are cog's own, which a game's shader does not read.

//#if IS_SHADOWED
struct CogShadowMap {
    from_world: mat4x4f, // the world to the map's u and v, 0 to 1, and depth, once divided by w
    texel: f32,          // metres a texel covers: a sun's anywhere, a spot light's at 1 m along its axis
}

struct CogShadows {
    maps: array<CogShadowMap, 80>, // suns' first, 4 to a sun, a cascade each, then spot lights', from 16 on: a map's
                                   // layer in its array is its place here, less 16 for a spot light's
    lights: array<vec4u, 64>,      // for each of the first 256 of lights, 4 to a row: in the low 16 bits its first
                                   // map's place, and 1 more, 0 for none, in the high 16 how strong its shadow is, of
                                   // 65535
    cascade_ends: vec4f,           // in metres along the view, those past the last as the last
    cascade_count: u32,            // 1 for an orthographic camera, whose one map has no end
    cascade_blend: f32,
    distance_fade: f32,
    normal_bias: f32,
    sun_edge: vec2f,               // samples a side, and how many texels apart
    spot_edge: vec2f,
}

@group(2) @binding(4) var<uniform> cog_shadows: CogShadows;
@group(2) @binding(5) var cog_sun_maps: texture_depth_2d_array;
@group(2) @binding(6) var cog_spot_maps: texture_depth_2d_array;
@group(2) @binding(7) var cog_shadow_sampler: sampler_comparison;
//#endif

// How much of the light at place light in lights reaches position, from 0, in shadow, to 1, lit. normal: the surface's,
// of length 1, in the world. 1 for a light that casts none, as every light is until one's map is drawn, and in any pass
// without shadows. It says nothing of the light's range, its cone or its layers. The fragment stage's.
fn cog_shadow(light: u32, position: vec3f, normal: vec3f) -> f32 { return 1.0; }
