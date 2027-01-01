// cog:wgsl/lighting: the metallic-roughness lighting of cog:shaders/lit (api.md, Resources; architecture.md, Scene,
// Materials and Lights), so a custom shader including it lights the same way. The BRDF is the glTF 2.0
// specification's (Appendix B), the range falloff and spot cone KHR_lights_punctual's, each light scaled by its colour
// times its intensity, and the scene's ambient light a flat term, its colour times the base colour, darkened by
// occlusion, in whose place a metal reflects a sky, a horizon and a ground, until a scene has an environment. It
// includes cog:wgsl/scene, whose scene and lights it reads, and cog:wgsl/shadows, for its cog_shadow.

#include cog:wgsl/scene
#include cog:wgsl/shadows

const COG_PI: f32 = 3.14159265358979;

// A point of a surface, as lighting needs it: its world position, its unit normal in world space, and its material,
// all linear.
struct CogSurface {
    position: vec3f,
    normal: vec3f,
    base_color: vec3f,
    metallic: f32,  // 0 to 1
    roughness: f32, // 0 to 1, perceptual: squared into the BRDF's alpha
    occlusion: f32, // 0 to 1, how much of the ambient light reaches it: 1 where nothing darkens it
}

// What one light gives a point: the unit direction toward the light, and the radiance arriving along it.
struct CogLightSample {
    direction: vec3f,
    radiance: vec3f,
}

// -1 where world mirrors, its upper 3x3's determinant negative, else 1.
fn cog_handedness(world: mat4x4f) -> f32 {
    return select(1.0, -1.0, dot(world[0].xyz, cross(world[1].xyz, world[2].xyz)) < 0.0);
}

// turned at unit length, or given's where turned has none to keep, as under a world transform scaled to 0: a normal of
// one corner divided by 0 would spoil every pixel of its triangles.
fn cog_make_unit(turned: vec3f, given: vec3f) -> vec3f {
    return normalize(select(turned, given, dot(turned, turned) < 1e-35));
}

// A normal in object space turned into world space under world: through its upper 3x3's inverse transpose, as the
// cofactors give it, so a non-uniform scale keeps normals perpendicular to their surfaces; unit length. As it is where
// world leaves it none.
fn cog_normal_to_world(world: mat4x4f, normal: vec3f) -> vec3f {
    let x = world[0].xyz;
    let y = world[1].xyz;
    let z = world[2].xyz;
    let cofactors = mat3x3f(cross(y, z), cross(z, x), cross(x, y));
    return cog_make_unit(cofactors * normal, normal) * cog_handedness(world);
}

// A tangent in object space, its w the bitangent's sign as glTF has it, turned into world space under world: w flips
// with a mirroring world transform, so the bitangent cog_normal_from_map makes stays the one the mesh meant.
fn cog_tangent_to_world(world: mat4x4f, tangent: vec4f) -> vec4f {
    let turned = (world * vec4f(tangent.xyz, 0.0)).xyz;
    return vec4f(cog_make_unit(turned, tangent.xyz), tangent.w * cog_handedness(world));
}

// The flat normal of the triangle drawn at world position position, facing the viewer, from its screen-space
// derivatives: glTF's for a mesh without normals. In a fragment shader, in uniform control flow.
fn cog_flat_normal(position: vec3f) -> vec3f {
    return normalize(cross(dpdy(position), dpdx(position)));
}

// normal tilted by texel, a normal texture's RG in tangent space, through the tangent frame of normal and tangent,
// whose w is the bitangent's sign, as glTF defines its normal texture, the tilt multiplied by scale. Z is worked out
// from the two, so a texture of two channels, as BC5, works as one of three.
fn cog_normal_from_map(normal: vec3f, tangent: vec4f, texel: vec2f, scale: f32) -> vec3f {
    let t = normalize(tangent.xyz);
    let b = cross(normal, t) * tangent.w;
    let xy = texel * 2.0 - 1.0;
    let z = sqrt(saturate(1.0 - dot(xy, xy)));
    return normalize((t * xy.x + b * xy.y) * scale + normal * z);
}

// The unit direction from position toward the viewer of the pass: toward the camera under a perspective projection,
// back along the view under an orthographic one.
fn cog_view_direction(position: vec3f) -> vec3f {
    if scene.projection[3][3] == 1.0 {
        return normalize(vec3f(scene.view[0][2], scene.view[1][2], scene.view[2][2]));
    }
    return normalize(scene.camera_position - position);
}

// What light gives position: a directional light along its direction; a point or spot light falling off with the
// square of the distance, smoothly to none at its range; a spot light full inside its inner cone, none outside its
// outer one, and blended between.
fn cog_light_sample(light: CogLight, position: vec3f) -> CogLightSample {
    var arriving: CogLightSample;
    arriving.radiance = light.color * light.intensity;
    if light.kind == 0u {
        arriving.direction = -light.direction;
        return arriving;
    }
    let to_light = light.position - position;
    let distance_squared = max(dot(to_light, to_light), 1e-8);
    arriving.direction = to_light * inverseSqrt(distance_squared);
    let ratio_squared = distance_squared / (light.range * light.range);
    arriving.radiance *= saturate(1.0 - ratio_squared * ratio_squared) / distance_squared;
    if light.kind == 2u {
        let scale = 1.0 / max(light.inner_cos - light.outer_cos, 0.001);
        let cone = saturate((dot(light.direction, -arriving.direction) - light.outer_cos) * scale);
        arriving.radiance *= cone * cone;
    }
    return arriving;
}

// The light surface sends toward view for each unit of radiance arriving from to_light, both unit directions: glTF's
// BRDF, Lambertian diffuse and GGX specular with the separable Smith visibility and Schlick's Fresnel, times the cosine
// at the surface. None from behind it.
fn cog_brdf(surface: CogSurface, view: vec3f, to_light: vec3f) -> vec3f {
    let n_dot_l = dot(surface.normal, to_light);
    if n_dot_l <= 0.0 { return vec3f(0.0); }
    let metallic = saturate(surface.metallic);
    let roughness = saturate(surface.roughness);
    let alpha = roughness * roughness;
    let alpha_squared = alpha * alpha;
    let half_way = normalize(to_light + view);
    let n_dot_v = max(abs(dot(surface.normal, view)), 1e-4);
    let n_dot_h = saturate(dot(surface.normal, half_way));
    let v_dot_h = saturate(dot(view, half_way));
    let f0 = mix(vec3f(0.04), surface.base_color, metallic);
    let fresnel = f0 + (1.0 - f0) * pow(1.0 - v_dot_h, 5.0);
    let f = n_dot_h * n_dot_h * (alpha_squared - 1.0) + 1.0;
    let distribution = alpha_squared / max(COG_PI * f * f, 1e-9);
    let visibility = 1.0 / (n_dot_l + sqrt(alpha_squared + (1.0 - alpha_squared) * n_dot_l * n_dot_l)) /
                     (n_dot_v + sqrt(alpha_squared + (1.0 - alpha_squared) * n_dot_v * n_dot_v));
    let diffuse = (1.0 - fresnel) * surface.base_color * (1.0 - metallic) / COG_PI;
    return (diffuse + fresnel * distribution * visibility) * n_dot_l;
}

// The light surface sends toward the pass's viewer, emission aside: the scene's ambient light times its base colour and
// its occlusion, and every light in lights whose layers share a bit with layers, a node's own, a point or a spot light
// skipped before anything is worked out where surface is past its range, and a spot light where it is outside its outer
// cone, since it gives nothing there. A light is darkened by its own shadow alone, cog_shadow, which is asked for where it
// reaches surface from its front. In proportion to metallic, the ambient light is what the surface reflects of three
// fixed colours, chosen by eye: a horizon of 1, which the reflected direction leaves for a sky as it rises and for a
// ground as it sinks, the more slowly the rougher the surface.
fn cog_lighting(surface: CogSurface, layers: u32) -> vec3f {
    let view = cog_view_direction(surface.position);
    let up = reflect(-view, surface.normal).y;
    let sky_or_ground = select(vec3f(0.20, 0.17, 0.14), vec3f(1.5, 1.6, 1.75), up > 0.0);
    let from_horizon = smoothstep(0.0, mix(0.3, 1.4, saturate(surface.roughness)), abs(up));
    var color = scene.ambient_light * surface.base_color * surface.occlusion *
                mix(vec3f(1.0), sky_or_ground, from_horizon * saturate(surface.metallic));
    for (var i = 0u; i < scene.light_count; i++) {
        if (lights[i].layers & layers) == 0u { continue; }
        let to_light = lights[i].position - surface.position;
        if lights[i].kind != 0u && dot(to_light, to_light) >= lights[i].range * lights[i].range { continue; }
        if lights[i].kind == 2u &&
           dot(lights[i].direction, -to_light) <= lights[i].outer_cos * length(to_light) { continue; }
        let arriving = cog_light_sample(lights[i], surface.position);
        if dot(surface.normal, arriving.direction) <= 0.0 { continue; }
        color += cog_brdf(surface, view, arriving.direction) * arriving.radiance *
                 cog_shadow(i, surface.position, surface.normal);
    }
    return color;
}
