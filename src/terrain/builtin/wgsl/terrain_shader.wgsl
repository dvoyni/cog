// cog:shaders/terrain: a terrain's land in the color pass (api.md, Resources; architecture.md, Terrain), placed by
// cog:wgsl/terrain, painted by cog:wgsl/ground and lit through cog:wgsl/lighting, as cog:shaders/lit is. Its material's
// textures are arrays with a layer for each ground, read only where they are given: without base colours it is white,
// without metallic-roughness rough and no metal, and without heights its grounds meet by their weights alone. The
// feature OCCLUSION has the red of the metallic-roughness darken the ambient light, and cog:wgsl/ground's features are
// its own too. Far away the terrain's colour picture takes the grounds' place, where it has one, on the smooth land,
// rough and no metal, and there no texture of the grounds is read. The entity's cog_tint multiplies its colour. Under
// IS_FOGGED, the variant for a pass whose camera has fog, its colour goes into that by cog:wgsl/fog, for each pixel,
// less what out_of_fog spares it. A pass named depth draws it too, with a fragment stage only where there are holes to
// cut.

#include cog:wgsl/fog
#include cog:wgsl/ground

// Read by no entry point, and declared as other scene shaders declare it, so that they share group 0's layout.
@group(0) @binding(2) var<storage> instances: array<vec4f>;

@group(1) @binding(2) var base_color_texture: texture_2d_array<f32>;
@group(1) @binding(3) var normal_texture: texture_2d_array<f32>;
@group(1) @binding(4) var metallic_roughness_texture: texture_2d_array<f32>;
@group(1) @binding(5) var height_texture: texture_2d_array<f32>;

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) world_position: vec3f,
    @location(1) color: vec4f,
    @location(2) @interpolate(flat) layers: u32,
    @location(3) @interpolate(flat) instance: u32,
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) corner: vec2f) -> Fragment {
    let world_position = cog_terrain_place(instance, corner);
    return Fragment(scene.projection * scene.view * vec4f(world_position, 1.0), world_position,
                    cog_tint_get(instance), cog_layers(instance), instance);
}

@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {
    let land_normal = cog_terrain_normal(in.instance, in.world_position);
    var normal = land_normal;
    var base_color = vec3f(1.0);
    var metallic = 0.0;
    var roughness = 1.0;
    var occlusion = 1.0;
    let at = cog_ground_place(in.world_position, normal);
//#if HAS_BASE_COLOR_TEXTURE | HAS_NORMAL_TEXTURE | HAS_METALLIC_ROUGHNESS_TEXTURE
    var splat = cog_terrain_splat(in.instance, in.world_position);
//#endif
    let picture = cog_terrain_picture(in.instance, in.world_position);
    cog_terrain_cut_holes(in.instance, in.world_position);
    if picture.a < 1.0 {
//#if HAS_HEIGHT_TEXTURE & (HAS_BASE_COLOR_TEXTURE | HAS_NORMAL_TEXTURE | HAS_METALLIC_ROUGHNESS_TEXTURE)
        splat = cog_ground_weigh(height_texture, splat, at);
//#endif
//#if HAS_BASE_COLOR_TEXTURE
        base_color = cog_ground_blend(base_color_texture, splat, at).rgb;
//#endif
//#if HAS_NORMAL_TEXTURE
        normal = cog_ground_blend_normals(normal_texture, splat, at);
//#endif
//#if HAS_METALLIC_ROUGHNESS_TEXTURE
        let metallic_roughness = cog_ground_blend(metallic_roughness_texture, splat, at);
        roughness = metallic_roughness.g;
        metallic = metallic_roughness.b;
//#endif
//#if HAS_METALLIC_ROUGHNESS_TEXTURE & OCCLUSION
        occlusion = metallic_roughness.r;
//#endif
    }
//#if HAS_COLOR_PICTURE
    base_color = mix(base_color, picture.rgb, picture.a);
    normal = normalize(mix(normal, land_normal, picture.a));
    metallic = mix(metallic, 0.0, picture.a);
    roughness = mix(roughness, 1.0, picture.a);
    occlusion = mix(occlusion, 1.0, picture.a);
//#endif
    let surface = CogSurface(in.world_position, normal, in.color.rgb * base_color, metallic, roughness, occlusion);
//#if IS_FOGGED
    return cog_fog_mix(vec4f(cog_lighting(surface, in.layers), in.color.a),
                       cog_fog_get(in.world_position) * (1.0 - saturate(ground_material.out_of_fog)));
//#else
    return vec4f(cog_lighting(surface, in.layers), in.color.a);
//#endif
}

struct DepthFragment {
    @builtin(position) position: vec4f,
    @location(0) world_position: vec3f,
    @location(1) @interpolate(flat) instance: u32,
}

@vertex fn vs_depth(@builtin(instance_index) instance: u32, @location(0) corner: vec2f) -> DepthFragment {
    let world_position = cog_terrain_place(instance, corner);
    return DepthFragment(scene.projection * scene.view * vec4f(world_position, 1.0), world_position, instance);
}

//#if HAS_HOLES
@fragment fn fs_depth(in: DepthFragment) {
    cog_terrain_cut_holes(in.instance, in.world_position);
}
//#endif
