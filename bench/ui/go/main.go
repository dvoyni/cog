// UI's proof from Go through cgo: the screens bench.c builds from C, offscreen, one frame at a time, measured alike and
// printing the same rows. zig build bench-ui builds this folder beside cog's headers in include/ and, in lib/, the
// static libraries of the probes, uploads.c, which counts what a frame uploads, and layout.c, which times layout alone,
// and of cog. Go reads every measure as bench.c does, ui_api->update's time from either side of its call, and layout's
// from layout.c's, in C. Every call into cog an update makes is
// counted, as each crossing of cgo's border costs; what cog reads, the elements and the component lists, is in C's
// memory, as cgo requires.
package main

/*
#cgo CFLAGS: -I${SRCDIR}/include
#cgo LDFLAGS: ${SRCDIR}/lib/libprobes.a ${SRCDIR}/lib/libcog.a -lm
#cgo linux LDFLAGS: -lgcc_s -lpthread -ldl
#cgo darwin LDFLAGS: -framework Metal -framework QuartzCore -framework Foundation -framework CoreAudio -framework AudioToolbox -framework AppKit -framework CoreVideo -framework IOKit -framework CoreGraphics -framework Carbon -framework GameController -framework CoreHaptics
#include <cog.h>
#include <stdlib.h>
#include <string.h>
// Core, platform, gfx, ecs, scene and ui are apis, got right after the composition, whose functions cgo cannot call
// through their pointers, so each goes through a trampoline.
static const cog_core_api *core_api;
static const cog_platform_api *platform_api;
static const cog_gfx_api *gfx_api;
static const cog_ecs_api *ecs_api;
static const cog_scene_api *scene_api;
static const cog_ui_api *ui_api;
void layout_compose(void);
static void benchCompose(void) {
	cog_plugin_register_builtins();
	cog_decoder_register_builtins();
	layout_compose();
	core_api = cog_core_api_get();
	platform_api = cog_platform_api_get();
	gfx_api = cog_gfx_api_get();
	ecs_api = cog_ecs_api_get();
	scene_api = cog_scene_api_get();
	ui_api = cog_ui_api_get();
}
static cog_resource benchNewResourceId(void) { return core_api->new_resource_id(); }
static void benchOnUpdate(cog_update_fn fn) { platform_api->on_update(fn, NULL); }
static void benchSetUpdateRate(float rate) { platform_api->set_update_rate(rate, 0); }
static bool benchStep(void) { return platform_api->test_step(); }
static void benchMouseMove(cog_vec2 position) { platform_api->test_mouse_move(position); }
static void benchMouseWheel(cog_vec2 notches) { platform_api->test_mouse_wheel(notches); }
static cog_gfx_atlas benchAtlasCreate(cog_resource res, const cog_gfx_atlas_desc *desc) {
	return gfx_api->atlas_create(res, desc);
}
static cog_gfx_sprite benchAtlasInsert(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size) {
	return gfx_api->atlas_insert(res, atlas, pixels, size, NULL);
}
static void benchAtlasDestroy(cog_gfx_atlas atlas) { gfx_api->atlas_destroy(atlas); }
static cog_gfx_font benchFontGet(const char *id) { return gfx_api->font_get(id); }
static cog_gfx_text benchTextCreate(cog_resource res, cog_gfx_font font, const char *string,
                                    const cog_gfx_text_style *style) {
	return gfx_api->text_create(res, font, string, style);
}
static void benchTextDestroy(cog_gfx_text text) { gfx_api->text_destroy(text); }
static cog_resource_state benchTextGetState(cog_gfx_text text) { return gfx_api->text_get_state(text); }
static cog_world benchWorldCreate(void) { return ecs_api->world_create(); }
static void benchWorldDestroy(cog_world world) { ecs_api->world_destroy(world); }
static cog_command_buffer benchWorldGetCommandBuffer(cog_world world) { return ecs_api->world_get_command_buffer(world); }
static void benchCommandBufferCreateEntities(cog_command_buffer buffer, uint32_t count, const cog_component *components,
                                             const void *const *values, uint32_t component_count,
                                             cog_entity *entities) {
	ecs_api->command_buffer_create_entities(buffer, count, components, values, component_count, entities);
}
static void benchWorldSubmit(cog_world world, cog_command_buffer buffer) { ecs_api->world_submit(world, buffer); }
static uint32_t benchWorldDrainBuffers(cog_world world) { return ecs_api->world_drain_buffers(world); }
static cog_scene benchSceneCreate(cog_world world) { return scene_api->create(world); }
static void benchSceneDestroy(cog_scene scene) { scene_api->destroy(scene); }
static void benchSceneUpdate(cog_scene scene) { scene_api->update(scene); }
static cog_component benchNodeComponent(void) { return scene_api->node_component(); }
static cog_component benchTransformComponent(void) { return scene_api->transform_component(); }
static cog_component benchCameraComponent(void) { return scene_api->camera_component(); }
static cog_ui benchUiCreate(cog_scene scene) { return ui_api->create(scene); }
static void benchUiDestroy(cog_ui ui) { ui_api->destroy(ui); }
static void benchUiInput(cog_ui ui) { ui_api->input(ui); }
static void benchUiUpdate(cog_ui ui) { ui_api->update(ui); }
static const cog_ui_interaction *benchUiGetInteractions(cog_ui ui, uint32_t *count) {
	return ui_api->get_interactions(ui, count);
}
static cog_component benchUiElementComponent(void) { return ui_api->element_component(); }
extern int benchBody(void *payload);
extern void benchUpdate(void *payload);
typedef struct uploads {
    uint64_t entities, bytes;
} uploads;
void uploads_count(cog_scene scene);
uploads uploads_take(void);
typedef struct layout_times {
    double real, stood_in;
} layout_times;
layout_times layout_measure(cog_ui ui);
*/
import "C"

import (
	"fmt"
	"os"
	"runtime"
	"time"
	"unsafe"
)

// The view, the frames measured and the scrolling list's height, as bench.c has them.
const (
	width, height = 1280, 720
	rate          = 60
	frames        = 240
	notchFrames   = 8
	listHeight    = 600
)

type scenario struct {
	name    string
	rows    uint32
	scrolls bool // the list is a scroll area
	wheel   bool // the wheel turns over it as the frames are measured
}

var scenarios = []scenario{
	{"screen", 100, false, false},
	{"list", 1000, true, false},
	{"list, wheel", 1000, true, true},
}

var (
	calls        uint32 // into cog at this update so far
	world        C.cog_world
	scene        C.cog_scene
	ui           C.cog_ui
	font         C.cog_gfx_font
	atlas        C.cog_gfx_atlas // holding icon, the game's own, which it destroys
	icon         C.cog_gfx_sprite
	texts        []C.cog_gfx_text // the game's own, which it destroys
	elementCount uint32
	// C memory an element is recorded from: its node and element, and the components and their values.
	node       *C.cog_node
	element    *C.cog_ui_element
	components *[2]C.cog_component
	values     *[2]unsafe.Pointer
	created    *C.cog_entity
)

var measured struct {
	calls                                    uint64
	most                                     uint32
	uiSeconds, uiLeast                       float64
	layoutSeconds, layoutLeast, stoodInLeast float64
	probing                                  float64 // the seconds timing layout took, which the frames' time leaves out
}

//export benchUpdate
func benchUpdate(unsafe.Pointer) {
	calls = 0
	calls++
	C.benchUiInput(ui)
	var interactionCount C.uint32_t
	calls++
	C.benchUiGetInteractions(ui, &interactionCount)
	calls++
	C.benchWorldDrainBuffers(world)
	start := time.Now()
	calls++
	C.benchUiUpdate(ui)
	seconds := time.Since(start).Seconds()
	calls++
	C.benchSceneUpdate(scene)
	measured.uiSeconds += seconds
	measured.uiLeast = min(measured.uiLeast, seconds)
	measured.calls += uint64(calls)
	measured.most = max(measured.most, calls)
	// Layout alone, timed again over what ui_api->update gathered: no call of the game's.
	probe := time.Now()
	layout := C.layout_measure(ui)
	measured.probing += time.Since(probe).Seconds()
	measured.layoutSeconds += float64(layout.real)
	measured.layoutLeast = min(measured.layoutLeast, float64(layout.real))
	measured.stoodInLeast = min(measured.stoodInLeast, float64(layout.stood_in))
}

// words is Go's Words: a text of exactly characters runes, of short words.
func words(characters int) string {
	const source = "the quick brown fox jumps over the lazy dog and runs back to its den at dusk while crows watch from the old oak by the mill pond "
	out := make([]byte, 0, characters)
	for len(out) < characters {
		out = append(out, source...)
	}
	out = out[:characters]
	if characters > 0 && out[characters-1] == ' ' {
		out[characters-1] = '.'
	}
	return string(out)
}

func textOf(text string) C.cog_gfx_text {
	cString := C.CString(text)
	defer C.free(unsafe.Pointer(cString))
	style := C.cog_gfx_text_style{size: 20}
	made := C.benchTextCreate(C.benchNewResourceId(), font, cString, &style)
	texts = append(texts, made)
	return made
}

// add records an element under parent into buffer.
func add(buffer C.cog_command_buffer, parent C.cog_entity, value C.cog_ui_element) C.cog_entity {
	*node = C.cog_node{parent: parent}
	*element = value
	C.benchCommandBufferCreateEntities(buffer, 1, &components[0], &values[0], 2, created)
	elementCount++
	return *created
}

func cArray[T any](count int) *T {
	var zero T
	return (*T)(C.calloc(C.size_t(count), C.size_t(unsafe.Sizeof(zero))))
}

// screenStart builds Go's screen with rows rows, as its declare builds it, under an orthographic camera of a unit a
// pixel.
func screenStart(rows uint32, scrolls bool) {
	world = C.benchWorldCreate()
	scene = C.benchSceneCreate(world)
	ui = C.benchUiCreate(scene)
	texts, elementCount = texts[:0], 0
	node, element, created = cArray[C.cog_node](1), cArray[C.cog_ui_element](1), cArray[C.cog_entity](1)
	components, values = cArray[[2]C.cog_component](1), cArray[[2]unsafe.Pointer](1)
	components[0], components[1] = C.benchNodeComponent(), C.benchUiElementComponent()
	values[0], values[1] = unsafe.Pointer(node), unsafe.Pointer(element)
	buffer := C.benchWorldGetCommandBuffer(world)

	at := cArray[C.cog_transform](1)
	*at = C.cog_transform{rotation: C.cog_quat{0, 0, 0, 1}, scale: C.cog_vec3{1, 1, 1}}
	view := cArray[C.cog_camera](1)
	view.projection = C.COG_CAMERA_ORTHOGRAPHIC
	cameraComponents := cArray[[3]C.cog_component](1)
	cameraComponents[0], cameraComponents[1], cameraComponents[2] = C.benchNodeComponent(), C.benchTransformComponent(), C.benchCameraComponent()
	cameraValues := cArray[[3]unsafe.Pointer](1)
	cameraValues[0], cameraValues[1], cameraValues[2] = unsafe.Pointer(node), unsafe.Pointer(at), unsafe.Pointer(view)
	*node = C.cog_node{}
	C.benchCommandBufferCreateEntities(buffer, 1, &cameraComponents[0], &cameraValues[0], 3, created)
	camera := *created
	for _, pointer := range []unsafe.Pointer{unsafe.Pointer(at), unsafe.Pointer(view), unsafe.Pointer(cameraComponents), unsafe.Pointer(cameraValues)} {
		C.free(pointer)
	}

	root := add(buffer, camera, C.cog_ui_element{
		flags: C.COG_UI_AUTO_SIZE | C.COG_UI_LEFT | C.COG_UI_TOP, layout: C.COG_UI_VERTICAL, align_x: C.COG_UI_STRETCH,
		max_width: 300, padding: C.cog_insets{8, 8, 8, 8}, edges: C.cog_insets{10, 10, 0, 0}})
	header := add(buffer, root, C.cog_ui_element{flags: C.COG_UI_AUTO_SIZE, layout: C.COG_UI_HORIZONTAL})
	add(buffer, header, C.cog_ui_element{text: textOf("Inventory"), flags: C.COG_UI_AUTO_SIZE})
	add(buffer, header, C.cog_ui_element{stretch_x: 1, stretch_y: 1})
	add(buffer, header, C.cog_ui_element{color: C.cog_color{90, 110, 160, 255}, width: 24, height: 24})
	listElement := C.cog_ui_element{flags: C.COG_UI_AUTO_SIZE, layout: C.COG_UI_VERTICAL, align_x: C.COG_UI_STRETCH, gap_y: 2}
	if scrolls {
		listElement.flags |= C.COG_UI_SCROLL_Y
		listElement.max_height = listHeight
	}
	list := add(buffer, root, listElement)

	count, tip := textOf("x 12"), textOf(words(120))
	for i := range rows {
		row := add(buffer, list, C.cog_ui_element{
			flags: C.COG_UI_AUTO_SIZE, layout: C.COG_UI_HORIZONTAL, align_y: C.COG_UI_CENTER, gap_x: 8,
			padding: C.cog_insets{4, 4, 4, 4}})
		add(buffer, row, C.cog_ui_element{sprite: icon, flags: C.COG_UI_AUTO_SIZE | C.COG_UI_KEEP_WIDTH})
		add(buffer, row, C.cog_ui_element{text: textOf(words(10 + int(i)%40)), flags: C.COG_UI_AUTO_SIZE | C.COG_UI_WRAP})
		add(buffer, row, C.cog_ui_element{text: count, flags: C.COG_UI_AUTO_SIZE})
		if i == 3 {
			tooltip := add(buffer, row, C.cog_ui_element{
				flags: C.COG_UI_AUTO_SIZE | C.COG_UI_FLOATING | C.COG_UI_TOP, layout: C.COG_UI_VERTICAL,
				padding: C.cog_insets{6, 6, 6, 6}, max_width: 220, edges_share: C.cog_insets{0, 1, 0, 0}})
			add(buffer, tooltip, C.cog_ui_element{text: tip, flags: C.COG_UI_AUTO_SIZE | C.COG_UI_WRAP})
		}
	}
	C.benchWorldSubmit(world, buffer)
	C.benchWorldDrainBuffers(world)
}

func screenEnd() {
	C.benchUiDestroy(ui)
	C.benchSceneDestroy(scene)
	C.benchWorldDestroy(world)
	for _, text := range texts {
		C.benchTextDestroy(text)
	}
	for _, pointer := range []unsafe.Pointer{unsafe.Pointer(node), unsafe.Pointer(element), unsafe.Pointer(created),
		unsafe.Pointer(components), unsafe.Pointer(values)} {
		C.free(pointer)
	}
}

func textsReady() bool {
	for _, text := range texts {
		if C.benchTextGetState(text) != C.COG_RESOURCE_READY {
			return false
		}
	}
	return true
}

//export benchBody
func benchBody(unsafe.Pointer) C.int {
	// A 32 by 32 white square, Go's icon.
	pixels := C.malloc(32 * 32 * 4)
	C.memset(pixels, 255, 32*32*4)
	atlas = C.benchAtlasCreate(C.benchNewResourceId(), &C.cog_gfx_atlas_desc{
		format: C.COG_GFX_FORMAT_RGBA8_SRGB, filter: C.COG_GFX_FILTER_NEAREST})
	icon = C.benchAtlasInsert(C.benchNewResourceId(), atlas, C.cog_bytes{ptr: pixels, size: 32 * 32 * 4}, C.cog_size{w: 32, h: 32})
	C.free(pixels)
	fontID := C.CString("cog:fonts/default")
	font = C.benchFontGet(fontID)
	C.free(unsafe.Pointer(fontID))

	fmt.Printf("%-6s %-12s %8s %14s %6s %12s %10s %10s %10s %14s %15s %6s %10s %10s\n", "side", "scenario", "elements",
		"calls a frame", "most", "ui update us", "least us", "layout us", "least us", "stood in least",
		"uploaded a frame", "most", "KiB", "frame ms")
	for _, current := range scenarios {
		screenStart(current.rows, current.scrolls)
		C.benchOnUpdate(C.cog_update_fn(C.benchUpdate))
		C.uploads_count(scene)
		// Until every text is laid out, then a second for layout and the mirror to settle.
		for !textsReady() {
			C.benchStep()
		}
		for range rate {
			C.benchStep()
		}
		if current.wheel {
			C.benchMouseMove(C.cog_vec2{100, 300})
		}
		measured.calls, measured.most, measured.uiSeconds, measured.uiLeast = 0, 0, 0, 1e9
		measured.layoutSeconds, measured.probing, measured.layoutLeast, measured.stoodInLeast = 0, 0, 1e9, 1e9
		var uploaded C.uploads
		var uploadedMost C.uint64_t
		C.uploads_take()
		start := time.Now()
		for frame := range frames {
			if current.wheel && frame%notchFrames == 0 {
				C.benchMouseWheel(C.cog_vec2{0, -1})
			}
			C.benchStep()
			taken := C.uploads_take()
			uploaded.entities += taken.entities
			uploaded.bytes += taken.bytes
			uploadedMost = max(uploadedMost, taken.entities)
		}
		elapsed := time.Since(start).Seconds() - measured.probing
		C.uploads_count(C.cog_scene{})
		C.benchOnUpdate(nil)
		screenEnd()
		fmt.Printf("%-6s %-12s %8d %14.1f %6d %12.1f %10.1f %10.1f %10.1f %14.1f %15.1f %6d %10.1f %10.3f\n", "Go",
			current.name, elementCount, float64(measured.calls)/frames, measured.most, 1e6*measured.uiSeconds/frames,
			1e6*measured.uiLeast, 1e6*measured.layoutSeconds/frames, 1e6*measured.layoutLeast, 1e6*measured.stoodInLeast,
			float64(uploaded.entities)/frames, uploadedMost, float64(uploaded.bytes)/1024/frames, 1e3*elapsed/frames)
	}
	C.benchAtlasDestroy(atlas)
	return 0
}

func main() {
	// cog runs its frames on the thread that started it, main's.
	runtime.LockOSThread()
	C.benchCompose()
	C.benchSetUpdateRate(rate)
	desc := C.cog_test_desc{offscreen: true, no_audio: true, size: C.cog_size{w: width, h: height}}
	os.Exit(int(C.cog_test_run(&desc, C.cog_test_fn(C.benchBody), nil)))
}
