// cog:wgsl/shadows: how much of a light reaches a point (api.md, Resources; architecture.md, Scene, Shadows), which
// cog:wgsl/lighting brings. What it reads of group 2 is there only under IS_SHADOWED, the flag of the variants drawn in
// a pass that scene's shadows filled. Only a game that calls cog_shadows_register has this text; any other has
// no_shadows.wgsl in its place. The struct and the bindings are cog's own, which a game's shader does not read.

#include cog:wgsl/scene

//#if IS_SHADOWED
struct CogShadowMap {
    from_world: mat4x4f, // the world to the map's u and v, 0 to 1, and depth, once divided by w
    texel: f32,          // metres a texel covers: a sun's anywhere, a spot light's at 1 m along its axis
}

struct CogShadows {
    maps: array<CogShadowMap, 80>, // suns' first, a cascade each, one sun's after another's, then spot lights', from
                                   // 16 on: a map's layer in its array is its place here, less 16 for a spot light's
    lights: array<vec4u, 64>,      // for each of the first 256 of lights, 4 to a row: in the low 16 bits its first
                                   // map's place, and 1 more, 0 for none, in the high 16 how strong its shadow is, of
                                   // 65535
    cascade_ends: vec4f,           // along the view, in its units, those past the last as the last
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

// How much of a light reaches uv of its map, maps' at layer, at depth, by edge's samples, each a blend of 4 texels.
fn cog_read_map(maps: texture_depth_2d_array, edge: vec2f, uv: vec2f, layer: u32, depth: f32) -> f32 {
    let samples = edge.x;
    let spacing = edge.y;
    if samples == 3.0 && spacing == 1.0 { return cog_read_map_by_gathers(maps, uv, layer, depth); }
    let apart = spacing / vec2f(textureDimensions(maps));
    let first = uv - apart * (samples - 1.0) * 0.5;
    let count = u32(samples);
    var lit = 0.0;
    for (var y = 0u; y < count; y++) {
        for (var x = 0u; x < count; x++) {
            let place = first + apart * vec2f(f32(x), f32(y));
            lit += textureSampleCompareLevel(maps, cog_shadow_sampler, place, layer, depth);
        }
    }
    return lit / f32(count * count);
}

// The same for 3 by 3 samples a texel apart. Side by side they take 4 by 4 texels, of which the outer ones count by
// where the middle sample lies among its own 4, and the inner ones whole. They are compared by 4 gathers and blended here, so
// that a device whose sampler blends nothing it compares gives the same.
fn cog_read_map_by_gathers(maps: texture_depth_2d_array, uv: vec2f, layer: u32, depth: f32) -> f32 {
    let size = vec2f(textureDimensions(maps));
    let place = uv * size - 0.5;
    let first = floor(place);
    let share = place - first;
    // A gather takes the 4 texels round a corner of texels.
    let low = first / size;
    let high = (first + 2.0) / size;
    let a = textureGatherCompare(maps, cog_shadow_sampler, low, layer, depth);
    let b = textureGatherCompare(maps, cog_shadow_sampler, vec2f(high.x, low.y), layer, depth);
    let c = textureGatherCompare(maps, cog_shadow_sampler, vec2f(low.x, high.y), layer, depth);
    let d = textureGatherCompare(maps, cog_shadow_sampler, high, layer, depth);
    // Each gives its texels from the lower left one on, counter-clockwise, v downwards.
    let left = vec4f(1.0 - share.x, 1.0, 1.0, 1.0 - share.x);
    let right = vec4f(1.0, share.x, share.x, 1.0);
    let top = vec4f(1.0, 1.0, 1.0 - share.y, 1.0 - share.y);
    let bottom = vec4f(share.y, share.y, 1.0, 1.0);
    return (dot(a, left * top) + dot(b, right * top) + dot(c, left * bottom) + dot(d, right * bottom)) / 9.0;
}

// How much of the light at place light in lights, whose map is at place map in the buffer's, maps' at layer, and read
// by edge, reaches position: 1 past the map, behind a spot light, and by a map of zeros.
fn cog_read_shadow(maps: texture_depth_2d_array, edge: vec2f, map: u32, layer: u32, light: u32, position: vec3f,
                   normal: vec3f) -> f32 {
    // Moved along the normal, by as far as a sample may reach, and less where the surface faces the light, down to a tenth
    // of that, or rounding alone would put it in its own shadow. A spot light's texel is as much larger as position is
    // farther along its axis, which is w, 1 for a sun, and what counts is how the surface faces that axis.
    let reach = (edge.x - 1.0) * 0.5 * edge.y + 1.0;
    let facing = dot(normal, lights[light].direction);
    let texel = cog_shadows.maps[map].texel * (cog_shadows.maps[map].from_world * vec4f(position, 1.0)).w;
    let shift = cog_shadows.normal_bias * texel * reach * sqrt(max(1.0 - facing * facing, 0.01));
    let moved = cog_shadows.maps[map].from_world * vec4f(position + normal * shift, 1.0);
    let place = moved.xyz / moved.w;
    if moved.w <= 0.0 || any(place.xy != saturate(place.xy)) { return 1.0; }
    // A spot light's map is of a cone, though it is square.
    if map >= 16u && distance(place.xy, vec2f(0.5)) > 0.5 { return 1.0; }
    return cog_read_map(maps, edge, place.xy, layer, min(place.z, 1.0));
}

// The same for a sun by all its cascades, its first map at first: by the one that position is in by its depth in the view,
// which over its last part goes over into the next, and the last one into the light.
fn cog_read_cascades(first: u32, light: u32, position: vec3f, normal: vec3f) -> f32 {
    let ends = cog_shadows.cascade_ends;
    let distance = -(scene.view * vec4f(position, 1.0)).z;
    if distance >= ends.w { return 1.0; }
    var cascade = 0u;
    var start = 0.0;
    while distance >= ends[cascade] {
        start = ends[cascade];
        cascade++;
    }
    let is_last = cascade + 1u == cog_shadows.cascade_count;
    let blend = select(cog_shadows.cascade_blend, cog_shadows.distance_fade, is_last);
    let share = saturate((ends[cascade] - distance) / max((ends[cascade] - start) * blend, 1e-6));
    let map = first + cascade;
    let lit = cog_read_shadow(cog_sun_maps, cog_shadows.sun_edge, map, map, light, position, normal);
    var beyond = 1.0;
    if share < 1.0 && !is_last {
        beyond = cog_read_shadow(cog_sun_maps, cog_shadows.sun_edge, map + 1u, map + 1u, light, position, normal);
    }
    return mix(beyond, lit, share);
}
//#endif

// How much of the light at place light in lights reaches position, from 0, in shadow, to 1, lit: with its cascade, its
// edge, its bias and its fades. normal: the surface's, of length 1, in the world. 1 for a light that casts none, and in
// any pass without shadows. It says nothing of the light's range, its cone or its layers. It may stand in a loop or a
// branch, and in the fragment stage alone.
fn cog_shadow(light: u32, position: vec3f, normal: vec3f) -> f32 {
//#if IS_SHADOWED
    if light >= 256u { return 1.0; }
    let entry = cog_shadows.lights[light / 4u][light % 4u];
    if entry == 0u { return 1.0; }
    let map = (entry & 0xffffu) - 1u;
    let strength = f32(entry >> 16u) / 65535.0;
    if map >= 16u {
        let spot = cog_read_shadow(cog_spot_maps, cog_shadows.spot_edge, map, map - 16u, light, position, normal);
        return mix(1.0, spot, strength);
    }
    let sun = cog_read_cascades(map, light, position, normal);
    return mix(1.0, sun, strength);
//#else
    return 1.0;
//#endif
}
