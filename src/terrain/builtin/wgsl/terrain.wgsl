// cog:wgsl/terrain: the land a terrain's shader draws (api.md, Resources; architecture.md, Terrain): where a vertex of
// the patch being drawn stands in the world, for cog:shaders/terrain and for a game's own shader. It includes
// cog:wgsl/scene, and group 3 is its own: what terrain gives scene with each terrain it draws. A shader reads it
// through the functions alone.

#include cog:wgsl/scene

// The terrain drawn, whichever entity shows it.
struct CogTerrain {
    lowest: f32,  // metres above the entity that a height of 0 stands for, and one of 65535
    highest: f32,
    grid_step: f32,
    patch_squares: u32, // a side
}

@group(3) @binding(0) var<uniform> cog_terrain: CogTerrain;
// Each height's two bytes, the high one in red; a mip has every second height of the one above it. Read by its texels,
// never filtered.
@group(3) @binding(1) var cog_terrain_heights: texture_2d<f32>;

// How far from a whole number of grid steps from the world's origin a terrain is still drawn at it, in steps.
const COG_TERRAIN_REACH = 0.01;

// The height at a point of the grid of level's squares, in metres above the entity.
fn cog_terrain_height(point: vec2u, level: u32) -> f32 {
    let bytes = round(textureLoad(cog_terrain_heights, point, level).rg * 255.0);
    return mix(cog_terrain.lowest, cog_terrain.highest, (bytes.r * 256.0 + bytes.g) / 65535.0);
}

// Where the vertex stands in the world: its patch's, by the drawing's number, at its height. corner is the shared
// grid's vertex, at location 0. The vertex stage's.
//
// Two terrains side by side hold the same edge, and a crack opens where they round it apart. So a place is counted in
// whole grid steps from the world's origin, the terrain's corner too where it stands at one, and multiplied but once.
fn cog_terrain_place(instance: u32, corner: vec2f) -> vec3f {
    // The patch: x and z in patches of its level, from the terrain's corner, and the level.
    let number = cog_number_get(instance);
    let level = number >> 24u;
    let point = (vec2u(number, number >> 12u) & vec2u(0xfffu)) * cog_terrain.patch_squares + vec2u(corner);
    let entity = cog_world(instance)[3].xyz;
    let origin = entity.xz / cog_terrain.grid_step;
    let whole = round(origin);
    let steps = select(origin, whole, abs(origin - whole) <= vec2f(COG_TERRAIN_REACH)) + vec2f(point << vec2u(level));
    let place = steps * cog_terrain.grid_step;
    return vec3f(place.x, entity.y + cog_terrain_height(point, level), place.y);
}
