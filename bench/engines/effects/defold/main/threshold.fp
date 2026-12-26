#version 140

in highp vec2 var_texcoord0;

out vec4 out_fragColor;

uniform mediump sampler2D source;

void main()
{
    out_fragColor = vec4(max(texture(source, var_texcoord0).rgb - 0.5, 0.0), 1.0);
}
