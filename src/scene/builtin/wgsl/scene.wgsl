// cog:wgsl/scene: group 0 of the scene shader contract (api.md, scene; architecture.md, Scene, Materials), all but the
// material instance data, the mirror of its material's instance component, which a scene shader declares itself with
// its own struct, of the component's size:
//     @group(0) @binding(2) var<storage> instances: array<MyInstance>;
// the helpers finding an instance's data in the mirror, and the time into an entity's animation and its fade, which a
// shader reads its animation data by. Pass @builtin(instance_index) to the helpers, and index instances with its slot,
// as instances[cog_slot(instance)]: a view's draws share one range of indices, so a draw's instances are numbered from
// where its own start, not from 0. cog_clip discards a fragment outside its entity's cog_clip, which the built-in
// sprite and text shaders call, and a custom text or mesh shader calls with the fragment's position in its entity's
// local space.

// The pass's view and the scene's own data.
struct CogScene {
    view: mat4x4f,
    projection: mat4x4f,
    camera_position: vec3f,
    time: f32,           // seconds on the scene clock
    ambient_light: vec3f, // linear RGB
    light_count: u32,    // of lights
    detail: vec4f,       // the view's place, and in w its pixels a metre, times the game's detail. Where
                         // it is orthographic w is below 0, and the same at any distance, and in place of the place is
                         // the way it looks, of length 1. In a light's view all is its camera's
    up: vec3f,           // the way the top of the view that detail is of points, of length 1. In a light's view its
                         // camera's
    // The fog of the pass's camera, zeros where it has none, which cog:wgsl/fog reads, and cog:shaders/fog_background.
    fog_start: f32,      // metres
    fog_color: vec3f,    // linear RGB
    fog_most: f32,       // the most of a thing that it covers, 0 to 1
    fog_rates: vec3f,    // linear's, exponential's and squared's, 0 but for the form there is
    fog_far: f32,        // the far plane, in the view's own units
    fog_above: f32,      // how far the camera is above the height it is full up to, in the metres in which it halves
    fog_fall: f32,       // 1 over the metres in which it halves above that; 0 = the same at every height
    fog_along: f32,      // 0 under a perspective camera; under an orthographic one the metres in one of the view's units
    fog_at_camera: f32,  // how thick it is at the camera's height, 0 to 1, of full
}

// An animation an entity plays, all zero for none: where its data starts in animation_data, its start, its speed and
// duration, and whether it loops, 0 or 1. cog_animation_time gives the time into it.
struct CogAnimation {
    data_offset: u32, // in u32s
    start: f32,       // the scene time times speed where it was at 0: moved when its speed changes
    speed: f32,
    duration: f32,    // seconds; 0 = none
    looping: u32,
}

// What an entity plays: its animation and the one it fades from.
struct CogAnimations {
    animation: CogAnimation,
    previous_animation: CogAnimation,
    fade_start: f32,  // on the scene clock
    fade_length: f32, // seconds; 0 = no fade
}

// An entity's row of the mirror: the corners of its cog_clip's rectangle in its local space, lowest first, past every
// position for none; what it plays; its layers; and its cog_tint, linear, as four half floats, 1 each for none.
struct CogEntity {
    clip: vec4f,
    animations: CogAnimations,
    layers: u32,
    tint: vec2u,
}

// A light visible to the pass's view, in world space, with its defaults applied. It lights only entities whose layers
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
// The view's draws', one after another: each instance's slot in the mirror, as cog_slot gives it; then, in a view
// showing an entity given joints' matrices or moved vertices, or drawn by number, as many again: what leads to each
// instance's own, which cog:wgsl/moved reads, or its number.
@group(0) @binding(1) var<storage> indices: array<u32>;
@group(0) @binding(3) var<storage> lights: array<CogLight>;
@group(0) @binding(4) var<storage> animation_data: array<u32>;
// The mirror, by slot.
@group(0) @binding(5) var<storage> world_transforms: array<mat4x4f>;
@group(0) @binding(6) var<storage> entities: array<CogEntity>;

// How many pixels a metre covers at place, in the world, as cog_scene_detail_get_pixels gives it.
fn cog_detail_pixels(place: vec3f) -> f32 {
    if scene.detail.w < 0.0 { return -scene.detail.w; }
    return scene.detail.w / max(distance(place, scene.detail.xyz), 1e-6);
}

// -1 where world mirrors, its upper 3x3's determinant negative, else 1.
fn cog_handedness(world: mat4x4f) -> f32 {
    return select(1.0, -1.0, dot(world[0].xyz, cross(world[1].xyz, world[2].xyz)) < 0.0);
}

// The slot in the mirror of the draw's instance, where instances holds its material instance data.
fn cog_slot(instance: u32) -> u32 {
    // The top 8 bits are the share of a level that fades (cog:wgsl/fade), 0 for any other.
    return indices[instance] & 0xffffffu;
}

// The world transform of the draw's instance.
fn cog_world(instance: u32) -> mat4x4f {
    return world_transforms[cog_slot(instance)];
}

// The layers of the draw's instance.
fn cog_layers(instance: u32) -> u32 {
    return entities[cog_slot(instance)].layers;
}

// What the draw's instance plays.
fn cog_animations(instance: u32) -> CogAnimations {
    return entities[cog_slot(instance)].animations;
}

// The draw's instance's cog_tint, in linear RGB with its alpha: white for none.
fn cog_tint_get(instance: u32) -> vec4f {
    let tint = entities[cog_slot(instance)].tint;
    return vec4f(unpack2x16float(tint.x), unpack2x16float(tint.y));
}

// The number a plugin gave this drawing of the entity, by scene_api->drawing_add. An entity no plugin has drawn so has
// none to read.
fn cog_number_get(instance: u32) -> u32 {
    return indices[arrayLength(&indices) / 2u + instance];
}

// Discards the fragment where position, in the draw's instance's local space, lies outside its entity's cog_clip. The
// fragment stage's, called after anything taking derivatives.
fn cog_clip(instance: u32, position: vec2f) {
    let clip = entities[cog_slot(instance)].clip;
    if any(position < clip.xy) || any(position > clip.zw) { discard; }
}

// The seconds into animation at the scene's time, as scene_api->animation_get_time gives it: wrapped at its duration
// when it loops, held between 0 and its duration when it does not. 0 for none.
fn cog_animation_time(animation: CogAnimation) -> f32 {
    if animation.duration <= 0.0 { return 0.0; }
    let time = scene.time * animation.speed - animation.start;
    if animation.looping == 0u { return clamp(time, 0.0, animation.duration); }
    return time - animation.duration * floor(time / animation.duration);
}

// How far playing has faded from its previous animation to its animation at the scene's time, from 0 to 1: 1 once the
// fade has ended, and with no fade. A shader mixes the two by it, as mix(previous, current, fade).
fn cog_animation_fade(playing: CogAnimations) -> f32 {
    if playing.fade_length <= 0.0 { return 1.0; }
    return clamp((scene.time - playing.fade_start) / playing.fade_length, 0.0, 1.0);
}
