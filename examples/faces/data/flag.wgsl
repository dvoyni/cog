// The example's own shader, of the flag: a cog on cloth, drawn in the shape its morph targets give it by cog_morph, and
// lit from both sides as cog:shaders/lit lights a surface.

#include cog:wgsl/lighting
#include cog:wgsl/morph

const CLOTH = vec3f(0.90, 0.50, 0.06);
const COG = vec3f(0.035, 0.12, 0.22);
const TEETH: f32 = 9.0;

struct Vertex {
    @builtin(instance_index) instance: u32,
    @builtin(vertex_index) vertex: u32,
    @location(0) position: vec3f,
    @location(1) normal: vec3f,
}

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) world_position: vec3f,
    @location(1) normal: vec3f,
    @location(2) cloth: vec2f, // the place on the cloth from the pole, before anything moves it
    @location(3) @interpolate(flat) layers: u32,
}

@vertex fn vs_color(in: Vertex) -> Fragment {
    let shape = cog_morph(in.instance, in.vertex, CogShape(in.position, in.normal, vec4f(0.0)));
    let world = cog_world(in.instance);
    let at = world * vec4f(shape.position, 1.0);
    return Fragment(scene.projection * scene.view * at, at.xyz, cog_normal_to_world(world, shape.normal),
                    in.position.xy, cog_layers(in.instance));
}

// How far at is outside the cog, or below 0 inside it: a wheel with teeth and a hole.
fn get_cog_distance(at: vec2f) -> f32 {
    let away = length(at);
    let tooth = smoothstep(-0.25, 0.25, cos(atan2(at.y, at.x) * TEETH));
    return max(away - mix(0.150, 0.195, tooth), 0.070 - away);
}

@fragment fn fs_color(in: Fragment, @builtin(front_facing) front_facing: bool) -> @location(0) vec4f {
    let distance = get_cog_distance(in.cloth - vec2f(0.48, 0.0));
    let edge = fwidth(distance);
    let color = mix(COG, CLOTH, smoothstep(-edge, edge, distance));
    let normal = normalize(in.normal) * select(-1.0, 1.0, front_facing);
    return vec4f(cog_lighting(CogSurface(in.world_position, normal, color, 0.0, 0.8, 1.0), in.layers), 1.0);
}
