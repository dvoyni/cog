# The bloom: a SubViewport for the glows and one for each pass at half the size, each pass a ColorRect with a shader over the
# whole of its own, reading the one before, and the last over the screen. Each stands inside the one that reads it, since
# Godot draws a viewport's children before it.
extends ColorRect

# What is put in it is drawn under the bloom.
var drawn := new_viewport(Vector2i(1920, 1080))


static func new_viewport(pixels: Vector2i) -> SubViewport:
	var viewport := SubViewport.new()
	viewport.size = pixels
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	viewport.disable_3d = true
	return viewport


# A rectangle over the whole of a target, drawn by a shader from a viewport, which it holds.
static func set_pass(rect: ColorRect, pixels: Vector2i, shader: Shader, source: SubViewport) -> void:
	rect.size = pixels
	rect.material = ShaderMaterial.new()
	rect.material.shader = shader
	rect.add_child(source)
	rect.material.set_shader_parameter("source", source.get_texture())


# A viewport of half the size that holds one pass.
static func new_pass(shader: Shader, source: SubViewport, texel := Vector2.ZERO) -> SubViewport:
	var viewport := new_viewport(Vector2i(960, 540))
	var rect := ColorRect.new()
	set_pass(rect, viewport.size, shader, source)
	if texel != Vector2.ZERO:
		rect.material.set_shader_parameter("texel", texel)
	viewport.add_child(rect)
	return viewport


func _init() -> void:
	var blur: Shader = preload("res://blur.gdshader")
	# The scene stands in the threshold's viewport, so it is drawn before every pass.
	var threshold := new_pass(preload("res://threshold.gdshader"), drawn)
	var across := new_pass(blur, threshold, Vector2(1.0 / 960, 0))
	var down := new_pass(blur, across, Vector2(0, 1.0 / 540))
	set_pass(self, Vector2i(1920, 1080), preload("res://add.gdshader"), down)
	material.set_shader_parameter("blurred", down.get_texture())
	material.set_shader_parameter("source", drawn.get_texture())
