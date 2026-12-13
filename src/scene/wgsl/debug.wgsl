// cog:shaders/debug: the debug shapes, drawn last in a color pass over what it holds (architecture.md, Scene, Debug
// drawing). Not a material shader: it needs nothing from the pipeline, only the view and projection it is given and
// lines of a position and a colour, sRGB-encoded with linear alpha, as cog_color is. fs_debug draws them where they
// are in front, fs_hidden faint where they are hidden.

struct Debug {
    view_projection: mat4x4f,
}

@group(0) @binding(0) var<uniform> debug: Debug;

struct Out {
    @builtin(position) position: vec4f,
    @location(0) color: vec4f,
}

fn linear(c: vec3f) -> vec3f {
    return select(pow((c + 0.055) / 1.055, vec3f(2.4)), c / 12.92, c <= vec3f(0.04045));
}

@vertex fn vs_debug(@location(0) position: vec3f, @location(1) color: vec4f) -> Out {
    return Out(debug.view_projection * vec4f(position, 1.0), vec4f(linear(color.rgb), color.a));
}

@fragment fn fs_debug(in: Out) -> @location(0) vec4f {
    return in.color;
}

// A hidden part's share of its colour.
const hidden_alpha = 0.3;

@fragment fn fs_hidden(in: Out) -> @location(0) vec4f {
    return vec4f(in.color.rgb, in.color.a * hidden_alpha);
}
