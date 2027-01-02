// cog:wgsl/ground: how the grounds of a material's set are laid on the land and blend (api.md, Resources;
// architecture.md, Terrain, Grounds and splat maps), for cog:shaders/terrain and for a game's own shader: any texture
// array with a layer for each ground, by the splat that cog:wgsl/terrain gives. It includes cog:wgsl/terrain and
// cog:wgsl/lighting, and the first two bindings of group 1 are its own. The features HIDE_REPEATS and TRIPLANAR of a
// shader that includes it are its own too.

#include cog:wgsl/terrain
#include cog:wgsl/lighting

// The vars of a material on a shader that includes this. Their defaults are given in embedded.c.
struct CogGroundMaterial {
    repeat_every: array<vec4f, 64>, // metres of land to a copy of each ground's textures; 0 for COG_GROUND_REPEAT
    height_blend: f32,              // the power of 2 that a whole height multiplies a ground's weight by
    triplanar_sharpness: f32,       // the power that how much the land faces each side is raised to
    out_of_fog: f32,                // how much of its camera's fog the land is spared, 0 to 1
}
@group(1) @binding(0) var<uniform> ground_material: CogGroundMaterial;
@group(1) @binding(1) var material_sampler: sampler;

const COG_GROUND_REPEAT = 4.0;

// How many of a ground's repeats its second read has with HIDE_REPEATS: no simple part of them, so that the two
// patterns do not soon meet again.
const COG_GROUND_SECOND_REPEATS = 0.171;

// Ground steeper than 45 degrees, whose normal's y is less than this, is laid from the side.
const COG_GROUND_STEEP_BELOW = 0.70710678;

// From how many sides the grounds are laid at a point, mixed.
//#if TRIPLANAR
const COG_GROUND_SIDES = 3u;
//#else
const COG_GROUND_SIDES = 1u;
//#endif

// The grounds laid at a point from one side.
struct CogGroundSide {
    weight: f32,   // how much it counts; the weights of a point's sides add up to 1
    place: vec2f,  // on the plane they are laid on, in metres from the world's origin, to a picture's right and down it
    across: vec2f, // how far it is there to the next pixel across the screen, and down it
    down: vec2f,
    right: vec3f,  // the way a picture's right runs on the land, not unit
}

// How the grounds are laid at a point.
struct CogGroundPlace {
    sides: array<CogGroundSide, COG_GROUND_SIDES>,
    normal: vec3f, // the land's
}

// The grounds laid from above at world_position, a picture's right to x and its top away from z. across and down are
// how far it is in the world to the next pixel across the screen, and down it: taken once, whichever side a pixel is
// laid from, since the place on the plane jumps where the next pixel is laid from another.
fn cog_ground_lay_from_above(world_position: vec3f, across: vec3f, down: vec3f, normal: vec3f,
                             weight: f32) -> CogGroundSide {
    return CogGroundSide(weight, world_position.xz, across.xz, down.xz, vec3f(normal.y, -normal.x, 0.0));
}

// The same from the side, from facing, x and z of a unit direction: a picture's top up, and its right to the right of
// whoever looks at the land from there, which on the land is level, wherever it is laid from.
fn cog_ground_lay_from_side(world_position: vec3f, across: vec3f, down: vec3f, normal: vec3f, facing: vec2f,
                            weight: f32) -> CogGroundSide {
    let right = vec2f(facing.y, -facing.x);
    return CogGroundSide(weight, vec2f(dot(world_position.xz, right), -world_position.y),
                         vec2f(dot(across.xz, right), -across.y), vec2f(dot(down.xz, right), -down.y),
                         vec3f(normal.z, 0.0, -normal.x));
}

// How the grounds are laid at a place in the world where the land's normal is normal: steep land from the nearest of 8
// directions around it, and other land from above. With TRIPLANAR from up to three sides, above and along x and z, by
// how much the land faces each. The fragment stage's, in uniform control flow, since it takes derivatives.
fn cog_ground_place(world_position: vec3f, normal: vec3f) -> CogGroundPlace {
    let across = dpdx(world_position);
    let down = dpdy(world_position);
//#if TRIPLANAR
    var weights = pow(abs(normal), vec3f(ground_material.triplanar_sharpness));
    weights = max(weights / (weights.x + weights.y + weights.z) - 0.05, vec3f(0.0));
    weights /= weights.x + weights.y + weights.z;
    let along_x = vec2f(sign(normal.x), 0.0);
    let along_z = vec2f(0.0, sign(normal.z));
    return CogGroundPlace(array<CogGroundSide, COG_GROUND_SIDES>(
        cog_ground_lay_from_above(world_position, across, down, normal, weights.y),
        cog_ground_lay_from_side(world_position, across, down, normal, along_x, weights.x),
        cog_ground_lay_from_side(world_position, across, down, normal, along_z, weights.z)), normal);
//#else
    var side = cog_ground_lay_from_above(world_position, across, down, normal, 1.0);
    if normal.y < COG_GROUND_STEEP_BELOW {
        // Along both x and z where the smaller is over the tangent of 22.5 degrees of the larger, else along one.
        let sizes = abs(normal.xz);
        let least = 0.41421356 * max(sizes.x, sizes.y);
        let facing = normalize(select(vec2f(0.0), sign(normal.xz), sizes > vec2f(least)));
        side = cog_ground_lay_from_side(world_position, across, down, normal, facing, 1.0);
    }
    return CogGroundPlace(array<CogGroundSide, COG_GROUND_SIDES>(side), normal);
//#endif
}

// What map has of ground, a number in the set, laid from side: of the set's last one where the set has no such number.
// With HIDE_REPEATS it is mixed half and half with the same map laid larger.
fn cog_ground_read_side(map: texture_2d_array<f32>, ground: u32, side: CogGroundSide) -> vec4f {
    let layer = min(ground, textureNumLayers(map) - 1u);
    let given = ground_material.repeat_every[layer / 4u][layer % 4u];
    let metres = select(COG_GROUND_REPEAT, given, given > 0.0);
    let place = side.place / metres;
    let across = side.across / metres;
    let down = side.down / metres;
    var read = textureSampleGrad(map, material_sampler, place, layer, across, down);
//#if HIDE_REPEATS
    let larger = COG_GROUND_SECOND_REPEATS;
    read = 0.5 * (read + textureSampleGrad(map, material_sampler, place * larger, layer, across * larger,
                                           down * larger));
//#endif
    return read;
}

// What map has of ground at a point, mixed from its sides.
fn cog_ground_read(map: texture_2d_array<f32>, ground: u32, at: CogGroundPlace) -> vec4f {
    var read = vec4f(0.0);
    for (var i = 0u; i < COG_GROUND_SIDES; i++) {
        let side = at.sides[i];
        if side.weight > 0.0 { read += side.weight * cog_ground_read_side(map, ground, side); }
    }
    return read;
}

// splat with each weight times 2 to the power of its ground's height, map's red, times height_blend, so that where
// grounds meet the higher stands above the other, and without those there is then too little of to be worth reading.
fn cog_ground_weigh(map: texture_2d_array<f32>, splat: CogSplat, at: CogGroundPlace) -> CogSplat {
    var heights: array<f32, COG_SPLAT_GROUNDS>;
    var highest = 0.0;
    for (var i = 0u; i < COG_SPLAT_GROUNDS; i++) {
        if splat.weights[i] > 0.0 { heights[i] = cog_ground_read(map, splat.grounds[i], at).r; }
        highest = max(highest, heights[i]);
    }
    // Counted down from the highest, which changes no share, so that no power is too large for a number.
    var weighed = splat;
    for (var i = 0u; i < COG_SPLAT_GROUNDS; i++) {
        weighed.weights[i] *= exp2((heights[i] - highest) * ground_material.height_blend);
    }
    return cog_splat_drop_least(weighed);
}

// The blend of map by how much there is of each ground.
fn cog_ground_blend(map: texture_2d_array<f32>, splat: CogSplat, at: CogGroundPlace) -> vec4f {
    var blend = vec4f(0.0);
    for (var i = 0u; i < COG_SPLAT_GROUNDS; i++) {
        if splat.weights[i] > 0.0 { blend += splat.weights[i] * cog_ground_read(map, splat.grounds[i], at); }
    }
    return blend;
}

// The normal in the world, unit, of the land with the grounds' normal maps, map, on it, each as glTF has one, turned as
// the grounds are laid.
fn cog_ground_blend_normals(map: texture_2d_array<f32>, splat: CogSplat, at: CogGroundPlace) -> vec3f {
    var normal = vec3f(0.0);
    for (var i = 0u; i < COG_GROUND_SIDES; i++) {
        let side = at.sides[i];
        if side.weight > 0.0 {
            var texel = vec2f(0.0);
            for (var j = 0u; j < COG_SPLAT_GROUNDS; j++) {
                if splat.weights[j] > 0.0 {
                    texel += splat.weights[j] * cog_ground_read_side(map, splat.grounds[j], side).rg;
                }
            }
            normal += side.weight * cog_normal_from_map(at.normal, vec4f(side.right, 1.0), texel, 1.0);
        }
    }
//#if TRIPLANAR
    normal = normalize(normal);
//#endif
    return normal;
}
