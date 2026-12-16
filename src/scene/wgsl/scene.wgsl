// cog:wgsl/scene: group 0 of the scene shader contract (api.md, scene; architecture.md, Scene, Materials), all but the
// material instance data, which a scene shader declares itself with its own struct:
//     @group(0) @binding(2) var<storage> instances: array<MyInstance>;
// and the time into a node's animation and its fade, which a shader reads its animation data by.
// Index nodes and instances with @builtin(instance_index): each draw's nodes start at index 0 of the ranges bound.

// The pass's view and the scene's own data.
struct CogScene {
    view: mat4x4f,
    projection: mat4x4f,
    camera_position: vec3f,
    time: f32,           // seconds on the scene clock
    ambient_light: vec3f, // linear RGB
    light_count: u32,    // of lights
}

// An animation a node plays, all zero for none: where its data starts in animation_data, its start, its speed and
// duration, and whether it loops, 0 or 1. cog_animation_time gives the time into it.
struct CogNodeAnimation {
    data_offset: u32, // in u32s
    start: f32,       // the scene time times speed where it was at 0: moved when its speed changes
    speed: f32,
    duration: f32,    // seconds; 0 = none
    looping: u32,
}

// A node drawn: its world transform, its layers, the animation it plays and the one it fades from.
struct CogNode {
    world: mat4x4f,
    layers: u32,
    animation: CogNodeAnimation,
    previous_animation: CogNodeAnimation,
    fade_start: f32,  // on the scene clock
    fade_length: f32, // seconds; 0 = no fade
}

// A light visible to the pass's view, in world space, with its defaults applied. It lights only nodes whose layers
// share a bit with its own.
struct CogLight {
    position: vec3f,
    kind: u32,        // 0 directional, 1 point, 2 spot
    direction: vec3f, // unit, the way it shines: down its node's -Z
    range: f32,
    color: vec3f,     // linear RGB
    intensity: f32,   // a multiplier of its colour
    inner_cos: f32,   // spot: cosines of its half-angles
    outer_cos: f32,
    layers: u32,
    cast_shadows: u32, // 0 or 1: a request, for pipelines with shadows
}

@group(0) @binding(0) var<uniform> scene: CogScene;
@group(0) @binding(1) var<storage> nodes: array<CogNode>;
@group(0) @binding(3) var<storage> lights: array<CogLight>;
@group(0) @binding(4) var<storage> animation_data: array<u32>;

// The seconds into animation at the scene's time, as cog_legacy_node_get_animation_time gives it: wrapped at its duration
// when it loops, held between 0 and its duration when it does not. 0 for none.
fn cog_animation_time(animation: CogNodeAnimation) -> f32 {
    if animation.duration <= 0.0 { return 0.0; }
    let time = scene.time * animation.speed - animation.start;
    if animation.looping == 0u { return clamp(time, 0.0, animation.duration); }
    return time - animation.duration * floor(time / animation.duration);
}

// How far node has faded from its previous animation to its animation at the scene's time, from 0 to 1: 1 once the
// fade has ended, and with no fade. A shader mixes the two by it, as mix(previous, current, fade).
fn cog_animation_fade(node: CogNode) -> f32 {
    if node.fade_length <= 0.0 { return 1.0; }
    return clamp((scene.time - node.fade_start) / node.fade_length, 0.0, 1.0);
}
