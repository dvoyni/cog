// Package mux keeps a game's true state apart from what is shown of it: the
// model jumps to each new state at once, and timed overrides make what is
// drawn catch up.
//
// A model is a plain struct of the game's data, registered with RegisterModel
// from the Init of a plugin listed after mux's. Each registered model is
// installed as the resource *M, beside its Timeline[M, D] and its
// Tasks[M, D]. D, an [N]int64 the game declares, is the model's depth:
//
//	type GameDepth [12]int64
//
//	mux.RegisterModel[Game, GameDepth](configurator)
//
// A Path names one property of a model through its struct fields, arrays,
// slices and maps, compiled once by MakePath, by reflection. Each [] in it is
// a hole, which every read and override fills with an int64, and a literal
// index leaves none; a path with its holes filled is an address. Get reads
// the model's own value at an address, allocating nothing, or answers false
// for an index outside its array or slice, or a key its map lacks. The game
// moves no element of a slice while an override addresses it, freeing
// elements rather than closing the gaps:
//
//	position := mux.MakePath[Game, Vec2](configurator, "Squads[].Members[].Position")
//	value, ok := position.Get(model.Get(), squad, member)
//
// A map's integer key is its own hole. Any other key is interned in the
// model's timeline by the update that adds its element, and a view looks its
// index up without writing:
//
//	health := mux.MakePath[Game, int32](configurator, "UnitsByName[].Health")
//
//	// An update adds a unit, and interns its name:
//	model.Get().UnitsByName["ada"] = Unit{Health: 30}
//	mux.ElevateTimeline(timeline).Intern(UnitName("ada"))
//
//	// A view looks the name's index up, and reads through it:
//	ada, found := timeline.Get().Index(UnitName("ada"))
//	value, ok := health.Get(model.Get(), ada)
//
// A view reads the timeline under kernel.Read[mux.Timeline[M, D]], and a job
// holding kernel.Write[mux.Timeline[M, D]] reaches its writing side through
// ElevateTimeline. An update changes the model at once, and tweens the
// property it changed from the value shown to the model's new one:
//
//	zoom := mux.MakePath[Game, float32](configurator, "Camera.Zoom")
//
//	model.Get().Camera.Zoom = 2
//	writeTimeline := mux.ElevateTimeline(timeline)
//	writeTimeline.Tween(zoom, writeTimeline.Now(), 1, 2, time.Second, mux.EasingLinear)
//
// A view reads each property's current value: the blend of the active
// overrides by weight, or the model's own when none is. Each weighs nothing
// at its start and end, so a tween over a running one takes over with no
// jump:
//
//	shown, ok := timeline.Get().Current(zoom, model.Get())
//
// All walks every element of a path's last hole at once, yielding each
// element's hole and current value, and allocates nothing:
//
//	unitPosition := mux.MakePath[Game, Vec2](configurator, "Units[].Position")
//
//	for unit, position := range timeline.Get().All(unitPosition, model.Get()) {
//		drawUnit(unit, position)
//	}
//
// A hold keeps a property at one value over a span. It calls no
// interpolator to make its value, so it holds a property of any type, such
// as a bool, where overlapping overrides show the one that weighs most. End
// answers when an address is next free, so an update can queue after
// whatever plays there, and Cancel removes every override on an address:
//
//	unitVisible := mux.MakePath[Game, bool](configurator, "Units[].Visible")
//
//	// A unit just added stays hidden for a second, until its entrance:
//	writeTimeline.Hold(unitVisible, writeTimeline.Now(), false, time.Second, unit)
//
//	// A unit's next walk queues after the one playing:
//	writeTimeline.Tween(unitPosition, writeTimeline.End(unitPosition, unit), from, to, time.Second, mux.EasingLinear, unit)
//
//	// A unit's plan changed, so nothing of the old one shows:
//	writeTimeline.Cancel(unitPosition, unit)
//
// A Sequence, which MakeSequence starts, works out the starts of what it
// places: its Tween, Hold and Call start after everything placed so far,
// With tweens alongside what was placed last, and Wait leaves a gap. It is
// held on the stack, and places ordinary overrides and callbacks:
//
//	unitFacing := mux.MakePath[Game, float32](configurator, "Units[].Facing")
//	unitLunge := mux.MakePath[Game, float32](configurator, "Units[].Lunge")
//
//	// A unit walks, turning as it sets off, waits, and attacks:
//	sequence := writeTimeline.MakeSequence(writeTimeline.End(unitPosition, unit))
//	sequence.Tween(unitPosition, from, to, time.Second, mux.EasingQuadOut, unit)
//	sequence.With(unitFacing, fromFacing, toFacing, 300*time.Millisecond, mux.EasingLinear, unit)
//	sequence.Wait(100 * time.Millisecond)
//	sequence.Tween(unitLunge, 0, 1, 400*time.Millisecond, mux.EasingLinear, unit)
//
// A callback is a function the timeline calls once, at a moment of its own,
// given the model and the timeline's writing side. A unit that dies stays in
// the model, marked dead, while its fade plays, and a callback purges it when
// the fade ends:
//
//	unitOpacity := mux.MakePath[Game, float32](configurator, "Units[].Opacity")
//
//	model.Get().Units[unit] = Unit{Dead: true}
//	writeTimeline.Tween(unitOpacity, writeTimeline.Now(), 1, 0, time.Second, mux.EasingLinear, unit)
//	purge := writeTimeline.Call(writeTimeline.End(unitOpacity, unit), func(game *Game, _ mux.WriteTimeline[Game, GameDepth]) {
//		game.FreeUnits = append(game.FreeUnits, unit)
//	})
//
// Step calls the callbacks that came due after sampling, in time order, and
// CancelCall(purge) drops one still to come.
//
// Step locks only the model and the timeline, so a callback that plays a
// sound or starts the AI's search raises a cue, a pointer-free value of the
// game's, and a job the game orders after Step reads it with Cues, each cue
// with when it was due, and acts on it under its own locks, in the same
// frame and in the order raised:
//
//	timeline.Raise(HitSound{Unit: unit}) // in the callback
//
//	for due := range timeline.Get().Cues[HitSound]() { // in the job after Step
//		if timeline.Get().Now()-due < 100*time.Millisecond {
//			queue.Get().Play("sounds/hit.ogg", 0, sfx.VoiceOptions{})
//		}
//	}
//
// A tween eases by an Easing, a curve named by its number: EasingLinear or
// one of Robert Penner's curves mux registers below 256, or a game's own,
// registered from 256 with RegisterEasing. It moves through the interpolator
// of its property's type: every float and integer kind has one built in, and
// a game registers one for its own types with RegisterInterpolator:
//
//	mux.RegisterInterpolator(configurator, func(a, b Vec2, t float32, ease func(a, b, t float32) float32) Vec2 {
//		return Vec2{X: ease(a.X, b.X, t), Y: ease(a.Y, b.Y, t)}
//	})
//
// An integer tween rounds to whole values, so a health bar over an int32
// health would drop a point at a time. A projection shows a property in a
// type other than its own: Path.Project answers a path to it whose values
// are a function's of the property's, with overrides of its own, which
// tween through that type's interpolator. Its Get answers the function of
// the model's own value, so a hit drains the bar from the value shown to
// the new health's:
//
//	unitHealthBar := mux.MakePath[Game, int32](configurator, "Units[].Health").Project(configurator, func(health int32) float32 { return float32(health) })
//
//	from, _ := timeline.Get().Current(unitHealthBar, model.Get(), unit)
//	model.Get().Units[unit].Health -= damage
//	to, _ := unitHealthBar.Get(model.Get(), unit)
//	writeTimeline.Tween(unitHealthBar, writeTimeline.Now(), from, to, time.Second, mux.EasingQuadOut, unit)
//
// OverrideState tells a view whether an override shows at an address now,
// is still to start, or is absent, apart from the value shown:
//
//	if timeline.Get().OverrideState(unitHealthBar, unit) == mux.OverrideStateActive {
//		drawHitFlash(unit)
//	}
//
// IsIdle tells whether nothing plays on a timeline or is still to come, so a
// game takes input only once a move has been shown, and LastEnd answers when
// everything scheduled has finished, where the next move's sequence queues:
//
//	if !timeline.Get().IsIdle() {
//		return kernel.NoResult{} // the player's move is still being shown
//	}
//
//	aiMove := writeTimeline.MakeSequence(writeTimeline.LastEnd())
//
// The timeline's time is its own: only its Step task moves it, by the delta
// it is given times the timeline's speed, and Skip, so it depends on nothing
// but the deltas and the controls applied, whatever the clock. Step samples every active override at the new time, which Current
// then reads, and then calls the callbacks that came due. The game schedules
// Step once per rendered frame, before its views. Each timeline is paused,
// sped up and skipped on its own, so the game's stops behind a menu while the
// menu's plays:
//
//	timeline.Pause()
//	// ...
//	timeline.Resume()
//	timeline.SetSpeed(4) // the AI's turn
//	timeline.Skip()      // "skip animations"
//
// See docs/specs/mux.md.
package mux
