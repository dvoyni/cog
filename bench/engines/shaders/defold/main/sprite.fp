#version 140

in mediump vec2 var_texcoord0;
in mediump vec4 var_color;
in highp float var_moment;
in highp vec2 var_pixel;

out vec4 out_fragColor;

uniform mediump sampler2D texture_sampler;

highp float hash(highp vec2 c) { return fract(52.9829189 * fract(dot(c, vec2(0.06711056, 0.00583715)))); }
highp float noise(highp vec2 p) {
    p *= 0.4;
    highp vec2 c = floor(p), f = p - c;
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(c), hash(c + vec2(1.0, 0.0)), f.x),
               mix(hash(c + vec2(0.0, 1.0)), hash(c + vec2(1.0, 1.0)), f.x), f.y);
}

void main()
{
    vec4 color = texture(texture_sampler, var_texcoord0.xy);
    float n = noise(var_pixel);
    float edge = 1.0 - smoothstep(var_moment, var_moment + 0.15, n);
    out_fragColor = vec4(mix(color.rgb, vec3(1.0, 0.6, 0.1) * color.a, edge), color.a) * step(var_moment, n) * var_color;
}
