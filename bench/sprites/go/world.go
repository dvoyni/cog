//go:build !nodes

// The proof on the world from Go, as world.c: one query walk reading each chunk's columns through its offsets, with no
// call back into cog, a wave through one command buffer, one drain and one scene_api->update. What cog reads, the wave's
// values and the component lists, is in C's memory, as cgo requires.
package main

/*
#include <cog.h>
#include <stdlib.h>
// ecs and scene are apis, got as the first scenario starts, after main.go's composition, whose functions cgo cannot
// call through their pointers, so each goes through a trampoline.
static const cog_ecs_api *ecs_api;
static const cog_scene_api *scene_api;
static void worldGetEcs(void) {
	ecs_api = cog_ecs_api_get();
	scene_api = cog_scene_api_get();
}
static cog_world worldCreate(void) { return ecs_api->world_create(); }
static void worldDestroy(cog_world world) { ecs_api->world_destroy(world); }
static cog_component componentRegister(const char *name, uint32_t size) {
	return ecs_api->component_register(name, size);
}
static cog_query queryCreate(cog_world world, const cog_term *terms, uint32_t count) {
	return ecs_api->query_create(world, terms, count);
}
static cog_chunk *queryChunks(cog_query query, uint32_t *count) { return ecs_api->query_chunks(query, count); }
static cog_command_buffer worldGetCommandBuffer(cog_world world) { return ecs_api->world_get_command_buffer(world); }
static void commandBufferCreateEntities(cog_command_buffer buffer, uint32_t count, const cog_component *components,
                                        const void *const *values, uint32_t component_count, cog_entity *entities) {
	ecs_api->command_buffer_create_entities(buffer, count, components, values, component_count, entities);
}
static void commandBufferDestroyEntities(cog_command_buffer buffer, const cog_entity *entities, uint32_t count) {
	ecs_api->command_buffer_destroy_entities(buffer, entities, count);
}
static void worldSubmit(cog_world world, cog_command_buffer buffer) { ecs_api->world_submit(world, buffer); }
static uint32_t worldDrainBuffers(cog_world world) { return ecs_api->world_drain_buffers(world); }
static cog_scene sceneCreate(cog_world world) { return scene_api->create(world); }
static void sceneDestroy(cog_scene scene) { scene_api->destroy(scene); }
static void sceneUpdate(cog_scene scene) { scene_api->update(scene); }
static cog_component transformComponent(void) { return scene_api->transform_component(); }
static cog_component spriteComponent(void) { return scene_api->sprite_component(); }
static cog_component cameraComponent(void) { return scene_api->camera_component(); }
*/
import "C"

import "unsafe"

const sideName = "Go, world"

var (
	world      C.cog_world
	scene      C.cog_scene
	walkers    C.cog_query
	velocityID C.cog_component
	waveSize   uint32
	updates    uint32
	// C arrays: WAVES waves of entities; one wave's transforms, sprites and velocities; the components and their values.
	entities   []C.cog_entity
	transforms []C.cog_transform
	sprites    []C.cog_sprite
	velocities []C.cog_vec2
	components []C.cog_component
	values     []unsafe.Pointer
)

func cArray[T any](count uint32) []T {
	var zero T
	return unsafe.Slice((*T)(C.calloc(C.size_t(count), C.size_t(unsafe.Sizeof(zero)))), count)
}

func scenarioStart(size uint32) {
	waveSize, updates = size, 0
	entities = cArray[C.cog_entity](waves * size)
	transforms, sprites, velocities = cArray[C.cog_transform](size), cArray[C.cog_sprite](size), cArray[C.cog_vec2](size)
	C.worldGetEcs()
	world = C.worldCreate()
	scene = C.sceneCreate(world)
	if velocityID == 0 {
		name := C.CString("velocity")
		velocityID = C.componentRegister(name, C.uint32_t(unsafe.Sizeof(C.cog_vec2{})))
		C.free(unsafe.Pointer(name))
	}
	terms := cArray[C.cog_term](2)
	terms[0].component, terms[1].component = C.transformComponent(), velocityID
	walkers = C.queryCreate(world, &terms[0], 2)
	C.free(unsafe.Pointer(&terms[0]))
	components = cArray[C.cog_component](3)
	components[0], components[1], components[2] = C.transformComponent(), C.spriteComponent(), velocityID
	values = cArray[unsafe.Pointer](3)
	values[0], values[1], values[2] = unsafe.Pointer(&transforms[0]), unsafe.Pointer(&sprites[0]), unsafe.Pointer(&velocities[0])

	buffer := C.worldGetCommandBuffer(world)
	view := cArray[C.cog_camera](1)
	view[0].projection, view[0].height = C.COG_CAMERA_ORTHOGRAPHIC, viewHeight
	viewValue := cArray[unsafe.Pointer](1)
	viewValue[0] = unsafe.Pointer(&view[0])
	camera := C.cameraComponent()
	C.commandBufferCreateEntities(buffer, 1, &camera, &viewValue[0], 1, nil)
	C.worldSubmit(world, buffer)
	C.worldDrainBuffers(world)
	C.free(unsafe.Pointer(&view[0]))
	C.free(unsafe.Pointer(&viewValue[0]))
}

func scenarioEnd() {
	C.sceneDestroy(scene)
	C.worldDestroy(world)
	for _, p := range []unsafe.Pointer{unsafe.Pointer(&entities[0]), unsafe.Pointer(&transforms[0]),
		unsafe.Pointer(&sprites[0]), unsafe.Pointer(&velocities[0]), unsafe.Pointer(&components[0]),
		unsafe.Pointer(&values[0])} {
		C.free(p)
	}
}

func recordWave(buffer C.cog_command_buffer) {
	x, y := randomBetween(-side, side), randomBetween(-top, top)
	for i := range waveSize {
		speed, cos, sin := burst()
		velocities[i] = C.cog_vec2{C.float(speed * cos), C.float(speed * sin)}
		transforms[i] = C.cog_transform{position: C.cog_vec3{C.float(x), C.float(y), 0},
			rotation: C.cog_quat{0, 0, 0, 1}, scale: C.cog_vec3{1, 1, 1}}
		sprites[i] = C.cog_sprite{sprite: spark, color: C.cog_color{C.uint8_t(i * 37), C.uint8_t(i * 91), 200, 255}}
	}
	wave := updates / waveUpdates
	slot := &entities[(wave%waves)*waveSize]
	if wave >= waves {
		calls++
		C.commandBufferDestroyEntities(buffer, slot, C.uint32_t(waveSize))
	}
	calls++
	C.commandBufferCreateEntities(buffer, C.uint32_t(waveSize), &components[0], &values[0], 3, slot)
}

func scenarioUpdate() {
	const step = 1.0 / rate
	var count C.uint32_t
	calls++
	chunks := unsafe.Slice(C.queryChunks(walkers, &count), count)
	for i := range chunks {
		chunk := &chunks[i]
		offsets := unsafe.Slice(chunk.offsets, 3) // the ids' column, then each term's
		at := unsafe.Slice((*C.cog_transform)(unsafe.Add(chunk.base, offsets[1])), chunk.count)
		velocities := unsafe.Slice((*C.cog_vec2)(unsafe.Add(chunk.base, offsets[2])), chunk.count)
		for row := range at {
			position, velocity := &at[row].position, &velocities[row]
			position.x += velocity.x * step
			position.y += velocity.y * step
			if (position.x < -side && velocity.x < 0) || (position.x > side && velocity.x > 0) {
				velocity.x = -velocity.x
				at[row].scale.x = 1
				if velocity.x < 0 {
					at[row].scale.x = -1
				}
			}
			if (position.y < -top && velocity.y < 0) || (position.y > top && velocity.y > 0) {
				velocity.y = -velocity.y
			}
		}
	}
	if updates%waveUpdates == 0 {
		calls += 2
		buffer := C.worldGetCommandBuffer(world)
		recordWave(buffer)
		C.worldSubmit(world, buffer)
	}
	calls += 2
	C.worldDrainBuffers(world)
	C.sceneUpdate(scene)
	updates++
}
