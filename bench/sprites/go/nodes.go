//go:build nodes

// The proof on v0.1.0's node API from Go, as nodes.c: a call a sprite each update to set its position, and a call or
// more for each one a wave creates or destroys.
package main

/*
#include <cog.h>
*/
import "C"

const sideName = "Go, v0.1.0"

type walker struct {
	node     C.cog_node
	at       C.cog_vec3
	velocity C.cog_vec2
}

var (
	scene    C.cog_scene
	waveSize uint32
	updates  uint32
	walkers  []walker // WAVES waves of waveSize, the newest replacing the oldest
)

func scenarioStart(size uint32) {
	waveSize, updates = size, 0
	sprites = make([]walker, waves*size)
	scene = C.cog_scene_create()
	camera := C.cog_node_create(scene, C.cog_node{})
	C.cog_node_set_camera(camera, &C.cog_camera{projection: C.COG_CAMERA_ORTHOGRAPHIC, height: viewHeight})
}

func scenarioEnd() { C.cog_scene_destroy(scene) }

func spawnWave() {
	x, y := randomBetween(-side, side), randomBetween(-top, top)
	wave := updates / waveUpdates
	for i, old := range walkers[(wave%waves)*waveSize:][:waveSize] {
		if wave >= waves {
			calls++
			C.cog_node_destroy(old.node)
		}
		speed, cos, sin := burst()
		calls += 3
		node := C.cog_node_create(scene, C.cog_node{})
		C.cog_node_set_sprite(node, spark, C.cog_vec2{})
		C.cog_node_set_sprite_color(node, C.cog_color{C.uint8_t(i * 37), C.uint8_t(i * 91), 200, 255})
		walkers[(wave%waves)*waveSize+uint32(i)] = walker{node, C.cog_vec3{C.float(x), C.float(y), 0},
			C.cog_vec2{C.float(speed * cos), C.float(speed * sin)}}
	}
}

func scenarioUpdate() {
	const step = 1.0 / rate
	if updates%waveUpdates == 0 {
		spawnWave()
	}
	alive := min(updates/waveUpdates+1, waves) * waveSize
	for i := range walkers[:alive] {
		one := &walkers[i]
		position, velocity := &one.at, &one.velocity
		position.x += velocity.x * step
		position.y += velocity.y * step
		if (position.x < -side && velocity.x < 0) || (position.x > side && velocity.x > 0) {
			velocity.x = -velocity.x
			scale := C.cog_vec3{1, 1, 1}
			if velocity.x < 0 {
				scale.x = -1
			}
			calls++
			C.cog_node_set_scale(one.node, scale)
		}
		if (position.y < -top && velocity.y < 0) || (position.y > top && velocity.y > 0) {
			velocity.y = -velocity.y
		}
		calls++
		C.cog_node_set_position(one.node, *position)
	}
	updates++
}
