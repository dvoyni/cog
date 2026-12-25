# Shaders in Godot: a Sprite2D node for each sprite with one material, its moment an instance uniform, moved by this one
# script.
extends Node2D

const WIDTH := 1920.0
const HEIGHT := 1080.0
const STEP := 1.0 / 60.0
# The items that may have a shader value of their own: Godot keeps 16 for each in a buffer of 1048576, the most its settings
# give; those past it stay whole.
const MOST_DISSOLVED := 65000

var atlas: Texture2D = preload("res://sprites.png")
var sprites: Array[Sprite2D] = []
var velocities: PackedVector2Array = []
var spins: PackedFloat32Array = []
var moments: PackedFloat32Array = []
var dissolve := ShaderMaterial.new()
var state := 1


func random() -> float:
	state = state * 16807 % 2147483647
	return state / 2147483647.0


func resize(wanted: int) -> void:
	for i in range(wanted, sprites.size()):
		sprites[i].queue_free()
	for i in range(sprites.size(), wanted):
		var sprite := Sprite2D.new()
		sprite.texture = atlas
		sprite.region_enabled = true
		sprite.region_rect = Rect2(i % 4 * 256, i / 4 % 4 * 256, 16, 16)
		sprite.position = Vector2(random() * WIDTH, random() * HEIGHT)
		velocities.append(Vector2(random() * 400 - 200, random() * 400 - 200))
		sprite.rotation = random() * TAU
		spins.append(random() * 6 - 3)
		sprite.scale = Vector2.ONE * (0.5 + random())
		sprite.modulate = Color(0.4 + 0.6 * random(), 0.4 + 0.6 * random(), 0.4 + 0.6 * random())
		moments.append(random())
		if i < MOST_DISSOLVED:
			sprite.material = dissolve
		add_child(sprite)
		sprites.append(sprite)
	sprites.resize(wanted)
	velocities.resize(wanted)
	spins.resize(wanted)
	moments.resize(wanted)


func _ready() -> void:
	dissolve.shader = preload("res://dissolve.gdshader")


func _process(_delta: float) -> void:
	var wanted := clock(Time.get_ticks_usec())
	if wanted == 0:
		get_tree().quit()
	if wanted > 0:
		resize(wanted)
	for i in sprites.size():
		var sprite := sprites[i]
		var velocity := velocities[i]
		var at := sprite.position + velocity * STEP
		sprite.position = at
		if at.x < 0 and velocity.x < 0 or at.x > WIDTH and velocity.x > 0:
			velocities[i].x = -velocity.x
		if at.y < 0 and velocity.y < 0 or at.y > HEIGHT and velocity.y > 0:
			velocities[i].y = -velocity.y
		sprite.rotation += spins[i] * STEP
		moments[i] = fmod(moments[i] + STEP / 2, 1.0)
		if i < MOST_DISSOLVED:
			sprite.set_instance_shader_parameter(&"moment", moments[i])


# The clock of a run (../../clock.h).
const LOAD_USEC := 6_000_000

var times: PackedStringArray = []
var start := 0
var last := 0
var asked := false


# The number of sprites from this frame on, 0 to end, or -1 for as many as before.
func clock(now: int) -> int:
	if asked and start == 0:
		start = now
		last = now
		return -1
	if asked:
		times.append("%.3f" % ((now - last) / 1000.0))
		last = now
		if now - start < LOAD_USEC:
			return -1
	var line := ",".join(times)
	times.clear()
	start = 0
	asked = true
	if OS.has_feature("web"):
		return JavaScriptBridge.get_interface("window").benchNext(line)
	print("BENCH ", line)
	return OS.read_string_from_stdin(64).to_int()
