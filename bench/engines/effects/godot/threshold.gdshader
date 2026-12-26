shader_type canvas_item;

uniform sampler2D source : filter_linear, repeat_disable;

void fragment() {
	COLOR = vec4(max(texture(source, UV).rgb - 0.5, 0.0), 1.0);
}
