// The demo's grey material: an entry's image times its tint, in shades of grey. It is a
// fragment stage alone, so canvas's vertex stage draws pictures and fills with it.
#include ../cog.canvas/canvas.wgsl

@fragment
fn grey_fragment(in: CanvasVaryings) -> @location(0) vec4<f32> {
	let color = canvas_sample(in) * in.tint;
	if !canvas_covers(in) {
		discard;
	}
	let shade = dot(color.rgb, vec3<f32>(0.2126, 0.7152, 0.0722));
	return canvas_output(vec4<f32>(shade, shade, shade, color.a));
}
