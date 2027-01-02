// cog:wgsl/fog: cog_fog, by which what is drawn by a game's own shader fades into its camera's fog, each blending in
// its own way, and the two it is made of, cog_fog_get and cog_fog_mix, which cog's shaders call: cog:shaders/unlit and
// cog:shaders/lit both in the fragment stage, with what out_of_fog spares between them, and cog:shaders/sprite and
// cog:shaders/text in a stage each (api.md, scene and Resources; architecture.md, Scene, Fog). They test IS_FOGGED
// themselves, and the flags of how the material blends, which are given beside that alone, and NO_FOG, a material's
// feature, for which scene gives none of those.

#include cog:wgsl/scene

// How much fog of the pass's camera there is at world_position, 0 to 1, and 0 where there is none. In either stage: in
// the vertex one, and passed on, it costs far less, and is right for what faces the camera and is small in the picture.
fn cog_fog_get(world_position: vec3f) -> f32 {
//#if IS_FOGGED & !NO_FOG
    var metres = distance(world_position, scene.camera_position);
    if scene.fog_along > 0.0 {
        // Behind the camera's place it is below 0.
        metres = -(scene.view * vec4f(world_position, 1.0)).z * scene.fog_along;
    }
    metres = max(metres - scene.fog_start, 0.0);
    // The three forms in one, the rates of the two others being 0.
    let hidden = min(metres * scene.fog_rates.x, 1.0) + 1.0 -
                 exp(-metres * (scene.fog_rates.y + metres * scene.fog_rates.z));
    return hidden * scene.fog_most;
//#else
    return 0.0;
//#endif
}

// color, linear, in so much fog, its alpha as it was, by how the material blends: to the fog's colour where it does not
// or by its alpha, to nothing where it adds and to white where it multiplies. In the fragment stage.
fn cog_fog_mix(color: vec4f, fog: f32) -> vec4f {
//#if IS_FOGGED & !NO_FOG
//#if IS_BLENDED_PREMULTIPLIED
    let hidden_color = scene.fog_color * color.a;
//#elif IS_BLENDED_ADD
    let hidden_color = vec3f(0.0);
//#elif IS_BLENDED_MULTIPLY
    let hidden_color = vec3f(1.0);
//#else
    let hidden_color = scene.fog_color;
//#endif
    return vec4f(mix(color.rgb, hidden_color, fog), color.a);
//#else
    return color;
//#endif
}

// color, linear, in the fog of the pass's camera at world_position, its alpha as it was: color itself where there is no
// fog. Called last in the fragment stage, after the light and what glows.
fn cog_fog(color: vec4f, world_position: vec3f) -> vec4f {
    return cog_fog_mix(color, cog_fog_get(world_position));
}
