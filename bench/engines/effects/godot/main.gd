# Effects in Godot: a Sprite2D node for each glow with a CanvasItemMaterial that adds, moved by this one script, under a
# bloom.
extends Node2D

const WIDTH := 1920.0
const HEIGHT := 1080.0
const STEP := 1.0 / 60.0

var glow: Texture2D = preload("res://glow.png")
var adding := CanvasItemMaterial.new()
var bloom := preload("res://bloom.gd").new()
var sprites: Array[Sprite2D] = []
var velocities: PackedVector2Array = []
var spins: PackedFloat32Array = []
var state := 1


func _ready() -> void:
	add_child(bloom)
	adding.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD


func random() -> float:
	state = state * 16807 % 2147483647
	return state / 2147483647.0


func resize(wanted: int) -> void:
	for i in range(wanted, sprites.size()):
		sprites[i].queue_free()
	for i in range(sprites.size(), wanted):
		var sprite := Sprite2D.new()
		sprite.texture = glow
		sprite.material = adding
		sprite.position = Vector2(random() * WIDTH, random() * HEIGHT)
		velocities.append(Vector2(random() * 400 - 200, random() * 400 - 200))
		sprite.rotation = random() * TAU
		spins.append(random() * 6 - 3)
		sprite.scale = Vector2.ONE * (0.5 + random())
		sprite.modulate = Color(40 / 255.0 * random(), 40 / 255.0 * random(), 40 / 255.0 * random())
		bloom.drawn.add_child(sprite)
		sprites.append(sprite)
	sprites.resize(wanted)
	velocities.resize(wanted)
	spins.resize(wanted)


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
