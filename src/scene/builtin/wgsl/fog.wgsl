// cog:wgsl/fog: cog_fog, by which what is drawn fades into the colour of its camera's fog, for cog:shaders/unlit and
// cog:shaders/lit and for a game's own shader alike (api.md, scene and Resources; architecture.md, Scene, Fog).

#include cog:wgsl/scene

// color, linear, in the fog of the pass's camera at world_position, its alpha as it was: color itself where there is no
// fog. Called last in the fragment stage, after the light and what glows. It tests IS_FOGGED itself.
fn cog_fog(color: vec4f, world_position: vec3f) -> vec4f {
//#if IS_FOGGED
    var metres = distance(world_position, scene.camera_position);
    if scene.fog_along > 0.0 {
        // Behind the camera's place it is below 0.
        metres = -(scene.view * vec4f(world_position, 1.0)).z * scene.fog_along;
    }
    metres = max(metres - scene.fog_start, 0.0);
    // The three forms in one, the rates of the two others being 0.
    let hidden = min(metres * scene.fog_rates.x, 1.0) + 1.0 -
                 exp(-metres * (scene.fog_rates.y + metres * scene.fog_rates.z));
    return vec4f(mix(color.rgb, scene.fog_color, hidden * scene.fog_most), color.a);
//#else
    return color;
//#endif
}
