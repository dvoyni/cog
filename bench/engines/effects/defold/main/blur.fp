#version 140

in highp vec2 var_texcoord0;

out vec4 out_fragColor;

uniform mediump sampler2D source;

uniform fs_uniforms
{
    highp vec4 texel;
};

void main()
{
    highp vec4 sum = vec4(0.0);
    for (int i = -8; i <= 8; i++)
        sum += exp(float(-i * i) / 32.0) * vec4(texture(source, var_texcoord0 + float(i) * texel.xy).rgb, 1.0);
    out_fragColor = vec4(sum.rgb / sum.a, 1.0);
}
