// cog:wgsl/terrain: the land a terrain's shader draws (api.md, Resources; architecture.md, Terrain): where a vertex of
// the patch being drawn stands in the world, the land's normal, its grounds and its colour picture at a pixel, and its
// holes cut, for cog:shaders/terrain and for a game's own shader. It includes cog:wgsl/scene, and group 3 is its own:
// what terrain gives scene with each terrain it draws. A shader reads it through the functions alone.

#include cog:wgsl/scene

// The terrain drawn, whichever entity shows it.
struct CogTerrain {
    lowest: f32,  // metres above the entity that a height of 0 stands for, and one of 65535
    highest: f32,
    grid_step: f32,
    patch_squares: u32, // a side
    grounds: array<vec4u, 2>, // the number in the material's set of each channel of each splat map
    splat_step: f32,    // grid steps from one point of a splat map to the next; 0 for a terrain with none
    squares: f32,       // a side
}

@group(3) @binding(0) var<uniform> cog_terrain: CogTerrain;
// Each height's two bytes, the high one in red; a mip has every second height of the one above it. A hole's mark has
// the height of the land nearest to it. Read by its texels, never filtered.
@group(3) @binding(1) var cog_terrain_heights: texture_2d<f32>;
// The x and z of the normal at each height, -1 to 1 as 1 to 255 of 255; a mip has those of the land with every second
// height of the one above it.
@group(3) @binding(2) var cog_terrain_normals: texture_2d<f32>;
// 0 for each of the finest squares that is in a hole, else 1; of one texel for a terrain without holes.
@group(3) @binding(3) var cog_terrain_holes: texture_2d<f32>;
// How much of each ground there is at each point of the splat maps, a layer for each map. A mip's texel is the mean of
// the points around it, and on the terrain's edge of those along the edge alone.
@group(3) @binding(4) var cog_terrain_splat_maps: texture_2d_array<f32>;
// All of the land from above, its outermost pixels on the terrain's edges; white for a terrain without one.
@group(3) @binding(5) var cog_terrain_color_picture: texture_2d<f32>;
@group(3) @binding(6) var cog_terrain_sampler: sampler;

// How far from a whole number of grid steps from the world's origin a terrain is still drawn at it, in steps.
const COG_TERRAIN_REACH = 0.01;

// How many pixels a square covers where it doubles in size. patches.c has the same.
const COG_TERRAIN_SQUARE_PIXELS = 6.0;
// How much of its level's range a vertex has behind it, in distance, where it begins to slide onto the next level.
// patches.c has the same.
const COG_TERRAIN_SLIDE_START = 0.85;

// The height at a point of the grid of level's squares, in metres above the entity.
fn cog_terrain_height(point: vec2u, level: u32) -> f32 {
    let bytes = round(textureLoad(cog_terrain_heights, point, level).rg * 255.0);
    return mix(cog_terrain.lowest, cog_terrain.highest, (bytes.r * 256.0 + bytes.g) / 65535.0);
}

// The place of the terrain's corner in grid steps from the world's origin.
fn cog_terrain_corner(instance: u32) -> vec2f {
    let origin = cog_world(instance)[3].xz / cog_terrain.grid_step;
    let whole = round(origin);
    return select(origin, whole, abs(origin - whole) <= vec2f(COG_TERRAIN_REACH));
}

// Where the vertex stands in the world: its patch's, by the drawing's number, slid towards the next level, at its
// height. corner is the shared grid's vertex, at location 0. The vertex stage's.
//
// Two terrains side by side hold the same edge, and a crack opens where they round it apart. So a place is counted in
// whole grid steps from the world's origin, the terrain's corner too where it stands at one, and multiplied but once.
//
// From its patch's level on, a vertex slides at each level towards its even neighbour, which the next level has, by how
// far that level's range is behind it, and from there on as that neighbour does, by the neighbour's own distance. So
// two vertices that end as one stay one, over any number of levels, and where a vertex stands follows from its place
// and the view alone, not from its patch.
fn cog_terrain_place(instance: u32, corner: vec2f) -> vec3f {
    // The patch: x and z in patches of its level, from the terrain's corner, and the level.
    let number = cog_number_get(instance);
    var level = number >> 24u;
    var point = (vec2u(number, number >> 12u) & vec2u(0xfffu)) * cog_terrain.patch_squares + vec2u(corner);
    // The one with 16 squares a side of the terrain, whatever its patches have, so that neighbours slide alike.
    let last_level = textureNumLevels(cog_terrain_heights) - 1u;
    let first = cog_terrain_corner(instance);
    let foot = cog_world(instance)[3].y;
    var place = vec3f(0.0); // x and z in steps
    var share = 1.0;        // what of the vertex has slid as far as level
    loop {
        let steps = first + vec2f(point << vec2u(level));
        let height = foot + cog_terrain_height(point, level);
        var slid = 0.0;
        if level < last_level {
            let square = cog_terrain.grid_step * f32(1u << level);
            let at = vec3f(steps.x * cog_terrain.grid_step, height, steps.y * cog_terrain.grid_step);
            let passed = COG_TERRAIN_SQUARE_PIXELS / (square * cog_detail_pixels(at));
            slid = saturate((passed - COG_TERRAIN_SLIDE_START) / (1.0 - COG_TERRAIN_SLIDE_START));
        }
        place += vec3f(steps.x, height, steps.y) * (share * (1.0 - slid));
        share *= slid;
        if share == 0.0 { break; }
        point >>= vec2u(1u);
        level += 1u;
    }
    return vec3f(place.x * cog_terrain.grid_step, place.y, place.z * cog_terrain.grid_step);
}

// The stored normal of a mip at steps from the terrain's corner, mixed from the four of its texels around, each of
// which stands on its height.
fn cog_terrain_read_normal(steps: vec2f, mip: u32) -> vec2f {
    let texel = steps / f32(1u << mip) + 0.5;
    let size = vec2f(textureDimensions(cog_terrain_normals, mip));
    return textureSampleLevel(cog_terrain_normals, cog_terrain_sampler, texel / size, f32(mip)).rg;
}

// Which mips a texture whose texels stand spacing metres apart is read from at a place in the world: the whole part is
// the first, the rest how much of the next one there is, last the last there is. The fragment stage's, in uniform
// control flow, since how far apart pixels stand chooses them.
//
// The two are mixed by whoever reads them and not by the sampler, for which a mip's outermost texels would stand within
// the terrain's edges, each mip's elsewhere, and what is drawn would part along them.
fn cog_terrain_find_mip(world_position: vec3f, spacing: f32, last: u32) -> f32 {
    let across = dpdx(world_position.xz);
    let down = dpdy(world_position.xz);
    let pixel = sqrt(max(dot(across, across), dot(down, down))) / spacing; // its side, in texels
    return min(log2(max(pixel, 1.0)), f32(last));
}

// The land's smooth normal at a place in the world, unit. The fragment stage's, in uniform control flow, since it takes
// derivatives.
fn cog_terrain_normal(instance: u32, world_position: vec3f) -> vec3f {
    let steps = world_position.xz / cog_terrain.grid_step - cog_terrain_corner(instance);
    let detail = cog_terrain_find_mip(world_position, cog_terrain.grid_step,
                                      textureNumLevels(cog_terrain_normals) - 1u);
    let mip = u32(detail);
    var stored = cog_terrain_read_normal(steps, mip);
    if fract(detail) > 0.0 { stored = mix(stored, cog_terrain_read_normal(steps, mip + 1u), fract(detail)); }
    let flat_part = (stored * 255.0 - 128.0) / 127.0;
    return normalize(vec3f(flat_part.x, sqrt(max(1.0 - dot(flat_part, flat_part), 0.0)), flat_part.y));
}

// How many grounds the terrain may have: 4 for each splat map.
//#if HAS_TWO_SPLAT_MAPS
const COG_SPLAT_GROUNDS = 8u;
//#else
const COG_SPLAT_GROUNDS = 4u;
//#endif

// The grounds at a point: their numbers in the material's set, and how much of each there is, adding up to 1.
struct CogSplat {
    grounds: array<u32, COG_SPLAT_GROUNDS>,
    weights: array<f32, COG_SPLAT_GROUNDS>,
}

// splat without the grounds there is too little of to be worth reading, what is left adding up to 1.
fn cog_splat_drop_least(splat: CogSplat) -> CogSplat {
    var kept = splat;
    var sum = 0.0;
    for (var i = 0u; i < COG_SPLAT_GROUNDS; i++) { sum += splat.weights[i]; }
    var kept_sum = 0.0;
    for (var i = 0u; i < COG_SPLAT_GROUNDS; i++) {
        if splat.weights[i] <= sum * 0.01 { kept.weights[i] = 0.0; }
        kept_sum += kept.weights[i];
    }
    for (var i = 0u; i < COG_SPLAT_GROUNDS; i++) { kept.weights[i] /= kept_sum; }
    return kept;
}

// The weights of a mip of map at points of it from the terrain's corner, mixed from its four texels around.
fn cog_terrain_read_weights(map: u32, points: vec2f, mip: u32) -> vec4f {
    let texel = points / f32(1u << mip) + 0.5;
    let size = vec2f(textureDimensions(cog_terrain_splat_maps, mip));
    return textureSampleLevel(cog_terrain_splat_maps, cog_terrain_sampler, texel / size, map, f32(mip));
}

// Those of the two mips that detail, as cog_terrain_find_mip gives it, lies between.
fn cog_terrain_mix_weights(map: u32, points: vec2f, detail: f32) -> vec4f {
    let mip = u32(detail);
    let weights = cog_terrain_read_weights(map, points, mip);
    if fract(detail) == 0.0 { return weights; }
    return mix(weights, cog_terrain_read_weights(map, points, mip + 1u), fract(detail));
}

// The grounds at a place in the world: the first channel's alone where the splat maps have nothing, and the set's ground
// 0 on a terrain without one. The fragment stage's, in uniform control flow, since it takes derivatives.
fn cog_terrain_splat(instance: u32, world_position: vec3f) -> CogSplat {
    var splat: CogSplat;
    for (var i = 0u; i < COG_SPLAT_GROUNDS; i++) { splat.grounds[i] = cog_terrain.grounds[i / 4u][i % 4u]; }
    if cog_terrain.splat_step == 0.0 {
        splat.weights[0] = 1.0;
        return splat;
    }
    let points = (world_position.xz / cog_terrain.grid_step - cog_terrain_corner(instance)) / cog_terrain.splat_step;
    let detail = cog_terrain_find_mip(world_position, cog_terrain.grid_step * cog_terrain.splat_step,
                                      textureNumLevels(cog_terrain_splat_maps) - 1u);
    var most = 0.0;
    for (var map = 0u; map < COG_SPLAT_GROUNDS / 4u; map++) {
        let weights = cog_terrain_mix_weights(map, points, detail);
        for (var i = 0u; i < 4u; i++) {
            splat.weights[map * 4u + i] = weights[i];
            most = max(most, weights[i]);
        }
    }
    if most == 0.0 {
        splat.weights[0] = 1.0;
        return splat;
    }
    return cog_splat_drop_least(splat);
}

// How far from the view, in metres, the colour picture begins to take the grounds' place, and has all of it.
const COG_TERRAIN_PICTURE_START = 200.0;
const COG_TERRAIN_PICTURE_END = 300.0;

// The colour picture's colour at a place in the world, linear, and in a how much of the grounds' place it takes: 0
// near by, where it is not read, and on a terrain without one. The fragment stage's, in uniform control flow, since it
// takes derivatives.
fn cog_terrain_picture(instance: u32, world_position: vec3f) -> vec4f {
//#if HAS_COLOR_PICTURE
    let share = smoothstep(COG_TERRAIN_PICTURE_START, COG_TERRAIN_PICTURE_END,
                           distance(world_position, scene.camera_position));
    let size = vec2f(textureDimensions(cog_terrain_color_picture));
    let steps = world_position.xz / cog_terrain.grid_step - cog_terrain_corner(instance);
    // From the middle of its first pixel to that of its last.
    let place = (steps / cog_terrain.squares * (size - 1.0) + 0.5) / size;
    let across = dpdx(place);
    let down = dpdy(place);
    if share == 0.0 { return vec4f(0.0); }
    let color = textureSampleGrad(cog_terrain_color_picture, cog_terrain_sampler, place, across, down);
    return vec4f(color.rgb, share);
//#else
    return vec4f(0.0);
//#endif
}

// Discards the fragment where world_position lies in a hole; nothing without HAS_HOLES. The fragment stage's, called
// after anything taking derivatives.
fn cog_terrain_cut_holes(instance: u32, world_position: vec3f) {
//#if HAS_HOLES
    let steps = world_position.xz / cog_terrain.grid_step - cog_terrain_corner(instance);
    let square = min(vec2u(max(steps, vec2f(0.0))), textureDimensions(cog_terrain_holes) - 1u);
    if textureLoad(cog_terrain_holes, square, 0).r == 0.0 { discard; }
//#endif
}
