#version 140

in highp vec2 var_texcoord0;

out vec4 out_fragColor;

uniform mediump sampler2D source;
uniform mediump sampler2D blurred;

void main()
{
    out_fragColor = vec4(texture(source, var_texcoord0).rgb + texture(blurred, var_texcoord0).rgb, 1.0);
}
