// cog:wgsl/packed_normal: a normal in 4 bytes, by its place on an octahedron, two numbers of 16 bits, within 0.01
// degrees (api.md, scene and Resources): a cog_moved_vertex's. It has no binding, so a compute shader that writes moved
// vertices includes it too.

// Which no normal packs to: none.
const cog_no_normal = 0x80008000u;

// normal: of any length but 0.
fn cog_pack_normal(normal: vec3f) -> u32 {
    let n = normal / (abs(normal.x) + abs(normal.y) + abs(normal.z));
    let folded = (1.0 - abs(n.yx)) * select(vec2f(-1.0), vec2f(1.0), n.xy >= vec2f(0.0));
    return pack2x16snorm(select(folded, n.xy, n.z >= 0.0));
}

// Of length 1. Not for cog_no_normal.
fn cog_unpack_normal(bits: u32) -> vec3f {
    let p = unpack2x16snorm(bits);
    let z = 1.0 - abs(p.x) - abs(p.y);
    let fold = max(-z, 0.0);
    return normalize(vec3f(p + select(vec2f(fold), vec2f(-fold), p >= vec2f(0.0)), z));
}
