# A person's particles: Godot's GPUParticles2D, their motion a ParticleProcessMaterial that all of a kind share.
extends RefCounted

const AMOUNT := 20

var image := AtlasTexture.new()
var material: CanvasItemMaterial = null
var process := ParticleProcessMaterial.new()


func _init(texture: Texture2D, is_spark: bool) -> void:
	image.atlas = texture
	image.region = Rect2(16 if is_spark else 0, 0, 16, 16)
	process.gravity = Vector3.ZERO
	process.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	process.emission_shape_offset = Vector3(0, -4 if is_spark else 12, 0)
	process.emission_box_extents = Vector3(8 if is_spark else 6, 0, 0)
	process.direction = Vector3(0, -1, 0)
	process.spread = 180.0 if is_spark else 20.0
	process.initial_velocity_min = 20
	process.initial_velocity_max = 80 if is_spark else 40
	var fading := Gradient.new()
	var color := Color(1, 0.6, 0.2) if is_spark else Color(0.8, 0.8, 0.85, 0.6)
	fading.colors = [color, Color(color, 0)]
	var ramp := GradientTexture1D.new()
	ramp.gradient = fading
	process.color_ramp = ramp
	if is_spark:
		process.scale_min = 0.5
		process.scale_max = 0.5
		material = CanvasItemMaterial.new()
		material.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD
	else:
		var curve := Curve.new()
		curve.max_value = 2
		curve.add_point(Vector2(0, 1), 0, 1)
		curve.add_point(Vector2(1, 2), 1, 0)
		var growing := CurveTexture.new()
		growing.curve = curve
		process.scale_curve = growing


func make() -> Node2D:
	var particles := GPUParticles2D.new()
	particles.amount = AMOUNT
	particles.lifetime = 1
	particles.texture = image
	particles.material = material
	particles.process_material = process
	return particles
