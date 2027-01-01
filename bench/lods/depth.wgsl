// A pass of depth alone for cog:shaders/lit, which comes before this (internals.c).

struct DepthFragment {
    @builtin(position) position: vec4f,
//#if IS_FADING
    @location(0) @interpolate(flat) instance: u32,
//#endif
}

@vertex fn vs_depth(in: Vertex) -> DepthFragment {
    var out: DepthFragment;
    out.position = scene.projection * scene.view * place_vertex(in, in.instance, in.vertex).position;
//#if IS_FADING
    out.instance = in.instance;
//#endif
    return out;
}

//#if IS_FADING
@fragment fn fs_depth(in: DepthFragment) {
    cog_fade(in.instance, in.position.xy);
}
//#endif
