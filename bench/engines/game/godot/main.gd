# The small game in Godot: a TileMapLayer for each layer, a Node2D for each person holding its smoke, its Sprite2D and
# its sparks under a node that sorts by Y, a Camera2D, and the HUD of Controls in a CanvasLayer.
extends Node2D

const Emitter := preload("res://emitter.gd")
const TILE := 32
const COLUMNS := 64
const ROWS := 38
const STEP := 1.0 / 60.0

class Person:
	var x: float
	var y: float
	var speed: float
	var walked: float
	var direction: int
	var node: Node2D
	var sprite: Sprite2D

var looks: Array[Texture2D] = [
	preload("res://people0.png"), preload("res://people1.png"), preload("res://people2.png"), preload("res://people3.png"),
]
var particles: Texture2D = preload("res://particles.png")
var puffs := Emitter.new(particles, false)
var sparks := Emitter.new(particles, true)
var ground: Array[PackedInt32Array] = []
var above: Array[PackedInt32Array] = []
var crowd := Node2D.new()
var camera := Camera2D.new()
var bars: Array[TextureProgressBar] = []
var labels: Array[Label] = []
var people: Array[Person] = []
var shown := 0
var state := 1


func random() -> float:
	state = state * 16807 % 2147483647
	return state / 2147483647.0


# The rules of ../game.h.
func make_map() -> void:
	for row in ROWS:
		ground.append(PackedInt32Array())
		above.append(PackedInt32Array())
		for column in COLUMNS:
			ground[row].append(int(random() * 4))
			var is_wall := random() < 0.08 or row == 0 or row == ROWS - 1 or column == 0 or column == COLUMNS - 1
			above[row].append((8 if is_wall else 4) + int(random() * 4))


func is_wall_at(x: float, y: float) -> bool:
	return above[int(y) / TILE][int(x) / TILE] >= 8


func make_person(i: int) -> Person:
	var column := 0
	var row := 0
	while true:
		column = 1 + int(random() * (COLUMNS - 2))
		row = 1 + int(random() * (ROWS - 2))
		if above[row][column] < 8:
			break
	var p := Person.new()
	p.x = column * TILE + 8 + random() * 16
	p.y = row * TILE + 8 + random() * 16
	p.direction = int(random() * 4)
	p.speed = 40 + 60 * random()
	p.walked = random() * 8
	p.sprite = Sprite2D.new()
	p.sprite.texture = looks[i % 4]
	p.sprite.hframes = 8
	p.sprite.vframes = 4
	p.node = Node2D.new()
	p.node.position = Vector2(p.x, p.y)
	p.node.add_child(puffs.make())
	p.node.add_child(p.sprite)
	p.node.add_child(sparks.make())
	return p


const DX: Array[float] = [0, 0, -1, 1]
const DY: Array[float] = [1, -1, 0, 0]


func step_person(p: Person) -> void:
	var dx := DX[p.direction]
	var dy := DY[p.direction]
	p.x += dx * p.speed * STEP
	p.y += dy * p.speed * STEP
	if is_wall_at(p.x + dx * 14, p.y + dy * 14):
		p.direction ^= 1
	p.walked = fmod(p.walked + 10 * STEP, 8)
	p.node.position = Vector2(p.x, p.y)
	p.sprite.frame = p.direction * 8 + int(p.walked)


func camera_at() -> Vector2i:
	return Vector2i(roundi(64 + 64 * sin(shown * 0.01)), roundi(68 + 68 * sin(shown * 0.013)))


func bar_level(bar: int) -> float:
	return 0.5 + 0.5 * sin(shown * 0.02 + bar * 2)


func write_label(label: int) -> String:
	if label < 3:
		return "%s %3d/100" % [["Health", "Mana", "Stamina"][label], int(100 * bar_level(label))]
	match label:
		3: return "Frame %06d" % shown
		4: return "Camera %3d, %3d" % [camera_at().x, camera_at().y]
		5: return "Gold %05d" % (1000 + shown / 10)
		6: return "People %d" % people.size()
		7: return "Level 7 ranger"
		8: return "Find the old lantern"
		9: return "Inventory"
	return str((label - 9) % 10)


func place_label(label: int) -> Vector2:
	if label < 3:
		return Vector2(24, 16 + label * 28)
	if label < 9:
		return Vector2(1700, 16 + (label - 3) * 22)
	return Vector2(702, 838) if label == 9 else Vector2(702 + (label - 10) * 52 + 5, 861)


func add_layers() -> void:
	var source := TileSetAtlasSource.new()
	source.texture = preload("res://tiles.png")
	source.texture_region_size = Vector2i(TILE, TILE)
	for i in 12:
		source.create_tile(Vector2i(0, i))
	var tiles := TileSet.new()
	tiles.tile_size = Vector2i(TILE, TILE)
	tiles.add_source(source, 0)
	for map: Array[PackedInt32Array] in [ground, above]:
		var layer := TileMapLayer.new()
		layer.tile_set = tiles
		for row in ROWS:
			for column in COLUMNS:
				layer.set_cell(Vector2i(column, row), 0, Vector2i(0, map[row][column]))
		add_child(layer)


func cut(x: int, y: int, width: int, height: int) -> AtlasTexture:
	var image := AtlasTexture.new()
	image.atlas = preload("res://hud.png")
	image.region = Rect2(x, y, width, height)
	return image


func add_hud() -> void:
	var hud := CanvasLayer.new()
	add_child(hud)
	for i in 3:
		var bar := TextureProgressBar.new()
		bar.texture_under = cut(0, 0, 256, 20)
		bar.texture_progress = cut(0, 24, 256, 20)
		bar.tint_progress = [Color.from_rgba8(214, 64, 64), Color.from_rgba8(70, 120, 224), Color.from_rgba8(224, 178, 64)][i]
		bar.max_value = 1
		bar.step = 0
		bar.position = Vector2(16, 16 + i * 28)
		hud.add_child(bar)
		bars.append(bar)
	var slot := cut(0, 48, 48, 48)
	for i in 40:
		var box := TextureRect.new()
		box.texture = slot
		box.position = Vector2(702 + i % 10 * 52, 860 + i / 10 * 52)
		var item := TextureRect.new()
		item.texture = cut(i % 8 * 32, 96, 32, 32)
		item.position = Vector2(8, 8)
		box.add_child(item)
		hud.add_child(box)
	var settings := LabelSettings.new()
	settings.font = preload("res://font.ttf")
	settings.font_size = 15
	settings.font_color = Color.from_rgba8(238, 232, 213)
	for i in 20:
		var label := Label.new()
		label.label_settings = settings
		label.position = place_label(i)
		label.text = write_label(i)
		hud.add_child(label)
		labels.append(label)


func _ready() -> void:
	make_map()
	add_layers()
	crowd.y_sort_enabled = true
	add_child(crowd)
	camera.anchor_mode = Camera2D.ANCHOR_MODE_FIXED_TOP_LEFT
	add_child(camera)
	add_hud()


func resize(wanted: int) -> void:
	for i in range(wanted, people.size()):
		people[i].node.queue_free()
	for i in range(people.size(), wanted):
		var p := make_person(i)
		crowd.add_child(p.node)
		people.append(p)
	people.resize(wanted)
	labels[6].text = write_label(6)


func _process(_delta: float) -> void:
	var wanted := clock(Time.get_ticks_usec())
	if wanted == 0:
		get_tree().quit()
	if wanted > 0:
		resize(wanted)
	shown += 1
	for p in people:
		step_person(p)
	camera.position = camera_at()
	for i in 3:
		bars[i].value = bar_level(i)
	for i in 6:
		labels[i].text = write_label(i)


# The clock of a run (../../clock.h).
const LOAD_USEC := 6_000_000

var times: PackedStringArray = []
var start := 0
var last := 0
var asked := false


# The number of people from this frame on, 0 to end, or -1 for as many as before.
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
