shader_type canvas_item;

uniform sampler2D source : filter_linear, repeat_disable;
uniform sampler2D blurred : filter_linear, repeat_disable;

void fragment() {
	COLOR = vec4(texture(source, UV).rgb + texture(blurred, UV).rgb, 1.0);
}
