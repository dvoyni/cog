shader_type canvas_item;

uniform sampler2D source : filter_linear, repeat_disable;
uniform vec2 texel;

void fragment() {
	vec4 sum = vec4(0.0);
	for (int i = -8; i <= 8; i++) {
		sum += exp(float(-i * i) / 32.0) * vec4(texture(source, UV + float(i) * texel).rgb, 1.0);
	}
	COLOR = vec4(sum.rgb / sum.a, 1.0);
}
