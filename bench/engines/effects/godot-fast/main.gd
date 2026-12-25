# Effects in Godot by its fast way: a canvas item of the RenderingServer for each glow, with a CanvasItemMaterial that adds,
# and no node, moved by this one script, under a bloom.
extends Node2D

const WIDTH := 1920.0
const HEIGHT := 1080.0
const STEP := 1.0 / 60.0

var glow: Texture2D = preload("res://glow.png")
var adding := CanvasItemMaterial.new()
var bloom := preload("res://bloom.gd").new()
var parent := Node2D.new()
var items: Array[RID] = []
var positions: PackedVector2Array = []
var angles: PackedFloat32Array = []
var scales: PackedVector2Array = []
var velocities: PackedVector2Array = []
var spins: PackedFloat32Array = []
var state := 1


func _ready() -> void:
	add_child(bloom)
	bloom.drawn.add_child(parent)
	adding.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD


func random() -> float:
	state = state * 16807 % 2147483647
	return state / 2147483647.0


func resize(wanted: int) -> void:
	for i in range(wanted, items.size()):
		RenderingServer.free_rid(items[i])
	for i in range(items.size(), wanted):
		var item := RenderingServer.canvas_item_create()
		RenderingServer.canvas_item_set_parent(item, parent.get_canvas_item())
		RenderingServer.canvas_item_set_material(item, adding.get_rid())
		positions.append(Vector2(random() * WIDTH, random() * HEIGHT))
		velocities.append(Vector2(random() * 400 - 200, random() * 400 - 200))
		angles.append(random() * TAU)
		spins.append(random() * 6 - 3)
		scales.append(Vector2.ONE * (0.5 + random()))
		var tint := Color(40 / 255.0 * random(), 40 / 255.0 * random(), 40 / 255.0 * random())
		RenderingServer.canvas_item_add_texture_rect(item, Rect2(-128, -128, 256, 256), glow.get_rid(), false, tint)
		items.append(item)
	items.resize(wanted)
	positions.resize(wanted)
	velocities.resize(wanted)
	angles.resize(wanted)
	spins.resize(wanted)
	scales.resize(wanted)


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
