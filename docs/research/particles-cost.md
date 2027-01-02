# What particles cost as entities

Research for [particles: what births, deaths and a life function cost when each particle is an entity](https://github.com/dvoyni/cog/issues/2559), part of [the map of particles](https://github.com/dvoyni/cog/issues/2125), measured in January 2027. It decides nothing. What it puts forward is a proposal, since the owner decides.

How to read it:

- A time is in milliseconds a frame, written **least / median**: the least of the least of three runs, and the median of their medians. One number alone is the least.
- **Native** is ReleaseFast on Linux, with 31 workers beside the main thread. **Web** is ReleaseSmall in Chromium, always on one thread. The machine is under [How it was measured](#how-it-was-measured).
- **Update** is all the processor does for the particles before they are drawn: ages, the life function, recording births and deaths, the drain, and scene's update. **Frame** is `cog.frame`, the whole frame on the processor with drawing in it. A frame has 16.7 ms at 60 frames a second.
- **Churn** makes an entity for each birth and destroys it at its death. **Reuse** gives a dead particle's entity to the next one born. Lives of 1 second mean a sixtieth of all particles are born each frame, 167 of 10 000, and lives of 3 seconds 56.
- A particle's prefab is one entity with a sprite or a small mesh. Unless said, 10 emitters share the particles, which stand in the world's space, outside the tree. All of them move and fade each frame.
- **Inferred** marks what I concluded and did not time.

## Against the map's Notes

- **"The web holds 64 000" is true only of particles that are reused.** With births and deaths going on, a frame of 50 000 sprites takes 26.4 / 31.0 ms on the web at lives of 1 second, and 16.9 / 19.1 at 3 seconds, so the web does not hold 50 000 at 60 frames a second. Reused, the same 50 000 take 9.5 / 11.2. 10 000 with births and deaths take 2.3 / 2.8 to 3.3 / 3.9. On the desktop 50 000 are well inside the frame either way.
- **Most of that is not births and deaths themselves, but many small writes to the GPU** that they bring about in scene's mirror. Joining some of them took back half the difference; that the rest is theirs too is inferred. It is a slowness in cog that other games' spawned entities meet too ([Writes to the GPU](#writes-to-the-gpu)).
- **"A call for each particle is slow from Go" holds**, about six times a call a chunk. From C it costs nothing.
- **"The life function is called with many particles" holds, but not with many of one emitter.** Particles of several emitters mix in the chunks until nearly every neighbour has another emitter.
- **"Its particles are its children" costs 1.6 to 4 times the update** of the world's space.

## Short answers

1. **Are births and deaths as entities fast enough for thousands alive? Yes.** 10 000 sprites living 1 second take 0.39 / 0.58 ms of update natively and 0.71 / 0.76 on the web, and whole frames of 1.3 / 1.7 and 3.3 / 3.9. 1000 take under 0.1 of update on both. 50 000 are fine natively, 4.8 / 6.3 a frame, and too many on the web. A birth with its death adds about 0.6 µs to the update natively and 1.2 on the web.
2. **Is reuse worth its mechanism? I propose no.** On the desktop it saves at most 0.6 ms of update and 1.6 of a frame, at 50 000. On the web, with lives of 1 second, it saves more than half the frame from 10 000 up: 1.9 ms at 10 000, 17 at 50 000. The same is better sought first in the mirror's writes, which helps every game. A quick try took back 40 to 50 % of it. Reuse would also need dead entities parked and hidden when the number alive varies, and every component a game added to a particle put back.
3. **What shape should the life function's call have? One call for each chunk**, or one call given all the chunks, which is as fast and crosses a binding's border once. A chunk holds about 40 sprites. Not a call for each emitter: gathering an emitter's particles costs 2 to 4 times as much. What the function needs of the emitter is best held on the particle, which costs nothing to a quarter more. Looking it up costs from 15 % more to twice as much in C, and 2 to 5 times in Go. Jobs pay for a heavy function, and from Go for 50 000. A light one in C gains nothing sure by them.
4. **What do children cost against the world's space?** 2.5 times the update at 10 000 and over 3 at 50 000 natively, 2.2 to 2.6 on the web: 0.98 / 1.12 ms against 0.40 / 0.56 for 10 000 natively, 1.5 / 1.6 against 0.7 / 0.8 on the web. A moving emitter costs about what a still one does. So I propose the world's space as the default, and children where an effect must move with its emitter.
5. **What does prewarm cost?** 1000 particles over 3 seconds in steps of 1/30 second: 0.16 ms natively, 0.52 on the web, 0.3 % off where steps of 1/60 put them. 10 000 take 1.7 and 5.0. Running ahead through the world, a drain a step, costs only 10 to 30 % more than in arrays beside it, so no second way is needed.
6. **How much memory does a particle take?** A sprite 388 bytes of components, about 620 in all on the processor and 270 on the GPU. A child takes 75 more. A mesh takes 480 and 270.
7. **Drawing, which the ticket asked last, is where mixing costs.** Smoke and sparks mixed in depth, half alpha and half additive, take a draw for nearly every second particle: 4845 for 10 000, 2.4 to 5 times the frame natively and 1.2 to 1.4 on the web. **One premultiplied material, with a number on each particle from 0, smoke, to 1, glow, gives the same picture in one draw** at alpha's price. I propose `particlefx` has that one material, and one atlas for all its pictures.

## The update

### Births and deaths that go on, against reuse

| Alive, life | Native, churn | Native, reuse | Web, churn | Web, reuse |
|---|---|---|---|---|
| 1000 sprites, 1 s | 0.048 / 0.052 | 0.042 / 0.042 | 0.065 / 0.085 | 0.050 / 0.055 |
| 1000 sprites, 3 s | 0.044 / 0.047 | 0.042 / 0.043 | 0.060 / 0.070 | 0.050 / 0.060 |
| 10 000 sprites, 1 s | 0.388 / 0.578 | 0.256 / 0.494 | 0.705 / 0.755 | 0.535 / 0.550 |
| 10 000 sprites, 3 s | 0.383 / 0.510 | 0.326 / 0.485 | 0.600 / 0.635 | 0.530 / 0.550 |
| 50 000 sprites, 1 s | 1.637 / 1.886 | 1.132 / 1.311 | 3.680 / 3.910 | 2.675 / 2.805 |
| 50 000 sprites, 3 s | 1.296 / 1.473 | 1.088 / 1.278 | 3.050 / 3.215 | 2.650 / 2.770 |
| 1000 meshes, 1 s | 0.034 / 0.040 | 0.027 / 0.028 | 0.055 / 0.075 | 0.035 / 0.040 |
| 10 000 meshes, 1 s | 0.228 / 0.399 | 0.147 / 0.266 | 0.575 / 0.635 | 0.385 / 0.400 |
| 10 000 meshes, 3 s | 0.180 / 0.296 | 0.138 / 0.260 | 0.455 / 0.495 | 0.375 / 0.390 |
| 50 000 meshes, 1 s | 1.074 / 1.287 | 0.626 / 0.853 | 2.860 / 3.080 | 1.865 / 1.970 |
| 50 000 meshes, 3 s | 0.771 / 1.012 | 0.328 / 0.810 | 2.235 / 2.405 | 1.840 / 1.935 |

The 0.328 is one run that stood apart; the other two gave 0.535 and 0.616. Particles that never die cost what reused ones do.

Where the time of 50 000 sprites at 1 second goes:

| | Life function and ages | Record | Drain | Scene's update | Scene's, reused |
|---|---|---|---|---|---|
| Native | 0.364 / 0.548 | 0.028 / 0.031 | 0.141 / 0.167 | 0.913 / 1.138 | 0.588 / 0.721 |
| Web | 0.515 / 0.550 | 0.030 / 0.045 | 0.115 / 0.145 | 2.975 / 3.170 | 2.155 / 2.270 |

- **Recording and draining are cheap.** Scene's update is most of it, with births or without.
- **How many emitters make the births hardly matters.** 10 000 sprites from 1, 100 and 1000 emitters, a command for each, take 0.381 / 0.557, 0.409 / 0.585 and 0.422 / 0.586 natively, and 0.690 / 0.780, 0.730 / 0.775 and 0.750 / 0.805 on the web.
- **When the spawn function runs hardly matters.** Filling arrays that the create command takes costs 1.637 / 1.886 for 50 000. Making the entities from the prefab and calling the function on them after the drain costs 1.626 / 1.779, and on the web 3.680 / 3.910 and 3.705 / 3.900. So the function may be handed entities that are already there, with every component the prefab gave them.
- **Fading is 15 % of it natively and 5 % on the web.** With no change of colour the same 50 000 take 1.390 / 1.609 and 3.485 / 3.810.

### A burst

All in one frame. "New" is the first burst of a world, which asks the system for its memory. "Again" is the same after the first one died, with that memory there, and the other columns are of it too. Scene's next update is the one after, with the particles moved. Their death is recorded and drained.

| | Record | Drain | Scene's first update, new | Again | Scene's next update | Their death |
|---|---|---|---|---|---|---|
| 1000 sprites, native | 0.020 / 0.021 | 0.006 / 0.006 | 0.222 / 0.262 | 0.083 / 0.085 | 0.038 / 0.039 | 0.030 / 0.030 |
| 1000 sprites, web | 0.030 / 0.035 | 0.005 / 0.010 | 0.160 / 0.175 | 0.110 / 0.125 | 0.040 / 0.045 | 0.045 / 0.055 |
| 10 000 sprites, native | 0.202 / 0.210 | 0.059 / 0.063 | 2.669 / 2.873 | 0.801 / 1.019 | 0.253 / 0.338 | 0.360 / 0.574 |
| 10 000 sprites, web | 0.290 / 0.310 | 0.065 / 0.075 | 1.750 / 1.805 | 1.090 / 1.145 | 0.415 / 0.440 | 0.510 / 0.535 |
| 1000 meshes, native | 0.018 / 0.019 | 0.005 / 0.006 | 0.102 / 0.109 | 0.038 / 0.040 | 0.024 / 0.025 | 0.017 / 0.018 |
| 1000 meshes, web | 0.025 / 0.030 | 0.005 / 0.010 | 0.065 / 0.075 | 0.050 / 0.060 | 0.025 / 0.030 | 0.030 / 0.035 |
| 10 000 meshes, native | 0.184 / 0.188 | 0.054 / 0.056 | 0.844 / 1.085 | 0.273 / 0.531 | 0.127 / 0.271 | 0.194 / 0.284 |
| 10 000 meshes, web | 0.280 / 0.295 | 0.065 / 0.070 | 0.575 / 0.610 | 0.520 / 0.550 | 0.300 / 0.315 | 0.315 / 0.330 |
| 1000 children, native | 0.020 / 0.022 | 0.006 / 0.007 | 0.139 / 0.144 | 0.132 / 0.136 | 0.071 / 0.073 | 0.037 / 0.038 |
| 1000 children, web | 0.030 / 0.035 | 0.005 / 0.010 | 0.265 / 0.295 | 0.215 / 0.235 | 0.110 / 0.120 | 0.060 / 0.065 |
| 10 000 children, native | 0.206 / 0.218 | 0.068 / 0.074 | 1.524 / 3.444 | 1.456 / 1.574 | 0.726 / 0.865 | 0.401 / 0.554 |
| 10 000 children, web | 0.300 / 0.315 | 0.080 / 0.090 | 2.810 / 2.940 | 2.035 / 2.130 | 1.105 / 1.165 | 0.615 / 0.650 |

So a burst of 10 000 sprites is about 3 ms natively and 2.1 on the web the first time, 1.1 and 1.5 after. No burst of this size drops a frame by its update. What its first drawing costs was not measured.

## The life function

It pulls down, slows, moves, scales, and fades four channels of colour: a few dozen operations a particle. Least times, with each way given 10 000 particles, then 50 000.

| | C, native | Go, native | C, web |
|---|---|---|---|
| **A call a chunk** | 0.026, 0.134 | 0.061, 0.310 | 0.080, 0.425 |
| One call, all chunks in a list | 0.026, 0.131 | 0.054, 0.274 | 0.080, 0.410 |
| A call a chunk, numbers on each particle | 0.030, 0.153 | 0.064, 0.329 | 0.080, 0.430 |
| A call a chunk, each row's emitter looked up | 0.038, 0.169 | 0.170, 0.635 | 0.100, 0.490 |
| A call for each run of one emitter's rows | 0.044, 0.184 | 0.206, 0.726 | 0.140, 0.640 |
| A call an emitter, gathered and put back | 0.091, 0.472 | 0.124, 0.637 | 0.305, 1.560 |
| A call a particle | 0.025, 0.130 | 0.327, 1.646 | 0.105, 0.560 |

The same with many emitters of 10 particles each, 1000 of them for 10 000 and 5000 for 50 000:

| | C, native | Go, native | C, web |
|---|---|---|---|
| **A call a chunk** | 0.026, 0.134 | 0.061, 0.309 | 0.080, 0.425 |
| One call, all chunks in a list | 0.025, 0.130 | 0.054, 0.276 | 0.080, 0.415 |
| A call a chunk, numbers on each particle | 0.033, 0.156 | 0.067, 0.329 | 0.080, 0.440 |
| A call a chunk, each row's emitter looked up | 0.052, 0.280 | 0.304, 1.570 | 0.125, 0.665 |
| A call for each run of one emitter's rows | 0.069, 0.372 | 0.376, 1.928 | 0.195, 1.010 |
| A call an emitter, gathered and put back | 0.108, 0.594 | 0.167, 0.885 | 0.340, 1.775 |
| A call a particle | 0.025, 0.132 | 0.327, 1.648 | 0.110, 0.565 |

- **Rows of one emitter do not stay together.** A dead row is filled by the table's last one, so with 10 emitters a run is 2.2 rows long, and with 1000 it is 1.0. A call for each run is then a call a particle.
- **A call from cog into Go costs about 30 ns.** 10 000 a frame are 0.3 ms.
- **Which function runs on a chunk** has to be known too, where two emitters with different functions share a prefab. A component of each function's own on its particles would answer it, and give them chunks of their own (inferred). The same component can hold the function's numbers, the third row.

**Jobs.** Natively, least / median, a chunk for each call, 16 chunks a job, on all the workers:

| | One thread | Jobs |
|---|---|---|
| C, 10 000 | 0.026 | 0.022 / 0.055 |
| C, 50 000 | 0.134 | 0.095 / 0.139 |
| Go, 10 000 | 0.061 / 0.062 | 0.028 / 0.065 |
| Go, 50 000 | 0.310 / 0.319 | 0.084 / 0.143 |
| C, a function 17 times as heavy, 10 000, 4 chunks a job | 0.449 | 0.044 / 0.075 |
| The same, 50 000 | 2.27 | 0.147 / 0.184 |

A job for each chunk is slower than one thread: 0.098 / 0.132 against 0.026. At 1000 particles the function takes 0.003 ms, and jobs up to ten times that. A Go function runs on cog's workers without trouble. On the web there is one thread and nothing to split. By the medians a light function gains nothing from jobs but in Go at 50 000, so jobs could be a setting of the function, off by default.

## Children against the world's space

Sprites, 10 emitters, lives of 1 second.

| | World's space | Children, emitter still | Children, emitter moving |
|---|---|---|---|
| 1000, native | 0.049 / 0.055 | 0.086 / 0.092 | 0.076 / 0.083 |
| 10 000, native | 0.396 / 0.558 | 0.976 / 1.123 | 0.964 / 1.287 |
| 50 000, native | 1.583 / 1.748 | 5.154 / 5.391 | 6.052 / 6.791 |
| 1000, web | 0.070 / 0.090 | 0.150 / 0.175 | 0.150 / 0.175 |
| 10 000, web | 0.710 / 0.760 | 1.530 / 1.625 | 1.625 / 1.760 |
| 50 000, web | 3.610 / 3.870 | 8.080 / 8.620 | 9.280 / 10.040 |
| 50 000, none born, native | 1.095 / 1.259 | 3.677 / 4.804 | 3.630 / 4.019 |
| 50 000, none born, web | 2.630 / 2.785 | 6.345 / 6.670 | 5.595 / 5.895 |

The difference is all in scene's update. What is outside the tree it goes through a chunk at a time, split over jobs (`src/scene/builtin/transform.c`, `derive_outside_tree`). Nodes it takes one by one, on one thread, each after its parent. So children gain nothing from a desktop's cores.

**An emitter goes** while it has children. Record, drain and scene's next update, for one of 10 emitters of 1000 and for one of 2 of 10 000. The first row is the cost of the frame with nobody gone.

| | 1000 of 10 000, native | 1000, web | 10 000 of 20 000, native | 10 000, web |
|---|---|---|---|---|
| Nobody goes | 0, 0.002, 0.714 | 0, 0, 1.120 | 0, 0.004, 1.499 | 0, 0, 2.220 |
| Children die with it, by the subtree | 0.012, 0.054, 0.691 | 0.015, 0.080, 1.045 | 0.096, 0.846, 1.064 | 0.165, 0.890, 1.905 |
| Children die with it, by a list | 0.008, 0.057, 0.696 | 0.010, 0.085, 1.060 | 0.023, 0.912, 1.065 | 0.045, 0.895, 1.905 |
| They live on as roots of the tree | 0.011, 0.002, 0.756 | 0.020, 0, 1.110 | 0.053, 0.004, 1.748 | 0.110, 0, 2.710 |
| They live on, out of the tree | 0.011, 0.119, 0.760 | 0.020, 0.155, 1.125 | 0.056, 1.555, 1.381 | 0.110, 1.565, 2.610 |

In the world's space those who live on cost nothing at all, and those who die cost what children do. The dearest, 10 000 taken out of the tree, is one frame of about 1.6 ms more. Living on as roots is far cheaper to do, and leaves them at a child's price until they die.

## Prewarm

3 seconds ahead of 1000 sprites of one emitter, least, or least / median. Error is how far a particle stands from where steps of 1/60 second put it, as a share of its way.

| Step, in seconds | Through the world, native | Web | In arrays, then made at once, native | Web | Error |
|---|---|---|---|---|---|
| 1/60 | 0.295 / 0.376 | 1.035 / 1.095 | 0.235 | 0.825 | 0 |
| **1/30** | 0.162 | 0.520 | 0.128 | 0.430 | 0.3 % |
| 1/15 | 0.097 | 0.280 | | | 0.9 % |
| 1/10 | 0.074 | 0.200 | 0.057 | 0.170 | 1.5 % |
| 1/5 | 0.051 | 0.115 | | | 3.4 % |
| 1/2 | 0.036 | 0.070 | | | 9.1 % |

10 000 in 10 emitters, through the world: 2.93 native and 9.59 on the web by 1/60, **1.65 and 5.02 by 1/30**, 0.99 and 2.74 by 1/15, 0.77 and 1.97 by 1/10. Scene's first update comes after, once, as for a burst: 0.1 to 0.3 for 1000, and for 10 000 about 2.8 natively and 1.6 on the web.

"Through the world" drains births and deaths at each step, and scene updates once at the end. It runs the same two functions in the same way, so it is what I propose, by steps of 1/30 second as a setting's default.

## Memory

Bytes a particle.

| | Its share of a chunk | On the processor in all | After one big burst | On the GPU |
|---|---|---|---|---|
| Sprite | 400, 41 a chunk | 618 | 1267 | 270 |
| Sprite, a child | 443, 37 a chunk | 692 | 1339 | 270 |
| Mesh | 273, 60 a chunk | 478 | not measured | 270 |

- **A sprite's 388 bytes:** transform 40, sprite 24, mesh 8, material 8, and what scene derives, world transform 68, bounds 24, sprite data 64, its row for the GPU 80, its atlas 32, then the particle's own 20, a velocity of 12, and its id. A child's `cog_node` adds 40.
- **"In all" adds** the world's index of entities, the command buffers and what scene keeps of each. The web gives the same within 4 bytes.
- **A burst takes twice as much** since its entities pass through other tables on their way, when scene adds what it derives, and those chunks are kept for the next ones.
- 50 000 sprites are about 31 MB and 14 MB on the GPU.

## Drawing

A 1920 × 1080 picture, sprites of 16 units, 10 emitters whose particles mix in depth, lives of 3 seconds. Frames are with the small Radeon. GPU times are medians on it, then on the GeForce.

| 10 000 sprites | Draws | Frame, native | Frame, web | GPU |
|---|---|---|---|---|
| All alpha | 1 | 1.157 / 1.515 | 2.300 / 2.750 | 0.99, 0.07 |
| Half additive, emitters apart in depth | 10 | as all alpha | not measured | as all alpha |
| **Half additive, mixed in depth** | 4845 | 4.157 / 4.459 | 3.270 / 3.930 | 2.67, 0.48 |
| Additive drawn after alpha, by `cog_draw_order` | 2 | as all alpha | not measured | as all alpha |
| Two atlases, mixed in depth | 4847 | 2.897 / 3.251 | 3.760 / 4.510 | 1.45, 0.08 |
| **One premultiplied material, half glowing** | 1 | 1.246 / 1.533 | 2.340 / 2.805 | 1.05, 0.07 |
| Small meshes | 1 | 0.754 / 1.167 | 1.910 / 2.215 | 0.48 on the Radeon |

| 50 000 sprites | Draws | Frame, native | Frame, web | GPU, Radeon |
|---|---|---|---|---|
| All alpha | 1 | 4.135 / 5.585 | 16.815 / 19.140 | 4.5 |
| Half additive, mixed in depth | 24 504 | 20.070 / 21.026 | 20.435 / 25.595 | 12.2 |
| One premultiplied material, half glowing | 1 | 4.227 / 5.591 | 16.875 / 19.005 | 4.8 |

- **With the GeForce** the web's frames are about the same. Natively its own for mixed are 2.706 / 2.970 for 10 000 and 13.543 / 14.808 for 50 000, against 1.128 / 1.294 and 4.084 / 4.651 in one draw.
- **Premultiplied is the same picture.** I read both frames back: no pixel differs by more than 6 of 255 from the one with two blendings. Additive drawn after alpha differs by more than 8 in 202 405 pixels, a tenth of the picture, since sparks then shine through the smoke before them.
- **How it works:** the blending is one + one minus alpha. The shader multiplies colour by alpha, then lowers the alpha it writes by the particle's number, so 1 adds and 0 covers. The number is a component that scene gives the shader for each entity. The shader is otherwise a copy of the built-in sprite's. Asking the whole of `cog_sprite_sample` at each pixel instead cost 2.4 ms of the Radeon and not 1.
- **It makes [fewer draws where neighbours differ only in atlas or blending](https://github.com/dvoyni/cog/issues/2327) needless for the library's effects.** A game's own atlas among them still splits draws.

### Writes to the GPU

Here is the surprise. Births and deaths cost far more in drawing than in the update, and on the web most of all. Whole frames, all alpha, the Radeon:

| Alive, life | Writes a frame, median | Frame, native | Frame, web |
|---|---|---|---|
| 1000 sprites, 1 s | 19 | 0.193 / 0.353 | 0.385 / 0.545 |
| 1000 sprites, reused | 3 | 0.165 / 0.303 | 0.265 / 0.365 |
| 10 000 sprites, 1 s | 159 | 1.346 / 1.678 | 3.320 / 3.930 |
| 10 000 sprites, 3 s | 95 | 1.087 / 1.498 | 2.275 / 2.765 |
| 10 000 sprites, reused | 7 | 1.122 / 1.426 | 1.450 / 1.595 |
| 50 000 sprites, 1 s | 781 | 4.793 / 6.289 | **26.41 / 30.98** |
| 50 000 sprites, 3 s | 469 | 4.154 / 5.543 | **16.87 / 19.05** |
| 50 000 sprites, reused | 27 | 3.461 / 4.646 | 9.45 / 11.23 |
| 10 000 meshes, 1 s | 99 | 1.045 / 1.278 | 2.375 / 2.700 |
| 10 000 meshes, reused | 5 | 0.634 / 0.988 | 1.095 / 1.165 |

- **Why:** scene copies changed chunks to its buffers on the GPU, and joins neighbours into one write only where the next chunk in its list also follows in the buffer and has changed too (`sync_target`, `src/scene/builtin/mirror.c`, line 270). The list is sorted by the chunks' addresses in memory (`match`, line 156), not by their place in the buffer. Chunks that come and go put the two orders out of step, and chunks where nothing changed stand between those where something did. So each chunk ends as a write of its own, and on the web a write costs about 13 to 22 µs (inferred, from the difference of the frames over that of the writes).
- **Two quick tries**, thrown away since. Going in the buffer's order alone took 737 writes to 609, and a frame from 27.0 to 23.3, in one run. Carrying also up to 16 unchanged chunks that stand between took them to 336:

  | Web, frame | Today | With both |
  |---|---|---|
  | 10 000 sprites, 1 s | 3.320 / 3.930 | 2.580 / 2.775 |
  | 50 000 sprites, 1 s | 26.41 / 30.98 | 17.85 / 19.34 |
  | 50 000 sprites, 3 s | 16.87 / 19.05 | 15.61 / 16.90 |
  | 10 000 meshes, 1 s | 2.375 / 2.700 | 1.975 / 2.125 |

  1000 sprites and every native frame stayed about as they were.
- **It is a slowness, not a wrong picture,** and is worth a ticket of its own outside this map. What the writes that remain are, I did not look into.

## What I would put to the owner

1. Births and deaths as entities, with no reuse.
2. The life function called with a chunk's particles, which may have many emitters, and told so in its docs; or with a list of chunks, if bindings weigh more than a simple signature.
3. The world's space as the default, children by choice.
4. Prewarm through the world, in steps of 1/30 second by default.
5. One premultiplied material and one atlas for `particlefx`.
6. A ticket for the mirror's writes. With it the web's 50 000 may come nearer a frame; until then the docs can say tens of thousands on the desktop and 10 000 on the web.

## How it was measured

- **Machine:** AMD Ryzen 9 7950X3D, 16 cores and 32 threads, Linux 7.0. Its own small Radeon, and an NVIDIA GeForce RTX 4070 SUPER. Another session used the machine at times: each run waited until none of its programs ran and the processor was under 4 % busy, held a lock that session shares, and looked again after.
- **Versions:** cog at `9d002353f`, Zig 0.17.1, Go 1.27.5 through cgo, Playwright's Chromium 160.0.8195.19, in a window.
- **Runs:** each case three times, most in a process of their own. 90 frames to settle, then 300, or 200 where they were drawn, by steps of 1/60 second. Lives vary by a quarter either way, and ages are spread at the start, so births come evenly.
- **Update, bursts, the life function, an emitter's end and prewarm** ran on headless platform and gfx. **Drawing and memory** ran on the real GPU into a picture off the screen.
- **The web's clock** steps by 5 µs, so its times under 0.05 are rough. Its passes were timed by timestamps the page asked for.
- **Frames ran one after another**, not by the display's refresh, with cog's metrics on.
- The program was written over cog's public api alone, as the emitter will be. It lives in `~/.cache/cog-research/particles-cost` on the owner's machine, with every run's output.

## What was not measured

- Phones, macOS and Windows. The web in any browser but Chromium.
- Single-thread mode natively.
- Particles of several entities, with a light, a lit material, a shadow or a body.
- Reuse with the number alive going up and down, so with dead entities parked out of sight.
- Life functions in C# or Zig.
- Flipbooks, trails, sprites that face the camera, soft edges.
- Children below an emitter that turns or is scaled, and an emitter that places its particles itself without the tree.
- The frame in which a burst is first drawn.
- Anything between 10 000 and 50 000, so where the web's limit lies.
- Large sprites that cover the screen many times over, where the GPU would be the limit long before the processor.
- What the emitter adds to a build's size.
