# Text in Godot: a Label for each paragraph, under the page's node, their words changed by this one script.
extends Node2D

const LENGTH := 500
const WORDS := (
		"the engine draws a page of text again in every frame and each line breaks where its words no longer"
		+ " fit so that old river stone light under quiet morning garden window travel between mountain summer"
		+ " little yellow lantern harbour winter silver branches remember distance machine number measure"
		+ " carefully with from over paper letters sentence paragraph because nothing stays same for long enough"
		+ " here"
)

class Paragraph:
	var head: String
	var tail: String
	var label: Label

var font: Font = preload("res://font.ttf")
var settings := LabelSettings.new()
var words := WORDS.split(" ")
var page := Node2D.new()
var paragraphs: Array[Paragraph] = []
var shown := 0
var is_still := false
var state := 1


func random() -> float:
	state = state * 16807 % 2147483647
	return state / 2147483647.0


func _ready() -> void:
	settings.font = font
	settings.font_size = 15
	# Lines 19 pixels apart, whatever the font's own height.
	settings.line_spacing = 19 - font.get_height(15)
	add_child(page)


# The paragraphs of ../paragraph.h.
func make_paragraph(i: int) -> Paragraph:
	var p := Paragraph.new()
	p.label = Label.new()
	p.label.modulate = Color(0.6 + 0.4 * random(), 0.6 + 0.4 * random(), 0.6 + 0.4 * random())
	p.head = "Paragraph %04d has been drawn " % (i + 1)
	p.tail = " times."
	while p.head.length() + 6 + p.tail.length() < LENGTH - 1:
		p.tail += " " + words[int(random() * 64)]
	p.tail = p.tail.left(LENGTH - 1 - p.head.length() - 6) + "."
	var shift := i / 20 % 8 * 2
	p.label.label_settings = settings
	p.label.autowrap_mode = TextServer.AUTOWRAP_WORD
	p.label.position = Vector2(i % 4 * 480 + 4 + shift, i / 4 % 5 * 216 + 4 + shift)
	# A character wider than elsewhere, since Godot counts the space a line ends in.
	p.label.size = Vector2(481, 0)
	p.label.text = p.head + "000000" + p.tail
	return p


func resize(wanted: int) -> void:
	for i in range(wanted, paragraphs.size()):
		paragraphs[i].label.queue_free()
	for i in range(paragraphs.size(), wanted):
		var p := make_paragraph(i)
		page.add_child(p.label)
		paragraphs.append(p)
	paragraphs.resize(wanted)


func _process(_delta: float) -> void:
	var wanted := clock(Time.get_ticks_usec())
	if wanted == 0:
		get_tree().quit()
	if wanted > 0:
		resize(wanted / LENGTH)
		is_still = wanted % LENGTH != 0
		shown = 0
	shown += 1
	if is_still:
		var at := shown % 200
		page.position.y = -at if at < 100 else at - 200
		return
	var number := "%06d" % shown
	for p in paragraphs:
		p.label.text = p.head + number + p.tail


# The clock of a run (../../clock.h).
const LOAD_USEC := 6_000_000

var times: PackedStringArray = []
var start := 0
var last := 0
var asked := false


# The number of characters from this frame on, 0 to end, or -1 for as many as before.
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
