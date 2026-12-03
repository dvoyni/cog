# mux

`github.com/dvoyni/cog/plugins/mux` keeps a game's true state apart from what
is shown of it: the model jumps to each new state at once, and timed overrides
make what is drawn catch up. It depends on nothing but the standard library
and the [kernel](../../kernel).

## Shape

- **`Plugin`**, from `NewPlugin()`, is mux. It is built empty: the plugins
  that use a model register it and its paths in their `Init`.
- A **model** is a plain Go struct of the game's, with no mux types in it,
  registered with `RegisterModel[M, D](configurator)`. `D` is its depth, an
  `[N]int64` the game declares: `type GameDepth [12]int64`. A kernel holds
  any number of models, such as the menu's and the game's.
- A **path**, `MakePath[M, T](configurator, "Squads[].Members[2].Position")`,
  names one property through the model's struct fields, arrays, slices and
  maps, in any order. Each `[]` is a **hole**, which every read and override
  fills with an `int64`; a literal index leaves none. A path is compiled
  once, by reflection, and `path.Get(model, holes...)` reads the model's own
  value through it, allocating nothing, or answers `false` for an index
  outside its array or slice, or a key its map lacks. A path holds no more
  holes than the model's depth.
- A path keeps no pointer into the model, so it reads a slice the model
  moved to a new array, a map the model replaced, and a copy of the model. A
  hole picks a slice's element by its index, so the game moves no element of
  a slice while an override addresses it: it frees elements into a free
  list, or marks them dead, rather than closing the gaps.
- A map may be keyed by any comparable type, with nothing registered for it.
  An integer key is its own hole. Any other key is **interned** in the
  model's timeline by an update, `writeTimeline.Intern(key)`, which answers
  its index, the hole that reaches its element; a view looks the index up
  with `timeline.Index(key)`, which writes nothing. Indices live one run, so
  a game interns every key again after loading.
- A map step reads its map through the runtime's own access that a typed
  lookup of the same map takes, reached through `//go:linkname`:
  `runtime.mapaccess2_fast32` or `runtime.mapaccess2_fast64` for keys that
  compare as 4 or 8 bytes of plain memory, `runtime.mapaccess2_faststr` for
  keys that compare as a string, where the map's elements are 128 bytes or
  less, and `reflect.mapaccess` for every other map. The runtime pledges
  each one's signature unchanged: "Do not remove or change the type
  signature. See go.dev/issue/67401." A map step reads a map type's runtime
  descriptor out of its `reflect.Type`, and `All` walks a map through a
  `reflect.MapIter`, reading each entry's key and element in place out of
  its layout. All three lie outside Go's compatibility promise. Tests hold
  every map step to a typed lookup over the same map, and `All` to each
  map's entries, so a change in any fails them.
- **`Timeline[M, D]`** is the reading side of the model's timeline, and
  **`WriteTimeline[M, D]`**, from `ElevateTimeline`, its writing side. Both
  answer `Now`, the timeline's own time.
- An update changes the model and schedules a **tween** on the writing side,
  `Tween(path, start, from, to, length, easing, holes...)`, at an absolute
  start on the timeline's clock. A view reads `Current(path, model, holes...)`
  on the reading side: the blend of the overrides active at that address, or
  the model's own when none is. Each address of a path is tweened on its own.
  `All(path, model, fixedHoles...)` walks every element of a path's last
  hole at once, the holes before it fixed, yielding each element's hole and
  current value: an array or a slice in index order, a map in Go's map
  order. Ranging over it allocates nothing.
- Overrides that overlap at one address **blend by weight**: each weighs
  nothing at its start and end and fully at its midpoint, and the current
  value is their weighted average, through the type's interpolator, so a new
  tween over a running one takes over with no jump. A type with no
  interpolator shows the override that weighs most.
- A **hold**, `Hold(path, start, value, length, holes...)`, keeps a
  property's current value at one value over its span. It calls no
  interpolator to make its value, so it holds a property of any type, such as
  a `bool` or a struct. `End(path, holes...)` answers when an address is next
  free: the end of its last override, or `Now`. An update that starts its
  overrides there queues them after whatever plays. `Cancel(path, holes...)`
  removes every override on an address, running or yet to start, and its
  current value is the model's own from the next `Step`.
- A **sequence**, `MakeSequence(start)`, places overrides and callbacks
  without their starts, which it works out: its `Tween`, `Hold` and `Call`
  start after everything placed so far, `With` tweens alongside what was
  placed last, and `Wait(length)` leaves a gap. It is a builder held on the
  stack, and what it places are ordinary overrides and callbacks, so a unit
  walks, turns as it sets off, waits and attacks with no start worked out by
  hand. A sequence started at `End(path, holes...)` queues after whatever
  plays on an address.
- A **callback**, `Call(start, function)`, is a function the timeline calls
  once at a moment of its own, given the model and the timeline's writing
  side, such as purging a dead unit when its fade ends: a removed unit stays
  in the model, marked dead by the game's own flag, while its fade plays.
  `Step` calls the callbacks that came due after sampling, in time order,
  those that start together in the order scheduled. `Call` answers an index,
  which `CancelCall(index)` takes to drop a callback still to come; once its
  callback is called or cancelled, the index is free for the next `Call`. The
  timeline keeps each function in a cache, so it stays plain data, and
  callbacks are not saved with it.
- A **cue**, `Raise(cue)` on the writing side, is how a callback reaches
  beyond the model and the timeline, the only locks `Step` holds: a sound
  on a beat of the narration, or the AI's search once the player's move has
  played. A cue is a pointer-free value of the game's; a callback's is due
  at its start, an update's at `Now`. A job the game orders after `Step`
  reads the cues of a type with `Cues[C]()`, on either side, each with when
  it was due, in the order raised, and acts on them under its own locks, in
  the same frame:

  ```go
  writeTimeline.Call(hitAt, func(_ *Game, timeline mux.WriteTimeline[Game, GameDepth]) {
  	timeline.Raise(HitSound{Unit: unit})
  })

  // Scheduled after Step, in the same handler: ex.Schedule(p.playCues, kernel.NoArg{}, step.Handle()).
  func (p *gamePlugin) playCues(k *kernel.Kernel, _ kernel.NoArg, timeline kernel.Read[mux.Timeline[Game, GameDepth]], queue kernel.Write[sfx.Queue]) kernel.NoResult {
  	for due := range timeline.Get().Cues[HitSound]() {
  		if timeline.Get().Now()-due < 100*time.Millisecond { // not a hit Skip passed
  			queue.Get().Play("sounds/hit.ogg", 0, sfx.VoiceOptions{})
  		}
  	}
  	for _, cue := range timeline.Get().Cues[SearchStart]() {
  		k.Publish(cue) // the AI's plugin subscribes
  	}
  	return kernel.NoResult{}
  }
  ```

  After a `Step`, `Cues` answers what was raised since the `Step` before it
  ended, and after the next, no longer.
- A timeline's **time controls** are its own: `Pause()` holds its time,
  whatever `Step`'s delta, while the menu's timeline plays on; `Resume()`
  lets it go on; `SetSpeed(f)` multiplies each delta by `f`, so an AI's turn
  plays four times faster. `Skip()` moves `Now` to the end of the last
  override, and the next `Step` shows every override finished and calls each
  callback skipped, in time order.
- An **interpolator** eases two values of a type, component by component.
  Every float and integer kind has one built in, named types of those kinds
  included. A game registers one for its own value types, such as a vector,
  with `RegisterInterpolator[T](configurator, function)`; for a named type,
  such as an angle taking the shortest arc, it replaces the built-in one for
  that type alone.
- A **projection** shows a property in a type other than its own. An
  integer tween rounds, so a health bar over `Health int32` would drop a
  point at a time; projected into a `float32`, it drains smoothly:

  ```go
  unitHealthBar := mux.MakePath[Game, int32](configurator, "Units[].Health").
  	Project(configurator, func(health int32) float32 { return float32(health) })

  // A hit takes a unit from 3 to 2, and its bar shows 2.75, 2.5, 2.25, 2.
  from, _ := timeline.Get().Current(unitHealthBar, model.Get(), unit)
  model.Get().Units[unit].Health = 2
  to, _ := unitHealthBar.Get(model.Get(), unit)
  writeTimeline.Tween(unitHealthBar, writeTimeline.Now(), from, to, time.Second, mux.EasingLinear, unit)
  ```

  `Path.Project` answers an ordinary path, which every read and override
  takes: its `Get` answers the function of the model's own value, and it
  tweens through its own type's interpolator, so an enum owner projected
  into a colour crossfades. Its overrides show through it alone, never
  blending with those on the property's path, so it overlaps any path.
- **`OverrideState(path, holes...)`**, on the reading side, answers whether
  an override shows at an address: `OverrideStateActive` where the last
  `Step` sampled one, `OverrideStatePending` where one there has not
  started or not been sampled yet, and `OverrideStateAbsent` otherwise,
  whether or not the hole reaches a property.
- **`IsIdle()` and `LastEnd()`**, on both sides, tell when a move's
  narration is over. `IsIdle` answers whether nothing plays on the timeline
  or is still to come: no callback waits, no override ends after `Now`, and
  the last `Step` sampled none. A game takes input only then:

  ```go
  func (p *gamePlugin) acceptInput(k *kernel.Kernel, _ kernel.NoArg, timeline kernel.Read[mux.Timeline[Game, GameDepth]]) kernel.NoResult {
  	if !timeline.Get().IsIdle() {
  		return kernel.NoResult{} // the player's move is still being shown
  	}
  	// ... read the player's input and publish their order.
  	return kernel.NoResult{}
  }
  ```

  `LastEnd` answers when everything scheduled has finished: the end of the
  last override or the start of the last callback to come, or `Now`. A
  sequence started there, `MakeSequence(writeTimeline.LastEnd())`, queues
  behind it all, as the AI's move behind the player's. What a callback
  schedules counts once it is called.
- An **easing** is a curve named by its number, an `Easing`, so a tween
  stores only the number. mux registers `EasingLinear`, the zero `Easing`,
  and Robert Penner's curves, from `EasingQuadIn` to `EasingBounceInOut`,
  under numbers below 256. A game registers its own from 256, in any order,
  with `RegisterEasing(configurator, easing, function)`.
- **`Tasks[M, D]`** holds `Step`, which advances the timeline's time by the
  delta it is given times its speed, unless it is paused, samples every
  active override at the new time for `Current` to read, and then calls the
  callbacks that came due.

## Kernel surface

- **Resources it installs:** a private registry, holding the kernel's
  easings and interpolators, and for each model a later plugin registers
  with `RegisterModel[M, D]`:
  - `*M`, the model: updates and `Step` write it, views and the AI read it;
  - `Timeline[M, D]`, its timeline: views read it, and updates reach its
    writing side with `ElevateTimeline` under its write lock;
  - `Tasks[M, D]`, read with `configurator.Resource[mux.Tasks[M, D]]()`,
    holding `Step`, which holds the write locks on `*M` and
    `Timeline[M, D]`. mux schedules it nowhere: the game schedules it once
    per rendered frame, with the frame's delta, before its views.
- **Resources it reads from other plugins:** none.
- **Events it publishes:** none.
- **Events it subscribes to:** none, so it has no `Handlers`.
- **Sockets it declares:** none.
- **Sockets it binds:** none.

A plugin that registers a model is listed after mux.

See [docs/README.md](docs/README.md) for the guide, a game wired end to
end, [docs/specs/mux.md](docs/specs/mux.md) for the design mux is built to,
its costs per element in its *Performance* section, and
[CONTEXT.md](CONTEXT.md) for its language.
