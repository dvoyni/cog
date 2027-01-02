// cog:wgsl/face_camera: cog_face_camera, an entity's world transform turned so that its card, a flat mesh, faces the
// camera, and cog_face_camera_fully, the same about all axes, for cog:shaders/unlit and cog:shaders/lit under
// FACE_CAMERA and FACE_CAMERA_FULLY and for a game's own shader alike (api.md, scene and Resources; architecture.md,
// Scene, Levels of detail).

#include cog:wgsl/scene

// From place to the camera's, or against the way an orthographic one looks, of any length.
fn cog_get_way_to_camera(place: vec3f) -> vec3f {
    return select(scene.detail.xyz - place, -scene.detail.xyz, scene.detail.w < 0.0);
}

// world, an entity's world transform, turned about the upright axis through the entity's place, so that normal, the
// mesh's own at a vertex, points to the camera's place, or against the way an orthographic one looks. In a light's view
// that is the camera the view serves. world itself where normal stands upright or is zeros, and where the camera is
// straight above. It tests no flag.
//   let world = cog_face_camera(cog_world(in.instance), in.normal);
fn cog_face_camera(world: mat4x4f, normal: vec3f) -> mat4x4f {
    let x = world[0].xyz;
    let y = world[1].xyz;
    let z = world[2].xyz;
    // By the cofactors, so that it is square to the card whatever the scale, and not turned over by a mirroring one.
    let front = mat3x3f(cross(y, z), cross(z, x), cross(x, y)) * normal * cog_handedness(world);
    let to_camera = cog_get_way_to_camera(world[3].xyz);
    // Of each only what lies level counts, and under a thousandth of its length none does.
    if dot(front.xz, front.xz) <= 1e-6 * dot(front, front) ||
       dot(to_camera.xz, to_camera.xz) <= 1e-6 * dot(to_camera, to_camera) {
        return world;
    }
    let a = normalize(front.xz);
    let b = normalize(to_camera.xz);
    let cosine = dot(a, b);
    let sine = a.y * b.x - a.x * b.y;
    let turn = mat3x3f(cosine, 0.0, -sine, 0.0, 1.0, 0.0, sine, 0.0, cosine);
    return mat4x4f(vec4f(turn * x, 0.0), vec4f(turn * y, 0.0), vec4f(turn * z, 0.0), world[3]);
}

// A card's axes, square to each other and of length 1: its side, its top, as near to up as it goes, and front. Where
// front lies along up its top is -Z, or +Y where front is nearer to Z.
fn cog_make_card_axes(front: vec3f, up: vec3f) -> mat3x3f {
    let z = normalize(front);
    var x = cross(up, z);
    if dot(x, x) <= 1e-6 { x = cross(select(vec3f(0.0, 0.0, -1.0), vec3f(0.0, 1.0, 0.0), abs(z.z) > 0.7), z); }
    x = normalize(x);
    return mat3x3f(x, cross(z, x), z);
}

// world, an entity's world transform, turned about all axes through the entity's place, so that normal, the mesh's own
// at a vertex, points to the camera's place, or against the way an orthographic one looks, and the card's top, the
// mesh's +Y, or -Z where normal lies along Y, to the view's top. Of world's own turn nothing is left, and its scale
// stays. In a light's view the camera is the one the view serves. world itself where normal is zeros. It tests no flag.
//   let world = cog_face_camera_fully(cog_world(in.instance), in.normal);
fn cog_face_camera_fully(world: mat4x4f, normal: vec3f) -> mat4x4f {
    // Which axis mirrors is lost in the world's turn, so a mirroring scale is X's.
    let side = cog_handedness(world);
    let scale = vec3f(side * length(world[0].xyz), length(world[1].xyz), length(world[2].xyz));
    // Square to the card as it is scaled, by products, since a scale may be 0.
    let front = side * normal * scale.yzx * scale.zxy;
    let to_camera = cog_get_way_to_camera(world[3].xyz);
    if dot(front, front) == 0.0 || dot(to_camera, to_camera) == 0.0 { return world; }
    let turn = cog_make_card_axes(to_camera, scene.up) * transpose(cog_make_card_axes(front, vec3f(0.0, 1.0, 0.0)));
    return mat4x4f(vec4f(turn[0] * scale.x, 0.0), vec4f(turn[1] * scale.y, 0.0), vec4f(turn[2] * scale.z, 0.0),
                   world[3]);
}
