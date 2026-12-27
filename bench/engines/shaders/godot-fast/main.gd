# Shaders in Godot by its fast way: a canvas item of the RenderingServer for each sprite and no node, with one material, its
# moment an instance uniform, moved by this one script.
extends Node2D

const WIDTH := 1920.0
const HEIGHT := 1080.0
const STEP := 1.0 / 60.0
# The items that may have a shader value of their own: Godot keeps 16 for each in a buffer of 1048576, the most its settings
# give; those past it stay whole.
const MOST_DISSOLVED := 65000

var atlas: Texture2D = preload("res://sprites.png")
var items: Array[RID] = []
var positions: PackedVector2Array = []
var angles: PackedFloat32Array = []
var scales: PackedVector2Array = []
var velocities: PackedVector2Array = []
var spins: PackedFloat32Array = []
var moments: PackedFloat32Array = []
var dissolve := ShaderMaterial.new()
var state := 1


func random() -> float:
	state = state * 16807 % 2147483647
	return state / 2147483647.0


func resize(wanted: int) -> void:
	for i in range(wanted, items.size()):
		RenderingServer.free_rid(items[i])
	for i in range(items.size(), wanted):
		var item := RenderingServer.canvas_item_create()
		RenderingServer.canvas_item_set_parent(item, get_canvas_item())
		positions.append(Vector2(random() * WIDTH, random() * HEIGHT))
		velocities.append(Vector2(random() * 400 - 200, random() * 400 - 200))
		angles.append(random() * TAU)
		spins.append(random() * 6 - 3)
		scales.append(Vector2.ONE * (0.5 + random()))
		var tint := Color(0.4 + 0.6 * random(), 0.4 + 0.6 * random(), 0.4 + 0.6 * random())
		var region := Rect2(i % 4 * 256, i / 4 % 4 * 256, 16, 16)
		RenderingServer.canvas_item_add_texture_rect_region(item, Rect2(-8, -8, 16, 16), atlas.get_rid(), region, tint)
		if i < MOST_DISSOLVED:
			RenderingServer.canvas_item_set_material(item, dissolve.get_rid())
		moments.append(random())
		items.append(item)
	items.resize(wanted)
	positions.resize(wanted)
	velocities.resize(wanted)
	angles.resize(wanted)
	spins.resize(wanted)
	moments.resize(wanted)
	scales.resize(wanted)


func _ready() -> void:
	dissolve.shader = preload("res://dissolve.gdshader")


func _process(_delta: float) -> void:
	var wanted := clock(Time.get_ticks_usec())
	if wanted == 0:
		get_tree().quit()
	if wanted > 0:
		resize(wanted)
	for i in items.size():
		var velocity := velocities[i]
		var at := positions[i] + velocity * STEP
		positions[i] = at
		if at.x < 0 and velocity.x < 0 or at.x > WIDTH and velocity.x > 0:
			velocities[i].x = -velocity.x
		if at.y < 0 and velocity.y < 0 or at.y > HEIGHT and velocity.y > 0:
			velocities[i].y = -velocity.y
		var angle := angles[i] + spins[i] * STEP
		angles[i] = angle
		moments[i] = fmod(moments[i] + STEP / 2, 1.0)
		if i < MOST_DISSOLVED:
			RenderingServer.canvas_item_set_instance_shader_parameter(items[i], &"moment", moments[i])
		RenderingServer.canvas_item_set_transform(items[i], Transform2D(angle, scales[i], 0, at))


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
