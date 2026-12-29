// cog:wgsl/ground: how the grounds of a material's set are laid on the land and blend (api.md, Resources;
// architecture.md, Terrain, Grounds and splat maps), for cog:shaders/terrain and for a game's own shader: any texture
// array with a layer for each ground, by the splat that cog:wgsl/terrain gives. It includes cog:wgsl/terrain and
// cog:wgsl/lighting, and the first two bindings of group 1 are its own.

#include cog:wgsl/terrain
#include cog:wgsl/lighting

// Metres of land that one copy of each ground's textures covers, four to a vector; 0 for COG_GROUND_REPEAT.
@group(1) @binding(0) var<uniform> repeat_every: array<vec4f, 64>;
@group(1) @binding(1) var material_sampler: sampler;

const COG_GROUND_REPEAT = 4.0;

// How the grounds are laid at a point: from above.
struct CogGroundPlace {
    place: vec2f,  // on the plane they are laid from, in metres from the world's origin, x to the right and y down
    across: vec2f, // how far it is to the next pixel across the screen, and down it
    down: vec2f,
    normal: vec3f, // the land's
}

// How the grounds are laid at a place in the world where the land's normal is normal. The fragment stage's, in uniform
// control flow, since it takes derivatives.
fn cog_ground_place(world_position: vec3f, normal: vec3f) -> CogGroundPlace {
    let place = world_position.xz;
    return CogGroundPlace(place, dpdx(place), dpdy(place), normal);
}

// What map has of ground, a number in the set, at a point: of the set's last one where the set has no such number.
fn cog_ground_read(map: texture_2d_array<f32>, ground: u32, at: CogGroundPlace) -> vec4f {
    let layer = min(ground, textureNumLayers(map) - 1u);
    let given = repeat_every[layer / 4u][layer % 4u];
    let metres = select(COG_GROUND_REPEAT, given, given > 0.0);
    return textureSampleGrad(map, material_sampler, at.place / metres, layer, at.across / metres, at.down / metres);
}

// The blend of map by how much there is of each ground.
fn cog_ground_blend(map: texture_2d_array<f32>, splat: CogSplat, at: CogGroundPlace) -> vec4f {
    var blend = vec4f(0.0);
    for (var i = 0u; i < COG_SPLAT_GROUNDS; i++) {
        if splat.weights[i] > 0.0 { blend += splat.weights[i] * cog_ground_read(map, splat.grounds[i], at); }
    }
    return blend;
}

// The normal in the world, unit, of the land with the grounds' normal maps, map, on it, each as glTF has one.
fn cog_ground_blend_normals(map: texture_2d_array<f32>, splat: CogSplat, at: CogGroundPlace) -> vec3f {
    // The way a picture's right runs on the land. On a wall as steep as a normal tells it is kept from being nothing.
    let right = vec4f(max(at.normal.y, 0.001), -at.normal.x, 0.0, 1.0);
    return cog_normal_from_map(at.normal, right, cog_ground_blend(map, splat, at).rg, 1.0);
}
