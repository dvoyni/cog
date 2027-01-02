# Particles in other engines

Research for [particles: how other engines part an emitter from what its particles do, and which effects they ship](https://github.com/dvoyni/cog/issues/2560), part of [the map of particles](https://github.com/dvoyni/cog/issues/2125), read in January 2027. It decides nothing. What it suggests for cog is a proposal, since the owner decides.

How to read it:

- Every claim has a link to an engine's own docs, source, tracker or forum. Source is linked at the commit listed under [Sources](#sources).
- **Inferred** marks what I concluded from what I read, and **proposal** what I made up for cog. **Second-hand** marks another's word about a page I could not read. **Not confirmed** and **not read** mark what I could not check.
- What users say in a tracker or on a forum is called so. It is not a fact about the engine. "+28" is the count of thumbs up on the issue on 2 January 2027.
- Unreal's source is not public, so Niagara comes from its docs and its forum. Unity's particle system is closed inside, so it comes from its docs, its C# and the texts of its editor.
- No engine was run, and nothing was measured. The formulas under "proposal" were not tried.
- Words are cog's: emitter, particle, spawn function, life function, prewarm, trail. The engines say system, module, behaviour, initialize and update, warmup, ribbon.

## What speaks against the map

Nothing found breaks the settled split. Two of its sentences do not fit what the engines had to learn, and one leaves out a default.

1. **"The spawn function sets all a particle's properties, where it stands" does not go with births spread along a fast emitter's way.** If each new particle starts from the emitter's place now, all births of a frame stand in one clump. That is so in Godot, Defold, `bevy_hanabi` and three.quarks, and it is an open wish in three of them. Only the emitter knows when in the frame each one was born and where it was then. So the emitter should give each new particle **a start place and an age**, and the spawn function works from those, not from the emitter's place. The life function then needs **a time step for each particle**, not one for the call, since a particle born half a frame ago has lived half a step. See [Births along the way](#births-along-the-way).
2. **"As if it had run for a particle's lifetime already" needs the lifetime before any spawn function has run.** Where the lifetime is the emitter's (Unity, Godot, Defold, PixiJS, three.quarks) prewarm can be a yes or no. Where code sets it at birth (VFX Graph, Niagara) prewarm is a number of seconds. cog has to take one of the two: a lifetime range on the emitter, or seconds. See [Prewarm](#5-prewarm).
3. **Dying with the emitter must not be what a game gets by saying nothing.** It is the default of Unity, Unreal and three.quarks, and "my smoke vanishes when the rocket is destroyed" is the commonest trouble I found. Defold lets particles live on, always. See [The end](#4-the-end).

## What it suggests for cog

Each is a proposal, tied to the ticket it serves.

For [the emitter](https://github.com/dvoyni/cog/issues/2561):

- **Lifetime** is a range on the emitter, two numbers, written into `cog_particle` before the spawn function, which may change it. Then prewarm and "most alive" can be reckoned, and the commonest number of all is in the prefab's file.
- **Births:** a rate by time, a rate by distance, and bursts as a count, a time, how often and how far apart. A burst with a length of its own, as `bevy_hanabi` has, covers a steady stream too, but reads worse than a plain rate.
- **Most alive:** when reached, births are dropped, not owed. Everyone does so. Recycling the oldest is an extra of Unity's alone.
- **Births along the way** as [below](#births-along-the-way), always on, with a **speed above which the emitter is taken to have been put elsewhere** and nothing is spread, and a call that says so outright.
- **A burst from code** at a place, with a count, so that one emitter serves every hit. Unity's `Emit`, Godot's `emit_particle` and Epic's advice all go there.
- **When the emitter goes, its particles live on,** unless a setting says they die.
- **Stop** ends births, and stop-and-clear removes the particles too: two calls or one with a flag, as everywhere.
- **An effect that is over removes its entity by a setting,** once no birth is to come and its last particle is gone. For an effect of several layers it must wait for **all emitters below the entity**: Unity's does not, and that is a known trouble.
- **Prewarm is a yes or no** if the lifetime is the emitter's. Its step is a setting, 1/30 s by default. Only for an emitter that loops.

For [the two functions](https://github.com/dvoyni/cog/issues/2562):

- **Many particles a call** has one close relative, Unity's job over a batch, and PixiJS' spawn over a wave. All others call for one at a time, and run it on the GPU or in a virtual machine to bear it. Nothing speaks against cog's way.
- **Names:** PixiJS' behaviours are found by a registered name from JSON, each with its own numbers. It is the closest to what the map wants, and nobody complained of it in what I read.
- **A time step for each particle,** in the call's arrays, for newborns and prewarm. All equal otherwise.
- **The function may end a particle early** by what it returns or writes, as [PixiJS](https://github.com/pixijs-userland/particle-emitter/blob/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/src/behaviors/Behaviors.ts#L20-L26) and [Niagara](https://dev.epicgames.com/documentation/en-us/unreal-engine/particle-update-group-reference-for-niagara-effects-in-unreal-engine) allow.
- **A long step is cut** to 0.1 s, as in Godot and three.quarks, a setting. cog's updates are fixed steps, but the scene's clock moves by the loop's time, so after a late frame `cog.scene.update` may be handed a long one.
- **Pause and speed for all** are the scene's time scale, as it is. What is open is an effect that plays on in a pause menu: Unity has a clock for it, and in cog it can be an effect in a scene of its own.

For [sprites that face the camera](https://github.com/dvoyni/cog/issues/2563):

- **Stretching needs no component.** The entity's rotation points the sprite's long side along the flight and its scale gives the length; the shader turns it about that side to the camera. Godot and Niagara do the same with the particle's own up axis. The life function writes both.
- **Flying at the camera,** such a sprite shrinks to nothing. Unity has a second way, where it never gets shorter than wide. [Take that one](#the-stretched-sprite), or offer both.

For [soft edges](https://github.com/dvoyni/cog/issues/2564):

- One formula everywhere: `saturate((depth behind − own depth) / distance)`. Distance 1 by default where I could read one: URP, Godot, three.js. Sample 0 of a picture with several samples is enough for Unity.
- **What the fade multiplies depends on the blending:** alpha, or the whole colour where it is added or premultiplied, or towards white where it multiplies.
- A second fade close to the camera is cheap, needs no depth, and Unity, Godot and others have it apart from the first.

For [trails](https://github.com/dvoyni/cog/issues/2565):

- **Keep points by distance, drop them by age.** Never one a frame: in three.quarks and drei the trail's length changes with the frame rate.
- Godot's new `Trail3D` is small, MIT, recent, and made for swords and rockets. Its [way](#godots-trail3d) is the one to start from.
- **Points in one storage buffer for all trails,** widened in the vertex shader, as three.quarks does on WebGPU.

For [the effects](https://github.com/dvoyni/cog/issues/2566):

- What everybody shows: **fire, smoke, sparks, an explosion.** Then **rain and snow.** Magic is a matter of colour and image on the same functions. Dust is smoke. See [Ready effects](#8-ready-effects).
- **Two pairs of functions do for all:** one of a cone with forces, one of falling in a box.

## Across the engines

"–" is where there is none.

| | Unity particles | Unity VFX Graph | Niagara | Godot 4 | Defold | `bevy_hanabi` | PixiJS emitter | three.quarks |
|---|---|---|---|---|---|---|---|---|
| Runs on | CPU | GPU | either | either | CPU | GPU | CPU | CPU |
| Own behaviour | a job after Unity's own | a graph | modules, graph or HLSL | a shader | – | expressions | a class by name | a class by name |
| Given | many, a batch | one | one | one | – | one | spawn: a wave; life: one | one |
| Lifetime set by | emitter | spawn code | spawn code | emitter | emitter | spawn code | emitter | emitter |
| Rate by distance | yes | yes | yes | – | – | – | – | yes |
| Bursts | yes | yes | yes | one number, `explosiveness` | – | yes | waves | yes |
| Births along the way | not confirmed | by the graph | **yes, an option** | in time, not place | – | – | **yes, always** | – |
| At the most alive | halts births | drops | not confirmed | cannot be reached | drops | drops | drops | not confirmed |
| Space by default | local | local or world for each part | world, `Local Space` an option | world | world or emitter | world | the container's | local |
| Emitter destroyed | particles gone | gone | gone | gone | **live on** | not confirmed | gone by `destroy` | gone |
| Prewarm | one loop | seconds and steps | seconds and steps | seconds | seconds, capped by lifetime | – | – | one loop |
| Its step | not confirmed | chosen | chosen | 1/30 s | 1/60 s | – | – | 1/60 s |
| Removes itself | stop action | pooling | auto destroy | a signal, one shot only | always | – | `playOnceAndDestroy` | `autoDestroy` |
| Out of view | pauses loops | recomputes by flags | by effect type | GPU: not drawn | goes on | stops by its visible flag | – | goes on |
| Trails | on particles, and a component | strips | ribbons | on particles, and a node | – | ribbons of particles | – | on particles |
| Soft edges | material | output's option | node in a material | material | – | – | – | option |

The links are in the sections below. Where the sections say more than the table, they are right.

## 1. The split

**Unity's particle system** is one component of many modules: [the main one](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysMainModule.html) with lifetime, speed, size and colour at the start, then [emission](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysEmissionModule.html), shape, and velocity, colour and size over lifetime. A game's own behaviour is written in C#, as [a job](https://docs.unity3d.com/6000.3/Documentation/Manual/particle-system-job-system-integration.html) that runs after Unity's own step. Its three forms take [all particles](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Modules/ParticleSystem/Managed/IJobParticleSystem.cs#L266), one index, or [a batch, by a start and a count](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Modules/ParticleSystem/Managed/IJobParticleSystem.cs#L777). It gets [arrays by field](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Modules/ParticleSystem/Managed/ParticleSystemJobStructs.cs): places, velocities, sizes, colours, the share of life passed, seeds, and two free `vec4`. There is no spawn function of a game's own: the job sees a newborn as any other.

**VFX Graph** parts it as the map does: [Spawn, Initialize, Update and Output](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/Context-Initialize.md). Spawn only counts. Initialize runs once for each new particle, Update for each living one, for one at a time and on the GPU. A newborn is [initialized, then updated once, then drawn](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/Context-Initialize.md#L43), in its first frame.

**Niagara** has [the same groups](https://dev.epicgames.com/documentation/en-us/unreal-engine/key-concepts-in-niagara-effects-for-unreal-engine): system, emitter, particle spawn, particle update, render. Everything in a group is a module, in a graph or HLSL, cog's "one or two functions" cut small and stacked. A system holds several emitters.

**Godot** is close too. The [node](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml) has the count, lifetime and time. What a particle does is a material's: a ready one of many numbers, or [a shader with `start()` and `process()`](https://docs.godotengine.org/en/stable/tutorials/shaders/shader_reference/particle_shader.html), for one particle a call. The CPU node has only the ready numbers.

**Defold** has [emitters and modifiers](https://github.com/defold/doc/blob/9d9066aabe70946a42723a7d2ebe6c97295adeb0/docs/en/manuals/particlefx.md) in one file: acceleration, drag, radial and vortex. No code of a game's. Changing its numbers by code was [asked for](https://github.com/defold/defold/issues/3417) (+23) and done.

**`bevy_hanabi`** builds an effect from init, update and render modifiers and [an expression language](https://github.com/djeedai/bevy_hanabi/blob/e5d32795d0c1f70c5730661ddf79cb53d3ce3b6d/README.md), made into a shader. A file of an effect is [hard to read and write by hand](https://github.com/djeedai/bevy_hanabi/issues/223), its author says.

**PixiJS' emitter** is the nearest to cog's. The emitter has lifetime, rate, waves, a most alive, and its place. All else is a list of [behaviours](https://github.com/pixijs-userland/particle-emitter/blob/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/src/behaviors/Behaviors.ts#L9-L33), `{type, config}` in JSON, found by [a registered name](https://github.com/pixijs-userland/particle-emitter/blob/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/src/Emitter.ts#L33):

- `initParticles(first)` gets a whole wave, as a linked list.
- `updateParticle(particle, dt)` gets one, and returns true to end it.
- `order` sorts them. Those of order 0 set a place [before the emitter's own place and turn are applied](https://github.com/pixijs-userland/particle-emitter/blob/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/src/behaviors/Behaviors.ts#L61-L76), so a shape is written as if the emitter stood at zero.

**three.js** has no particle system. It has [a function for soft edges](https://github.com/mrdoob/three.js/blob/7ef6be65ee29a6abf82e21016c558d14357f61ec/examples/jsm/tsl/utils/SoftParticles.js) and examples. The most used library I found is three.quarks, 452,614 downloads from npm in December 2026 against 39,731 of three-nebula, which I did not read. It copies Unity's settings, with [behaviours](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/three.quarks/src/ParticleSystem.ts) of an `initialize` and an `update`, each for one particle.

What this says for cog:

- Lifetime, rate and a most alive are the emitter's in every engine of a CPU. Shape, speed and gravity are not, in all but Unity, Defold, three.quarks and Godot's CPU node, so the map's split is the newer engines' split.
- **Inferred:** one particle a call is common because the code becomes a shader or a virtual machine's program. Unity, whose jobs are native code, gives batches.

## 2. The emitter's settings

| | Where it is | How |
|---|---|---|
| Rate | all but Godot | Godot's is [the count divided by the lifetime](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L79), so a longer life means fewer births. Changing the count [starts the effect again](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L80) |
| Rate by distance | Unity, VFX Graph, Niagara, three.quarks | Unity: ["only spawns new particles when it moves"](https://docs.unity3d.com/6000.3/Documentation/ScriptReference/ParticleSystem.EmissionModule-rateOverDistance.html). VFX Graph: [10 for each unit, and none above a speed of 50](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Runtime/CustomSpawners/SpawnOverDistance.cs). Niagara: [Spawn Per Unit](https://dev.epicgames.com/documentation/en-us/unreal-engine/emitter-update-group-reference-for-niagara-effects-in-unreal-engine) |
| Bursts | Unity, VFX Graph, Niagara, hanabi, three.quarks | Unity: [time, count, cycles, interval, probability](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysEmissionModule.html) |
| Duration and loops | all but Godot and PixiJS in part | Niagara: [once, several or endless, with a delay](https://dev.epicgames.com/documentation/en-us/unreal-engine/emitter-update-group-reference-for-niagara-effects-in-unreal-engine). Turning looping off in Unity ends at the end of the loop under way |
| Start delay | Unity, VFX Graph, Niagara, Defold | Layers of an explosion are set off one after another by it |
| Most alive | all | below |
| Chance to be born | Unity for a burst, PixiJS | `spawnChance` |

`bevy_hanabi` has [one form for all of them](https://github.com/djeedai/bevy_hanabi/blob/e5d32795d0c1f70c5730661ddf79cb53d3ce3b6d/src/spawn.rs#L180-L216): a count, the time over which to spread it, a period and how many periods, 0 for ever. A rate is a spread as long as its period, and a burst has a spread of 0.

**At the most alive,** births are dropped and not made up later: [Defold](https://github.com/defold/defold/blob/2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d/engine/particle/src/particle.cpp#L912-L914), [PixiJS](https://github.com/pixijs-userland/particle-emitter/blob/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/src/Emitter.ts#L656-L661), and VFX Graph, whose [capacity](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/Context-Initialize.md#L13) is fixed. Unity contradicts itself. Its editor says ["emission will be temporarily halted"](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Editor/Modules/ParticleSystemEditor/Managed/ParticleSystemModules/InitialModuleUI.cs#L55), its manual ["some particles are removed"](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysMainModule.html). Its [ring buffer](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Editor/Modules/ParticleSystemEditor/Managed/ParticleSystemModules/InitialModuleUI.cs#L78) is the other choice: nothing dies by age, and a new one takes the oldest's place. It suits marks on the ground.

**Several images or prefabs by weight.** Unity picks a mesh [evenly or by weight](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Modules/ParticleSystem/Managed/ParticleSystemEnums.cs). In Defold an emitter has one image, and [several](https://github.com/defold/defold/issues/5332) is an open wish (+33): its [confetti](https://github.com/defold/examples/blob/9eedd35d3ce0ae01d6d89642247ea28c8d8b1ba2/particles/confetti/example.md) is six equal emitters, one for each colour. cog's list of prefabs by weight answers that.

**What users miss where it is not there:**

- Godot: [births along a fast emitter's way](https://github.com/godotengine/godot-proposals/issues/8088) (+28), [by distance](https://github.com/godotengine/godot-proposals/issues/780) (+19), [from a skinned mesh](https://github.com/godotengine/godot-proposals/issues/5051) (+42), [changing the count without starting again](https://github.com/godotengine/godot-proposals/issues/5939) (+17), [particles that never die](https://github.com/godotengine/godot-proposals/issues/2614) (+22), [playing the emitters below one with it, each with a delay](https://github.com/godotengine/godot-proposals/issues/7790) (+17).
- Defold: [clearing at once](https://github.com/defold/defold/issues/5265) (+10, done), [circling](https://github.com/defold/defold/issues/11480) (+14).

**A burst from code** at many places: Unity's [`Emit`](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Modules/ParticleSystem/ScriptBindings/ParticleSystem.bindings.cs) with a place and a count, Godot's [`emit_particle`](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L29), not in its web renderer. Epic calls it ["system as a service"](https://dev.epicgames.com/documentation/en-us/unreal-engine/scalability-and-best-practices-for-niagara): one effect that lives on and serves many impacts, since starting one for each costs, even from a pool.

## 3. Local and world space

| | Choices | Default |
|---|---|---|
| Unity | local, world, or [**custom**: any other object's space](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Editor/Modules/ParticleSystemEditor/Managed/ParticleSystemModules/InitialModuleUI.cs#L68) | local, from memory |
| Niagara | [`Local Space`](https://dev.epicgames.com/documentation/en-us/unreal-engine/emitter-settings-reference-for-niagara-effects-in-unreal-engine) on or off | [world](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/VersionedNiagaraEmitterData?application_version=5.6) |
| Godot | [`local_coords`](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L137) | world |
| Defold | [world or emitter](https://github.com/defold/doc/blob/9d9066aabe70946a42723a7d2ebe6c97295adeb0/docs/en/manuals/particlefx.md) | – |
| `bevy_hanabi` | [`Global`, `Local`](https://github.com/djeedai/bevy_hanabi/blob/e5d32795d0c1f70c5730661ddf79cb53d3ce3b6d/src/lib.rs#L494-L516) | global |
| PixiJS | the container a game gives | – |
| three.quarks | `worldSpace` | [local](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/three.quarks/src/ParticleSystem.ts#L224) |

Unity's third choice is for a fight on a moving ship: particles stand still to the deck and not to the world. **Inferred:** with entities, cog can have it for the price of one field, a parent other than the emitter. It is not needed now; the option could be named so that it may grow into one.

**The emitter's own speed.** Unity can add [the emitter's velocity to its particles'](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysInheritVelocity.html), once at birth or all along, and Defold [once](https://github.com/defold/defold/blob/2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d/engine/particle/src/particle.cpp#L917-L921). Without it, in world space, sparks of a fast car stand in the air behind it, which is right for smoke and wrong for sparks. **Proposal:** the spawn function is told the emitter's velocity. cog cannot ask physics, so it is the way moved over the step.

**World space and physics that steps apart from the picture.** In Godot, [an emitter moved by physics with interpolation](https://github.com/godotengine/godot/issues/92006) (+13) gives wrong places to particles in the world.

**Trails in the world while the particles are the emitter's** is an option of Unity's, [`World Space`](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysTrailsModule.html), and a small wish in [Godot](https://github.com/godotengine/godot-proposals/issues/13099) (+1).

### Births along the way

| | In time | In place |
|---|---|---|
| PixiJS | [yes](https://github.com/pixijs-userland/particle-emitter/blob/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/src/Emitter.ts#L665-L680) | **yes**: between the last place and this one |
| Niagara | [yes, an option](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraInterpolatedSpawnMode?application_version=5.6) | **yes**: the update runs for the part of a frame, with values between the two frames |
| VFX Graph | – | by the graph: the spawner [gives the old place and the new](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Runtime/CustomSpawners/SpawnOverDistance.cs) |
| Godot | [yes](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/cpu_particles_3d.cpp#L817-L840) | no: [one place for all births of a step](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/cpu_particles_3d.cpp#L778-L783) |
| Defold | no: [all a whole step old](https://github.com/defold/defold/blob/2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d/engine/particle/src/particle.cpp#L980-L981) | [no](https://github.com/defold/defold/blob/2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d/engine/particle/src/particle.cpp#L915-L931), an [open wish](https://github.com/defold/defold/issues/3229) (+2) |
| `bevy_hanabi` | no | no: ["all particles spawned in a same frame spawn at the same position"](https://github.com/djeedai/bevy_hanabi/blob/e5d32795d0c1f70c5730661ddf79cb53d3ce3b6d/examples/demo/ribbon.rs#L69-L72) |
| three.quarks | no | [no](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/three.quarks/src/ParticleSystem.ts#L1083-L1086), even for births by distance |

Epic says what it buys: ["much smoother spawning for high spawn rates, erratic frame rates and fast moving emitters"](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraInterpolatedSpawnMode?application_version=5.6), for "some performance overhead". And what it costs not to run the update on newborns at all: "visual pops", where the update sets size or colour. So **the life function runs on a newborn before it is first drawn.**

**Proposal,** PixiJS' way with both rates. Over one step of `dt`, with the emitter's transform before, `A`, and now, `B`:

```
owed += rate * dt                       // owed0 is what was left before, in [0, 1)
n = floor(owed);  owed -= n
for k in 1..n:
    t   = (k - owed0) / rate            // when in the step it was born
    f   = t / dt                        // 0 at A, 1 at B
    age = dt - t                        // what it has lived already
    place = { lerp(A.position, B.position, f), slerp(A.rotation, B.rotation, f) }

way = length(B.position - A.position)
gone += way * per_unit                  // births by distance, with an owed of its own
for k in 1..floor(gone):
    f   = (k - gone0) / (way * per_unit)
    age = dt * (1 - f)                  // and place as above
```

- `n` is cut to what is left of the most alive. The rest is dropped.
- A particle whose age is already past its lifetime is not made, as in [PixiJS](https://github.com/pixijs-userland/particle-emitter/blob/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/src/Emitter.ts#L704-L708). It matters for short lives and long steps.
- **No spreading** in the emitter's first step, when it was hidden or paused, and when `way / dt` is above a setting. VFX Graph has [such a limit, 50 units a second](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Runtime/CustomSpawners/SpawnOverDistance.cs), and spawns nothing at all then. PixiJS has [a call](https://github.com/pixijs-userland/particle-emitter/blob/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/src/Emitter.ts#L495-L503) for who moves the emitter. In Godot it is [an open wish](https://github.com/godotengine/godot-proposals/issues/15436) (+16), for portals and worlds whose origin moves.
- For particles that are the emitter's children the place is the emitter's own, and only the age is spread.
- The spawn function is given `place` for each, puts its shape around it, and turns its directions by it.
- The life function is then called on the newborns with `age` as each one's step. So it takes **an array of steps**. The other way is a call for the newborns one by one, which is what the map wants to avoid.
- A burst is not spread: it is one moment, at its own `t`, all at one place.
- In cog the step is the update's and not the frame's, and clumps come all the same: a rocket at 50 m/s moves 0.8 m in an update, and at 300 births a second five stand in each place.
- With a path that bends, a straight line between two updates shows corners only for very fast emitters. Nobody I read does better.

## 4. The end

**Stopping.** Two ways everywhere: births end and the living live out their time, or all go at once. Unity: [`StopEmitting` and `StopEmittingAndClear`](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Modules/ParticleSystem/Managed/ParticleSystemEnums.cs), the first by default. Niagara: [Complete, Kill, Continue](https://dev.epicgames.com/documentation/en-us/unreal-engine/emitter-update-group-reference-for-niagara-effects-in-unreal-engine). Defold: [`stop` with `clear`](https://github.com/defold/doc/blob/9d9066aabe70946a42723a7d2ebe6c97295adeb0/docs/en/manuals/particlefx.md). PixiJS: [`emit = false`](https://github.com/pixijs-userland/particle-emitter/blob/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/src/Emitter.ts#L505-L514), and `cleanup`.

**The emitter destroyed with particles alive.** Only Defold lets them live, and always: the component goes, the particles are [handed on and "retired"](https://github.com/defold/defold/blob/2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d/engine/gamesys/src/gamesys/components/comp_particlefx.cpp#L246-L268), a loop ends after the one under way, and the rest is [swept when the last is gone](https://github.com/defold/defold/blob/2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d/engine/gamesys/src/gamesys/components/comp_particlefx.cpp#L316-L325). three.quarks goes the other way: an emitter taken out of the scene [loses all at once](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/three.quarks/src/ParticleSystem.ts#L969-L976).

In Unity and Unreal they vanish, and users have asked about it for fifteen years:

- Unity, [2011](https://discussions.unity.com/t/particles-disappear-when-game-object-is-destroyed/28617): a bolt's trail goes as it hits. The answer since then: unhang the emitter, stop it, and have it remove itself.
- Unreal, [2019](https://forums.unrealengine.com/t/how-to-keep-spawned-niagara-particles-alive-after-actor-is-destroyed/457521): "I know that this is a workaround but I was hoping that there is some form of setup that spawned particles are not destroyed." [The same in 2024](https://forums.unrealengine.com/t/niagara-is-auto-destroyed-when-the-actor-is-destroyed/1693408).
- [Another thread](https://forums.unrealengine.com/t/how-to-stop-a-niagara-system-from-spawning-new-particles-and-still-complete-existing-particles/125029): `Deactivate` is right, but only where the emitter's answer to it is "Complete" and not "Kill".

The map's option covers it. What is left is the default, and living on is what people expect.

**Who removes an explosion.**

- Unity: [a stop action](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysMainModule.html), none, disable, destroy or a callback, once its time is past and the last particle is dead. A loop has to be stopped by script first. It [does not wait for the layers below it](https://discussions.unity.com/t/particle-system-stop-action/759209): a short fire removes its longer smoke. A Unity developer there calls it "somewhere between bug and feature request".
- Unreal: [`auto_destroy`, true by default](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraFunctionLibrary?application_version=5.6) in the calls that start an effect, and a [pool](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NCPoolMethod?application_version=5.6).
- Godot: a game waits for [`finished`](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L190), which comes [only from one shots](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L64). Before it was there, people set timers by guess, and [it had +42](https://github.com/godotengine/godot-proposals/issues/649).
- PixiJS: [`playOnceAndDestroy`](https://github.com/pixijs-userland/particle-emitter/blob/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/src/Emitter.ts#L534-L545). three.quarks: `autoDestroy`.

**Proposal:** "over" is: no birth can come, by rate, loop or a burst still due, and no particle lives, for this emitter and all under the entity the setting is on. A trail still seen counts too.

## 5. Prewarm

| | Asked as | How far | Step | Where not |
|---|---|---|---|---|
| Unity | [yes or no](https://docs.unity3d.com/6000.3/Documentation/ScriptReference/ParticleSystem.MainModule-prewarm.html) | ["as if it had emitted one loop cycle"](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Editor/Modules/ParticleSystemEditor/Managed/ParticleSystemModules/InitialModuleUI.cs#L53) | not confirmed | only loops; not with a delay; on an emitter below another it ["wastes resources"](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Editor/Modules/ParticleSystemEditor/Managed/ParticleSystemModules/InitialModuleUI.cs#L80) |
| VFX Graph | [time, steps or step](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/VisualEffectGraphAsset.md#L36-L38), two of three | as asked | as asked | – |
| Niagara | [time, count, step](https://dev.epicgames.com/documentation/en-us/unreal-engine/system-settings-reference-for-niagara-effects-in-unreal-engine) | as asked | as asked | – |
| Godot | [seconds](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L143-L145) | as asked | [one over its fixed rate, else 1/30](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/cpu_particles_3d.cpp#L682-L698) | – |
| Defold | seconds | [no further than the longest life](https://github.com/defold/defold/blob/2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d/engine/particle/src/particle.cpp#L487) | [1/60, "hard coded for now"](https://github.com/defold/defold/blob/2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d/engine/particle/src/particle.cpp#L368-L379) | – |
| three.quarks | yes or no | [one loop](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/three.quarks/src/ParticleSystem.ts#L987-L993) | [1/60](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/three.quarks/src/ParticleSystem.ts#L65) | only loops |

- **The cost is paid in one frame, and all warn of it.** Epic: ["It's best to avoid warmup"](https://dev.epicgames.com/documentation/en-us/unreal-engine/scalability-and-best-practices-for-niagara), each frame of it is run one after another and "can very easily lead to hitches". Godot: [it can be very expensive, and may even crash the GPU](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L145).
- **Bursts** are run as any time passes, in all I read code of: one due in the time run ahead is fired then.
- **The emitter stands still** during it. Nobody guesses where it came from.
- **One that does not loop:** Unity and three.quarks leave prewarm out. In VFX Graph, Niagara and Godot it starts that far in, so an explosion may start half over, which a game may want when it loads a save.

**Proposal:**

```
T = the longest lifetime                 // the longer of the emitter's range
N = ceil(T / step)                       // step: 1/30 s, a setting
clock = -(N * step)                      // a loop's own time is taken modulo its duration, so that
for i in 1..N: step births, life and deaths, as in any frame    // at clock 0 the loop is at its start
```

- After the longest lifetime, more of it changes nothing for a steady rate. One loop, as Unity has it, is too short where a life is longer than the loop, and too long where it is shorter.
- With bursts in a long loop, a lifetime is right as well: a burst older than that is dead.
- The cost, by arithmetic: at a rate `r` the particles stepped are about `r · T · N / 2`. 100 a second that live 2 s come to 6000 steps of one particle, and 40 a second that live 5 s to 15 000. By the map's own figures that is well under a frame. Making 200 entities is the larger part. **Not measured.**
- To spread a big one over frames would show it filling. Do it before the entity is first seen, as the map says.
- A prefab that holds an emitter: the one inside is born during the steps, and is stepped by them too, from its birth. It should not prewarm by itself, or its time is counted twice. Unity's warning is about that.
- What physics moves stays where it was born. Say so in the docs, and leave it out by the setting.

## 6. Time

| | Pause, slow motion | A long frame | Seed |
|---|---|---|---|
| Unity | [speed for each, and a clock that the game's pause does not stop](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysMainModule.html) | not confirmed | random, or given |
| VFX Graph | [ignores the time scale by an option](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/VisualEffectGraphAsset.md) | [several fixed steps by an option](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/VisualEffectGraphAsset.md#L30-L31) | random, or given |
| Niagara | [pause, and a speed of its own](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraComponent?application_version=5.6) | [fixed steps by an option](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraSystem?application_version=5.6) | repeats ["as long as delta time is not variable"](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/VersionedNiagaraEmitterData?application_version=5.6) |
| Godot | `speed_scale`, pause by the tree | [cut to 0.1 s](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/cpu_particles_3d.cpp#L733-L738), then steps of 1/30 | random, or [given](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L180) |
| `bevy_hanabi` | [a clock of all effects' own](https://github.com/djeedai/bevy_hanabi/blob/e5d32795d0c1f70c5730661ddf79cb53d3ce3b6d/src/time.rs) | one step | given, for the effect or each |
| three.quarks | pause | [cut to 0.1 s](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/three.quarks/src/ParticleSystem.ts#L995-L997) | – |

- Godot steps its particles [30 times a second by default](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L121), and [interpolates](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L132) between. It repeats better and looks worse up close. The CPU node steps by the frame unless told.
- Defold's users found [drag to depend on the game's speed](https://github.com/defold/defold/issues/13345). Write drag as `v *= exp(-drag * dt)`, not `v *= 1 - drag * dt`, and it does not. cog's ready functions should hold to that.
- Nobody promises a repeat at any frame rate. The map gives up nothing others have.
- Going back or to a given time is by running from the start: Unity's [`Simulate`](https://docs.unity3d.com/6000.3/Documentation/ScriptReference/ParticleSystem.Simulate.html), Godot's `request_particles_process`, Niagara's `seek_to_desired_age`. It is prewarm again. cog needs no more.

**In cog** an update is a fixed step, but the scene's clock [moves by the loop's time](https://github.com/dvoyni/cog/blob/main/docs/api.md), times its scale, as `scene_api->update` is called. So what a step of particles covers may be long after a late frame, or at a large scale.

**Proposal:** one step of births and life for each `cog.scene.update`, by what the scene's clock moved, cut to 0.1 s, a setting. Births are spread within it, so a late frame shows no clump. Time that is cut off is lost to the particles and not made up, as in Godot.

## 7. Out of view

| | What stops | How it catches up |
|---|---|---|
| Unity | ["Automatic"](https://docs.unity3d.com/6000.3/Documentation/ScriptReference/ParticleSystemCullingMode.html): loops pause, one shots go on | not at all, or by [`PauseAndCatchup`](https://docs.unity3d.com/6000.3/Documentation/ScriptReference/ParticleSystemCullingMode.html), one big step |
| VFX Graph | three choices by [flags](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/VisualEffectGraphAsset.md), on bounds that are set, recorded or reckoned. Reckoned ones [force it to run always](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/visual-effect-bounds.md#L13) | not at all |
| Niagara | by distance, by visibility and by a budget, in an [effect type](https://dev.epicgames.com/documentation/en-us/unreal-engine/scalability-and-best-practices-for-niagara) | asleep, or begun again when seen |
| Godot | drawn or not by [a box given by hand, 8 m wide](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/GPUParticles3D.xml#L183). The CPU node [stops when hidden](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/cpu_particles_3d.cpp#L656-L660) | not at all |
| Defold | drawing only (**inferred**: its update asks nothing of the view), by [bounds](https://github.com/defold/defold/blob/2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d/engine/gamesys/src/gamesys/components/comp_particlefx.cpp#L661) | – |
| `bevy_hanabi` | [all, when its visible flag is off](https://github.com/djeedai/bevy_hanabi/blob/e5d32795d0c1f70c5730661ddf79cb53d3ce3b6d/src/asset.rs#L53-L95); `Always` is the other choice | not at all |

- Bounds are the trouble: particles are not where the emitter is, so a box has to be guessed, and a wrong one makes an effect blink out at the screen's edge. In Godot, turning the box off is [a wish](https://github.com/godotengine/godot-proposals/issues/5975). **cog has no such trouble,** since each particle is an entity with bounds of its own.
- So **drawing** needs nothing. What is open is whether births and life functions stop for an emitter nobody sees.
- **Proposal:** run always, in the first release. It is the only one that is never wrong, and a game may pause an emitter it knows to be far. If a setting comes, it is Unity's "loops pause, one shots go on", off by default, and prewarm on return in the place of catching up.
- **Hidden:** the emitter's own visible flag hides its children with it. Whether births go on then is a choice. Godot's CPU node and `bevy_hanabi` stop time; I would do the same, and start again without spreading.

## 8. Ready effects

What each ships, or shows in its own examples:

| | Fire | Smoke | Sparks | Explosion | Fireworks, confetti | Rain, snow | Other |
|---|---|---|---|---|---|---|---|
| [Unity's Particle Pack](https://assetstore.unity.com/packages/vfx/particles/particle-pack-127325) | × | | | × | | | ice, dissolving |
| [VFX Graph's additions](https://github.com/Unity-Technologies/Graphics/tree/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Samples~/VFXGraphAdditions/VFX) and [templates](https://github.com/Unity-Technologies/Graphics/tree/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Editor/Templates) | × | × | × | | × | | lightning; a loop, a burst, trails |
| Niagara's guides | | [×](https://dev.epicgames.com/documentation/en-us/unreal-engine/how-to-create-a-smoke-effect-using-sprite-particles-in-niagara-for-unreal-engine) | [×](https://dev.epicgames.com/documentation/en-us/unreal-engine/how-to-create-a-sparks-effect-in-niagara-for-unreal-engine) | | | | a fountain and a burst as templates |
| [Godot's 3D demo](https://github.com/godotengine/godot-demo-projects/blob/64e8cd6dd1495acf1dfa1461d632b9b18abeab0e/3d/particles/test.tscn) and [2D](https://github.com/godotengine/godot-demo-projects/tree/64e8cd6dd1495acf1dfa1461d632b9b18abeab0e/2d/particles) | × | × | × | × | | | foam, a force field |
| [Defold's examples](https://github.com/defold/examples/tree/9eedd35d3ce0ae01d6d89642247ea28c8d8b1ba2/particles) | × | × | | × | × | | |
| [`bevy_hanabi`'s](https://github.com/djeedai/bevy_hanabi/tree/e5d32795d0c1f70c5730661ddf79cb53d3ce3b6d/examples/demo) | | × | | | × | | a portal, lightning |
| [PixiJS emitter's](https://github.com/pixijs-userland/particle-emitter/tree/0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04/docs/examples) | × | × | × | × | | × | bubbles, a fountain, gas, coins |
| [three.quarks'](https://github.com/Alchemist0823/three.quarks/tree/9d0445c5949c7da570f412ad7007efecd0357886/packages/quarks.examples) | | × | | × | | | a muzzle flash |
| [three.js'](https://github.com/mrdoob/three.js/tree/7ef6be65ee29a6abf82e21016c558d14357f61ec/examples) | | × | | | | × | |

- None of the engines links a library of effects into a game. They ship examples to copy. **cog's `particlefx`, a call for each effect, would be a new thing here.** What people do with a ready one is to open it and change it, so its prefab must be easy to copy out.
- The most used packs of others, as [Cartoon FX](https://assetstore.unity.com/packages/vfx/particles/cartoon-fx-remaster-free-109565), are for hits, magic and explosions in a strong style. I could not read their lists.
- The images: [Kenney's Particle Pack](https://kenney.nl/assets/particle-pack), 80 of 512 × 512, is CC0. Godot's own demo [takes its smoke from it](https://github.com/godotengine/godot-demo-projects/tree/64e8cd6dd1495acf1dfa1461d632b9b18abeab0e/3d/particles/kenney). Unity's pack is under Unity's own licence, so it is no source.
- Defold's fire is [one blurred dot for the flames](https://github.com/defold/examples/blob/9eedd35d3ce0ae01d6d89642247ea28c8d8b1ba2/particles/fire_and_smoke/example.md), 35 a second, tinted from orange to red and shrinking, and eight smoke images a second over it. So a flame needs no flipbook. In Godot, [blending between a flipbook's frames](https://github.com/godotengine/godot/issues/50442) is a wish (+29), and Unity has it.

**What a small game really needs,** my judgement from this table:

1. **Smoke.** With other numbers it is dust underfoot, steam, a puff on landing and a rocket's wake.
2. **Fire,** a loop of flames, smoke and a few sparks: an effect of three layers.
3. **Sparks,** a burst, stretched along their flight. It serves every hit, and with another image confetti, coins and splinters.
4. **An explosion:** a flash, a burst of fire, sparks and smoke that stays. All four are made of what is above.
5. **Rain and snow,** one effect with two sets of numbers. It is the odd one: it fills a box around the camera.
6. **A glow of magic:** motes that rise and swirl, added to the light. It is the least shown by others, and the easiest to make from the first function. Last in order, or a prefab in the example only.

**The functions behind them,** a proposal to try in the prototype:

- **A cone with forces.** Spawn: a place in a ball, box or disc, a direction in a cone, and ranges of speed, size, turn and spin. Life: gravity, drag, a swirl around an axis, size and colour over life by a few keys. Serves 1 to 4 and 6. Unity's first modules, Defold's four modifiers and Niagara's list ([gravity, drag, vortex, curl noise, wind, attraction](https://dev.epicgames.com/documentation/en-us/unreal-engine/particle-update-group-reference-for-niagara-effects-in-unreal-engine)) all hold these. Noise is what Niagara and Unity add to smoke, and the first to add if it looks dead.
- **Falling in a box.** Spawn: anywhere in a box. Life: fall, drift, and come in again on the other side as the camera moves, so nothing is born or destroyed. Serves 5.

## 9. Trails

Two kinds. A trail **behind a thing** keeps the places it was at. A **ribbon** joins many particles, each of which moves on by itself, as hair or lightning. cog's map asks for the first. The second falls out of it if the points are entities, and nobody asked.

| | Kept by | Faces | UVs | On particles | End |
|---|---|---|---|---|---|
| Unity's [`TrailRenderer`](https://docs.unity3d.com/6000.3/Documentation/Manual/class-TrailRenderer.html) | a least distance, and a time | view, or the object's Z | stretched, tiled, by segment, by segment repeated, fixed to the world | – | destroys its object after it stood still |
| Unity's [particle trails](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysTrailsModule.html) | the same; time as a share of the particle's life | view | the same | a share of them | die with the particle, or fade by themselves |
| VFX Graph's strips | the graph | as its particles | [stretched, each segment, or given](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/Context-OutputStripQuad.md#L15) | by an event | – |
| Niagara's [ribbons](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraRibbonRendererProperties?application_version=5.6) | particles | [screen, or a vector of each](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraRibbonFacingMode?application_version=5.6) | [stretched or tiled, by segment or length](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraRibbonUVDistributionMode?application_version=5.6) | by an id | – |
| Godot's [`Trail3D`](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/Trail3D.xml) | a least distance, and a time **or** a length | view, or the node's own | stretched, tiled, and tiled but pinned | – | fades |
| Godot's particle trails | a fixed count of sections, 0.3 s | a flat or a crossed mesh, or a tube | of the mesh | all | with the particle |
| `bevy_hanabi` | particles | – | – | by an id | – |
| three.quarks | [one a frame](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/quarks.core/src/Particle.ts#L360-L371) | view | – | yes | shrinks by one a frame |
| drei's [`Trail`](https://github.com/pmndrs/drei/blob/cde4f6aedb2a8a2cc22ea6b6b5209ce4dca3d823/src/core/Trail.tsx) | one a frame | view | – | – | – |

What goes wrong:

- **Length by frames.** three.quarks' trail of 100 points is 1.7 s at 60 frames a second and 0.7 s at 144, by arithmetic. So is drei's.
- **A line across the world** when the thing is put elsewhere, [an old question](https://discussions.unity.com/t/teleporting-trail-renderer/117457) in Unity, answered by [`Clear()`](https://docs.unity3d.com/6000.3/Documentation/ScriptReference/TrailRenderer.Clear.html) after the move. Turning it off and on did not do for some. Godot has `clear()`, and [a wish](https://github.com/godotengine/godot-proposals/issues/15436) to move a trail whole.
- **Gaps at bends,** where each piece is a quad of its own: [`bevy_hanabi`](https://github.com/djeedai/bevy_hanabi/issues/332). Neighbours must share their two vertices.
- **Cost of many:** three.quarks' trails [on a headset](https://github.com/Alchemist0823/three.quarks/issues/75), built on the CPU each frame.
- **One trail only.** When Godot's starts again, the old one is cleared, so a sword swung twice fast loses its first arc. **Proposal:** a break, a point that is not joined to the next, lets one trail hold several.
- Few smooth a fast curve. Niagara [splits segments by angle, with a tension](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraRibbonRendererProperties?application_version=5.6). The rest rely on a short least distance, which cannot help where the thing moves far in one frame.

### Godot's `Trail3D`

[About 200 lines](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/trail_3d.cpp#L671-L887), new in 4.8. Its defaults: 0.2 s, or 5 m, width 0.3, a point each 0.2 m.

1. Point 0 is always where the thing is now. So the trail never lags behind.
2. When point 0 is further than the least distance from point 1, [a point is put in at 1](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/trail_3d.cpp#L777-L793), with its time and the speed there.
3. The direction at a point that turns to the camera is [between its neighbours](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/trail_3d.cpp#L789-L791), `normalize(p[i−1] − p[i+1])`. For one that stands as the node does it is the node's own.
4. Points older than the time are dropped. **The last one is not cut off but [slides towards the next](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/trail_3d.cpp#L845-L864)** at the speed the thing had there, so the tail draws in smoothly. By length, the last section is [shortened](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/trail_3d.cpp#L802-L828).
5. [Three vertices across](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/trail_3d.cpp#L616-L626), four triangles a section. **Inferred:** with two, a texture on a trail that narrows is bent along the diagonal.
6. Width and colour are by the place along the trail, 0 at the head.

**UVs:** stretched, `u = d / length · k`, or tiled, `u = d · k`, with `d` from the head. Tiled so, the pattern runs along with the head. [Pinned](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/3d/trail_3d.cpp#L577-L590), the way travelled so far is added, and the pattern stays where it was laid, as tyre marks must.

### For cog, a proposal

- A trail's points are in a ring: place, time, side or up, and the way travelled so far. For a blade with two ends, a point holds both ends, and the camera is not asked at all. Unity and Godot make a sword from the object's own axis and a width, which comes to the same.
- **On the GPU,** one storage buffer for all trails, a record for each point, widened in the vertex shader by its index. three.quarks [does so on WebGPU](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/README.md#L136), 48 bytes a point. 1000 trails of 20 points are 960 kB a frame. Only new points need to be written if age is reckoned in the shader from the time now; the head and the tail move each frame.

```
p0, p, p1   = the point before, this one, the next
tangent     = normalize(p0 - p1)                       // at an end, of the one section there is
side        = normalize(cross(tangent, camera - p))
vertex      = p + side * width(s) * 0.5 * corner       // corner: -1, 0, 1
s           = clamp((now - time) / kept, 0, 1)         // along the trail, by age
```

- By age, the width and the colour fade even while the thing stands still, which is what one expects. Godot's goes by distance.
- Where the trail runs at the camera, `cross` is nothing: take the side of the point before. Two points at one place give no tangent: do not keep the second.
- A corner sharper than about 90° folds over itself. Widening by `1 / cos(half the angle)`, held to 2, hides it in lines; three.quarks has [that code written and turned off](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/three.quarks/src/shaders/trail_vert.glsl.ts). Where it must be right, break the trail there.
- **Teleport:** a step longer than a setting starts a new piece, and a call does so outright. The same rule and the same call as for the emitter.
- **The entity destroyed:** the trail has to be held by the module and not by the entity, as its particles are. It fades in its own time, then goes. Unity's "die with particles" is a choice; fading is right.
- **On a particle, with prewarm:** the steps of prewarm are the trail's steps too, so points must be kept by the emitter's time and not by the scene's.
- **Fast curves:** the emitter's spread gives a hint. A curve through the last four points, cut by angle, could be tried in the prototype.

## 10. Soft edges, and sprites stretched along their flight

### Soft edges

| | Where it is set | Default | Depth from |
|---|---|---|---|
| [URP](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Shaders/Particles/Particles.hlsl#L104-L122) | the material, near and far | off; 0 to 1 | a copy, or the depth itself on tiles |
| VFX Graph | [the output](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/Context-OutputSharedSettings.md#L25) | off | the camera's depth texture |
| Unreal | [`DepthFade`](https://dev.epicgames.com/documentation/en-us/unreal-engine/depth-material-expressions-in-unreal-engine), a node in a material | – | scene depth |
| Godot | [`proximity_fade`](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/doc/classes/BaseMaterial3D.xml#L337-L340) of any material | off, 1 m | depth texture |
| three.js | [`softParticles()`](https://github.com/mrdoob/three.js/blob/7ef6be65ee29a6abf82e21016c558d14357f61ec/examples/jsm/tsl/utils/SoftParticles.js#L42-L53), June 2026 | 1 | depth as it was before the see-through things |
| three.quarks | [an option](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/three.quarks/src/shaders/chunks/soft_fragment.glsl.ts) | off | a pass of the game's own |

All are the same formula. `own` and `behind` are distances along the camera's axis, in metres, not the depth in the texture:

```
fade = saturate((behind - own - near) / distance)
```

Godot takes [a smoothstep](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/resources/material.cpp#L1838-L1849) of it, three.js [a curve of contrast 2](https://github.com/mrdoob/three.js/blob/7ef6be65ee29a6abf82e21016c558d14357f61ec/examples/jsm/tsl/utils/SoftParticles.js#L19-L27), by NVIDIA's old paper. Both hide that a straight fade begins with a visible line.

**What goes wrong:**

- **Multiplying the wrong thing.** URP has [three ways](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Shaders/Particles/Particles.hlsl#L47-L61): all of a premultiplied colour, alpha alone for plain blending, and towards white for a colour that multiplies. three.quarks multiplies [all four](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/packages/three.quarks/src/shaders/chunks/soft_fragment.glsl.ts#L19) always. **Inferred:** with plain blending that fades twice and darkens the edge.
- **Orthographic cameras.** Depth is a straight line there and not a curve, and needs a branch of its own, as URP has. Unity's tracker holds several reports of effects drawn behind everything with soft edges and an orthographic camera (**second-hand**: the pages have moved and I read only a search engine's summary of them).
- **No depth, no particles.** In URP with its depth texture off and soft edges on, effects vanish, says the same summary. cog should make the depth when a material asks, and say so where it cannot.
- **See-through things are not in the depth.** Smoke against glass stays hard everywhere. No cure seen.
- **Cost on phones.** three.quarks turns it off there, since it ["forces a depth resolve and a render-pass split"](https://github.com/Alchemist0823/three.quarks/blob/9d0445c5949c7da570f412ad7007efecd0357886/README.md#L120). URP has a way to read the depth [from the tile](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Shaders/Particles/Particles.hlsl#L87-L102) with no copy. WebGPU has none that I know of, **not confirmed**.
- **Several samples:** URP reads [sample 0, "sufficient for the fade"](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Shaders/Particles/Particles.hlsl#L96-L98). One sample cannot be right on the rim of a thing in front, where a thin line may show. Nobody seems to mind.
- **Thin smoke near the ground:** a distance as large as the sprite fades all of it. The distance should be less than the sprite's half. **Inferred.**

**Close to the camera.** A sprite the camera flies through fills the screen and then is gone at once. URP has [a camera fade](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.universal/Shaders/Particles/Particles.hlsl#L143-L148), `saturate((own − near) / width)`, apart from the soft one. Godot has [`distance_fade`](https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/scene/resources/material.cpp#L1879-L1882). Unity's renderer also [holds a particle's size on the screen](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Editor/Modules/ParticleSystemEditor/Managed/ParticleSystemModules/RendererModuleUI.cs#L128) to a share of it, which saves fill too. **Proposal:** the camera fade, a var, off at 0. It needs no depth.

### Facing the camera

- Two ways: **parallel to the picture's plane**, all sprites alike, or **each towards the camera's place**. VFX Graph's docs say what differs: the second looks [the same even at the screen's edge](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.visualeffectgraph/Documentation~/Block-Orient.md#L17-L19). Niagara has [both, and a blend by distance](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraSpriteFacingMode?application_version=5.6).
- Looking straight down at sprites that turn about the upright only, they are seen edge on. Smoke wants the full turn, cog's `FACE_CAMERA_FULLY`.
- Lit smoke: Unity bends normals [from flat to a ball](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysRendererModule.html), so a flat card is lit as if it were round.

### The stretched sprite

Three ways:

| | The axis | Flying at the camera |
|---|---|---|
| Unity's [Stretched Billboard](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysRendererModule.html), three.quarks | velocity; length by size, by speed, and by the camera's own speed | gets thin |
| The same, [freeform](https://github.com/Unity-Technologies/UnityCsReference/blob/0b5e4793185fd48e2c5971e0975df8005981fd96/Editor/Modules/ParticleSystemEditor/Managed/ParticleSystemModules/RendererModuleUI.cs#L132) | the same | "particles don't get thin when viewed head-on" |
| [Niagara](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraSpriteAlignment?application_version=5.6), [`bevy_hanabi`](https://github.com/djeedai/bevy_hanabi/blob/e5d32795d0c1f70c5730661ddf79cb53d3ce3b6d/src/modifier/output.rs#L664-L670), Godot | the sprite's up is the velocity; length is its own scale | gets short |

- In Niagara, aligning to velocity [turns facing off](https://forums.unrealengine.com/t/issue-where-niagaras-velocity-aligned-setting-disables-face-camera/2883148), which a user took for a fault in December 2026, since a particle that flies at the camera "looks squashed".
- A speed near zero gives no direction. A spark must not turn about as it lands: keep the last one.
- **A length of 0 for a still particle** hides it in Unity, whose [length scale of 0](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysRendererModule.html) "makes the particles disappear". Length is at least the width.
- Defold's "stretch with velocity" [multiplies the scale by the speed](https://github.com/defold/defold/blob/2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d/engine/particle/src/particle.cpp#L1759-L1763) with a hidden number in it, 1/120.

**Proposal,** in the vertex shader, from the entity alone. `a` is the entity's long axis, a unit vector, `L` and `w` its length and width by its scale, `c` its middle, and `corner` from −0.5 to 0.5:

```
v    = normalize(camera - c)              // orthographic: the camera's backward axis
p    = a - v * dot(a, v)                  // the axis as the camera sees it
s    = length(p)                          // 1 across the view, 0 straight at it
dir  = s > 0.001 ? p / s : camera_up      // camera_up made square to v
side = cross(dir, v)
len  = max(w, L * s)                      // never shorter than wide
vertex = c + side * corner.x * w + dir * corner.y * len
```

- Straight at the camera it is a round dot as wide as the spark, which is what a spark looks like.
- It lies flat to the camera, so it has no depth of its own along the flight. For a beam that pierces a wall take `side = normalize(cross(a, v))` with `a * L` as it is, which is right in depth and shrinks to nothing head on. That is the same feature with one line changed, if anyone asks.
- Length by speed is the life function's: `L = size + speed · k`, where `k` is the shutter time, about 1/60 to 1/30 s.
- Bounds: a ball of half the larger of `L` and `w` about the middle holds it in any view.

## What users trip over, in short

| Trouble | Where | What answers it in cog |
|---|---|---|
| Smoke vanishes with the rocket | Unity, Unreal | living on, by default |
| A short layer removes the long one | Unity | "over" counts every layer |
| Clumps behind a fast thing | Godot, Defold, hanabi, three.quarks | births along the way |
| A streak across the world after a teleport | Unity's trails, Godot | a limit of speed, and a call |
| A hitch at the start | Niagara, Godot | prewarm no longer than a lifetime |
| An effect blinks out at the screen's edge | Godot, Unity's bounds | bounds are the particle's own |
| Nobody knows when it is over | Godot before 4.2 | a setting that removes it |
| A change of the count starts it again | Godot | nothing kept by count |
| A trail's length changes with the frame rate | three.quarks, drei | points by distance, dropped by age |
| Soft edges fail with an orthographic camera | Unity | its own branch, and a test |
| A first burst that gives nothing | [`bevy_hanabi`](https://github.com/djeedai/bevy_hanabi/issues/319) | a burst at time 0 is fired in the first step: a test |
| The emitter's turn is ignored | [`bevy_hanabi`](https://github.com/djeedai/bevy_hanabi/issues/375) | the start place has a rotation |

## Questions left for the owner

1. Is the lifetime a range on the emitter, or the spawn function's alone with prewarm in seconds?
2. Do particles live on by default when the emitter goes? I propose yes.
3. Is each particle's own time step in the life function's arrays, for births along the way? Without it newborns are off by up to an update, and the stream of a fast emitter shows a beat.
4. Does the setting that removes a finished effect look at the emitters below it? I propose yes.
5. Is a glow of magic an effect of the library, or only an example?

## Sources

Code, each at the commit I read:

- Godot, master after 4.8, `b729a56c899680fdc5093270d727c5c8f31479a9`, MIT; its docs, `4b5219c85ad279a3d6a86a7ba95b308c9f686c93`; its demos, `64e8cd6dd1495acf1dfa1461d632b9b18abeab0e`.
- Defold, `2a6c08bb41bef6eaf0d8bb8f7cd4525e134b0d1d`, the Defold License; its docs, `9d9066aabe70946a42723a7d2ebe6c97295adeb0`; its examples, `9eedd35d3ce0ae01d6d89642247ea28c8d8b1ba2`.
- `bevy_hanabi` 0.20, `e5d32795d0c1f70c5730661ddf79cb53d3ce3b6d`, MIT or Apache 2.0.
- PixiJS' particle emitter, `0fffdd9d18cabd99e5ee1d5dc94136613d5fcb04`, MIT. It is [not ported to PixiJS 8](https://github.com/pixijs-userland/particle-emitter/issues/211) (+19).
- three.quarks 0.18.0, `9d0445c5949c7da570f412ad7007efecd0357886`, MIT.
- drei, `cde4f6aedb2a8a2cc22ea6b6b5209ce4dca3d823`, MIT.
- three.js, `7ef6be65ee29a6abf82e21016c558d14357f61ec`, MIT.
- Unity Graphics, with URP and VFX Graph, `09e812d2cbd497aa507fe67c07319cd9e384388c`, Unity Companion Licence.
- Unity's C# reference, `0b5e4793185fd48e2c5971e0975df8005981fd96`. To read only: no code may be taken.
- Unity's manual 6000.3. Unreal's docs 5.9, and its Python reference 5.6.

Code may be taken, with its notice, from Godot, PixiJS' emitter, three.quarks, drei, three.js and `bevy_hanabi`. Nothing was copied here but short formulas.

## Not confirmed

- **Unity's particle system inside:** whether births by rate and by distance are spread within a frame, the step of its prewarm, and what it does with a long frame. Its C++ is closed and its docs do not say.
- **Unity's default space,** local, is from memory.
- **Unity at the most alive:** its editor and its manual contradict each other. I believe the editor.
- **Niagara's** own code, and what it does at a full buffer. Its list of templates: I know of the fountain and the sprite burst from its guides alone.
- **Unity's tracker** on soft edges: the pages have moved. Known from a search engine's summary.
- **The lists of effects** in Unity's Particle Pack and in Cartoon FX: only their shop pages. Epic's list of free Niagara effects refused to load.
- **Trails in 2D,** their order among sprites: nothing read.
- **Sprites with 9-slice, and texts, that turn to the camera:** no engine I read speaks of them.
- **Entities as particles:** none of these engines makes a particle an object of its own, so none of them says what that costs or where it hurts. That is [the other ticket's](https://github.com/dvoyni/cog/issues/2559) to measure.
- **The formulas** under "proposal" are mine and not run. PixiJS' and Godot's are theirs.
