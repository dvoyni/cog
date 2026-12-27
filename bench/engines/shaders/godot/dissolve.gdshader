shader_type canvas_item;

instance uniform float moment;
varying vec4 tint;

void vertex() {
	tint = COLOR;
}

float hash(vec2 c) {
	return fract(52.9829189 * fract(dot(c, vec2(0.06711056, 0.00583715))));
}

float noise(vec2 p) {
	p *= 0.4;
	vec2 c = floor(p), f = p - c;
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(c), hash(c + vec2(1.0, 0.0)), f.x),
			mix(hash(c + vec2(0.0, 1.0)), hash(c + vec2(1.0, 1.0)), f.x), f.y);
}

// The images stand every 256 pixels of the 1024: a fragment's place on its own, in pixels.
void fragment() {
	vec4 color = texture(TEXTURE, UV);
	float n = noise(fract(UV * 4.0) * 256.0);
	float edge = 1.0 - smoothstep(moment, moment + 0.15, n);
	COLOR = vec4(mix(color.rgb, vec3(1.0, 0.6, 0.1), edge), color.a * step(moment, n)) * tint;
}
