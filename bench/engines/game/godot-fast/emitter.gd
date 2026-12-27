# A person's particles: Godot's CPUParticles2D, which its docs give where many small systems weigh on the GPU.
extends RefCounted

const AMOUNT := 20

var image := AtlasTexture.new()
var material: CanvasItemMaterial = null
var is_spark: bool
var fading := Gradient.new()
var growing := Curve.new()


func _init(texture: Texture2D, spark: bool) -> void:
	is_spark = spark
	image.atlas = texture
	image.region = Rect2(16 if is_spark else 0, 0, 16, 16)
	var color := Color(1, 0.6, 0.2) if is_spark else Color(0.8, 0.8, 0.85, 0.6)
	fading.colors = [color, Color(color, 0)]
	growing.max_value = 2
	growing.add_point(Vector2(0, 1), 0, 1)
	growing.add_point(Vector2(1, 2), 1, 0)
	if is_spark:
		material = CanvasItemMaterial.new()
		material.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD


func make() -> Node2D:
	var particles := CPUParticles2D.new()
	particles.amount = AMOUNT
	particles.lifetime = 1
	particles.texture = image
	particles.material = material
	particles.local_coords = false
	particles.position.y = -4 if is_spark else 12
	particles.gravity = Vector2.ZERO
	particles.emission_shape = CPUParticles2D.EMISSION_SHAPE_RECTANGLE
	particles.emission_rect_extents = Vector2(8 if is_spark else 6, 0)
	particles.direction = Vector2(0, -1)
	particles.spread = 180.0 if is_spark else 20.0
	particles.initial_velocity_min = 20
	particles.initial_velocity_max = 80 if is_spark else 40
	particles.color_ramp = fading
	if is_spark:
		particles.scale_amount_min = 0.5
		particles.scale_amount_max = 0.5
	else:
		particles.scale_amount_curve = growing
	return particles
