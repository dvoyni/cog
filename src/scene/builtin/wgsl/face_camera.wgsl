// cog:wgsl/face_camera: cog_face_camera, an entity's world transform turned so that its card, a flat mesh, faces the
// camera, for cog:shaders/unlit and cog:shaders/lit under FACE_CAMERA and for a game's own shader alike (api.md, scene
// and Resources; architecture.md, Scene, Levels of detail).

#include cog:wgsl/scene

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
    let front = mat3x3f(cross(y, z), cross(z, x), cross(x, y)) * select(normal, -normal, dot(x, cross(y, z)) < 0.0);
    let to_camera = select(scene.detail.xyz - world[3].xyz, -scene.detail.xyz, scene.detail.w < 0.0);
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
