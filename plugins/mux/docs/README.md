# mux guide

How to use `github.com/dvoyni/cog/plugins/mux`, with examples: a game wired end to
end, from the model it registers to the views that draw it. For the reasons
behind each choice, see [the design](specs/mux.md); its language is
[CONTEXT.md](../CONTEXT.md). It assumes the
[kernel guide](../../../kernel/docs/README.md), and the
[gfx guide](../../gfx/docs/README.md) for the render beat.

- [Concepts](#concepts)
- [Registering a model](#registering-a-model)
- [Stepping on the render beat](#stepping-on-the-render-beat)
- [Updates](#updates)
- [Views and the AI](#views-and-the-ai)
- [Projections](#projections)
- [Removal and appearance](#removal-and-appearance)
- [Keys](#keys)
- [Time](#time)
- [Idle and the last end](#idle-and-the-last-end)
- [Cues](#cues)
- [Performance](#performance)

## Concepts

```
Kernel
  ├─ mux plugin ── the registry RegisterModel finds
  └─ model Game
       ├─ *Game                       ── a resource: the true state
       ├─ Timeline[Game, GameDepth]   ── a resource: overrides, sample, time
       └─ Tasks[Game, GameDepth]      ── Step, which the game schedules
```

| Term | What it is |
|---|---|
| model | A plain struct of the game's data, with no mux types in it. Updates change it at once. |
| path | `MakePath[M, T](c, "Units[].Position")`: one property, compiled once. Each `[]` is a hole. |
| projection | `path.Project(c, function)`: a path showing its property in another type, with overrides of its own. |
| override | A **tween** from one value to another, or a **hold** of one value, over a span of the timeline's time. |
| current value | What a view draws: the blend of the overrides active at an address, or the model's own value. |
| `Step` | Advances the timeline's time, samples every active override, and calls the callbacks that came due. |
| callback | A function the timeline calls once at a moment of its own, given the model and the writing side. |
| idle | `IsIdle()`: nothing plays on the timeline or is still to come, no override and no callback. |
| cue | `Raise(cue)`: a pointer-free value a callback raises, which a job after `Step` reads with `Cues` to play a sound or publish an event. |

An **update** changes the model to the new state and schedules overrides
from the state shown to it. A **view** reads current values. The model is
the true state throughout, so the AI, a save or the network reads it while
the animations play.

## Registering a model

The game declares its model, a depth for its holes, and registers both from
the `Init` of a plugin listed after mux. A path is compiled once there, and
may live in the plugin's fields:

```go
// Game is the model: plain data, no logic, no presentation.
type Game struct {
	Units []Unit
	// FreeUnits holds the slots of Units purged, which a new unit takes, so
	// no unit moves while it is overridden.
	FreeUnits []int64
	// Squads is keyed by name, which the timeline interns.
	Squads map[SquadName]Squad
}

type Unit struct {
	Position Vec2
	Opacity  float32
	Health   int32
	Dead     bool
}

type SquadName string

type Squad struct{ Morale float32 }

type Vec2 struct{ X, Y float32 }

// GameDepth holds a path's holes: the game's deepest path has four.
type GameDepth [4]int64

type gamePlugin struct {
	unitPosition  mux.Path[Game, Vec2]
	unitOpacity   mux.Path[Game, float32]
	unitHealthBar mux.Path[Game, float32]
	squadMorale   mux.Path[Game, float32]
	moveUnit      *kernel.Task[MoveOrder, kernel.NoResult]
	hitUnit       *kernel.Task[HitOrder, kernel.NoResult]
	killUnit      *kernel.Task[KillOrder, kernel.NoResult]
	drawUnits     *kernel.Task[gfx.DrawEvent, kernel.NoResult]
	planTurn      *kernel.Task[kernel.NoArg, kernel.NoResult]
}

func (p *gamePlugin) Init(c *kernel.Configurator, config any) error {
	mux.RegisterModel[Game, GameDepth](c)
	mux.RegisterInterpolator(c, func(a, b Vec2, t float32, ease func(a, b, t float32) float32) Vec2 {
		return Vec2{X: ease(a.X, b.X, t), Y: ease(a.Y, b.Y, t)}
	})
	p.unitPosition = mux.MakePath[Game, Vec2](c, "Units[].Position")
	p.unitOpacity = mux.MakePath[Game, float32](c, "Units[].Opacity")
	p.unitHealthBar = mux.MakePath[Game, int32](c, "Units[].Health").Project(c, func(health int32) float32 { return float32(health) })
	p.squadMorale = mux.MakePath[Game, float32](c, "Squads[].Morale")
	p.moveUnit = c.RegisterTask2(p.move)
	p.hitUnit = c.RegisterTask2(p.hit)
	p.killUnit = c.RegisterTask2(p.kill)
	p.drawUnits = c.RegisterTask2(p.draw)
	p.planTurn = c.RegisterTask1(p.plan)
	p.subscribeStep(c)
	return nil
}
```

A path that crosses a pointer or an interface, overlaps another path, has
more holes than the depth, or names a field the model lacks panics here, at
spawn. Floats and integers tween with nothing registered; `Vec2` needs its
interpolator.

## Stepping on the render beat

mux subscribes to nothing: the game steps each timeline once per rendered
frame, by the beat's delta. Its handler of `gfx.RenderEvent` is ordered
before gfx's `Draw` and returns `ex.Join(in, step.Handle())`. gfx schedules
its acquire after that, and `DrawEvent.Ready` is the acquire, so every view
recording on `DrawEvent`, in any plugin, reads the sample `Step` took:

```go
func (p *gamePlugin) subscribeStep(c *kernel.Configurator) {
	tasks, _ := c.Resource[mux.Tasks[Game, GameDepth]]()
	stepGame := tasks.Step
	handlers, _ := c.Resource[gfx.Handlers]()
	stepping := c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat gfx.RenderEvent) (gfx.RenderEvent, kernel.JobHandle) {
		step := ex.Schedule(stepGame, beat.Delta)
		return beat, ex.Join(in, step.Handle())
	})
	c.OrderSubscriptions(stepping, handlers.Draw)
}
```

`Step` holds the write locks on `*Game` and the timeline. `RenderEvent`
beats on while gfx recovers a lost device, so the timeline's time goes on.

## Updates

An update holds the write locks on the model and the timeline. It changes
the model to the new state at once, and tweens the property it changed
from the value shown to the new one. Here a click moves a unit over a
second:

```go
// MoveOrder is an event: pointer-free, as the kernel's events are.
type MoveOrder struct {
	Unit int64
	To   Vec2
}

func (p *gamePlugin) move(k *kernel.Kernel, order MoveOrder, game kernel.Write[*Game], timeline kernel.Write[mux.Timeline[Game, GameDepth]]) kernel.NoResult {
	unit := &game.Get().Units[order.Unit]
	writeTimeline := mux.ElevateTimeline(timeline)
	// The walk starts where the unit is shown, which may be mid-walk, and
	// queues after whatever plays on its position.
	from, _ := timeline.Get().Current(p.unitPosition, game.Get(), order.Unit)
	start := writeTimeline.End(p.unitPosition, order.Unit)
	unit.Position = order.To
	writeTimeline.Tween(p.unitPosition, start, from, order.To, time.Second, mux.EasingQuadInOut, order.Unit)
	return kernel.NoResult{}
}
```

- **The model holds the destination** as soon as the update ends: the AI
  reads it there, mid-walk.
- **Starts are absolute**, on the timeline's own clock: `Now()` for at once,
  `End(path, holes...)` to queue after what plays at an address, or any
  moment to come, so a whole turn is laid out up front.
- **A tween over a running one blends** with it by weight, so a quick second
  order takes over with no jump.
- **A hold**, `Hold(path, start, value, length, holes...)`, keeps a value
  over a span, of any type, such as the old health until the hit lands.
- **A sequence**, `MakeSequence(start)`, works out the starts of what it
  places: `Tween`, `Hold` and `Call` after everything placed so far, `With`
  alongside what was placed last, `Wait` a gap.
- **`Cancel(path, holes...)`** removes every override at an address, and the
  model's own value shows from the next `Step`. It finds them, as `End`
  does, by binary search, so it costs the log of the overrides on the path.
  The overrides scheduled since the last `Step` are searched too while they
  were scheduled in hole order, as an update moving its units in index
  order schedules them; once one was scheduled out of order, they are
  walked until the next `Step`.

## Views and the AI

A view holds the read locks on the model and the timeline, so it cannot
schedule. It reads current values: `Current(path, model, holes...)` for one
address, or `All(path, model, fixedHoles...)` to walk every element of a
path's last hole at once. Ranging over `All` allocates nothing:

```go
func (p *gamePlugin) draw(k *kernel.Kernel, e gfx.DrawEvent, game kernel.Read[*Game], timeline kernel.Read[mux.Timeline[Game, GameDepth]]) kernel.NoResult {
	view := timeline.Get()
	model := game.Get()
	for unit, position := range view.All(p.unitPosition, model) {
		opacity, _ := view.Current(p.unitOpacity, model, unit)
		drawUnit(e, position, opacity)
	}
	return kernel.NoResult{}
}
```

It records on `DrawEvent`, after `e.Ready`, and is joined into the out
dependency, as every recording task is:

```go
c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, e gfx.DrawEvent) (gfx.DrawEvent, kernel.JobHandle) {
	drawn := ex.Schedule(p.drawUnits, e, e.Ready)
	return e, ex.Join(in, drawn.Handle())
})
```

The AI reads the model alone, the true state, never a current value:

```go
func (p *gamePlugin) plan(k *kernel.Kernel, _ kernel.NoArg, game kernel.Read[*Game]) kernel.NoResult {
	for _, unit := range game.Get().Units {
		if !unit.Dead {
			// ... plan from unit.Position, where the unit is headed.
		}
	}
	return kernel.NoResult{}
}
```

Their lock sets:

| Job | Locks |
|---|---|
| update | write `*Game`, write `Timeline` |
| `Step` | write `*Game`, write `Timeline` |
| view | read `*Game`, read `Timeline` |
| AI | read `*Game` |

The AI's read lock shares with the view's, so planning runs alongside the
drawing. It conflicts only with updates and `Step`.

- **One frame, one instant.** Every view reads the sample `Step` took, so no
  two views show a unit at two moments.
- **A quiet path costs the model read.** `Current` on a path with nothing
  sampled reads the model alone.
- **`Get(model, holes...)`** reads the model's own value through a path, and
  answers `false` for a missed hole: a slice index past its end, or a map
  key absent.
- **The model's read lock is a convention.** A view holding `*Game` could
  write through it; the timeline's read side cannot write.

## Projections

A property's current value is of the property's own type, and an integer
tween rounds to whole values, so a health bar over `Health int32` would drop
a point at a time. A **projection** shows the property in another type:
`Project` on its path answers a path whose values are a function's of the
property's, here a `float32`, made in `Init`:

```go
p.unitHealthBar = mux.MakePath[Game, int32](c, "Units[].Health").Project(c, func(health int32) float32 { return float32(health) })
```

It is an ordinary path: an update tweens it and a view reads it as any
other, and its `Get` answers the function of the model's own value. A hit
drops the health in the model at once, and drains the bar from the value
shown to the new health's:

```go
type HitOrder struct {
	Unit   int64
	Damage int32
}

func (p *gamePlugin) hit(k *kernel.Kernel, order HitOrder, game kernel.Write[*Game], timeline kernel.Write[mux.Timeline[Game, GameDepth]]) kernel.NoResult {
	writeTimeline := mux.ElevateTimeline(timeline)
	from, _ := timeline.Get().Current(p.unitHealthBar, game.Get(), order.Unit)
	game.Get().Units[order.Unit].Health -= order.Damage
	to, _ := p.unitHealthBar.Get(game.Get(), order.Unit)
	writeTimeline.Tween(p.unitHealthBar, writeTimeline.Now(), from, to, time.Second, mux.EasingLinear, order.Unit)
	return kernel.NoResult{}
}
```

A unit at 3 hit for 1 holds 2 in the model, and its bar shows 2.75, 2.5 and
2.25 at each quarter of the second, then 2.

- **It tweens through its own type's interpolator.** An enum `Owner`
  projected into a `Colour`, with an interpolator registered for `Colour`,
  crossfades from the old owner's colour to the new one's.
- **Its overrides are its own.** They show through the projection alone,
  never blending with those on the property's path or on another projection,
  so a projection overlaps any path. A projection of a projection projects
  through both functions.
- **Its function runs on every read of the model's own value**, a view's
  included, so it is cheap and allocates nothing.

`OverrideState(path, holes...)`, on the reading side, tells a view whether
an override shows at an address, apart from the value shown, so it draws a
unit otherwise while its hit plays:

| State | At the address |
|---|---|
| `OverrideStateActive` | The last `Step` sampled an override, which `Current` shows. |
| `OverrideStatePending` | None was sampled, but one has not ended: it starts later, or was scheduled since that `Step`. |
| `OverrideStateAbsent` | None: the model's own value shows. |

```go
if view.OverrideState(p.unitHealthBar, unit) == mux.OverrideStateActive {
	drawHitFlash(e, unit)
}
```

It answers whatever the model holds at the address: whether the hole reaches
a property is `Get`'s answer. It finds a pending override by binary search,
as `End` does.

## Removal and appearance

A unit that dies stays in the model, marked dead by the game's own flag,
while its fade plays. A callback at the fade's end purges it, freeing its
slot. A slot is never closed up: holes are stable slots, and the overrides
on other units keep their addresses.

```go
type KillOrder struct{ Unit int64 }

func (p *gamePlugin) kill(k *kernel.Kernel, order KillOrder, game kernel.Write[*Game], timeline kernel.Write[mux.Timeline[Game, GameDepth]]) kernel.NoResult {
	game.Get().Units[order.Unit].Dead = true
	writeTimeline := mux.ElevateTimeline(timeline)
	fadeStart := writeTimeline.End(p.unitOpacity, order.Unit)
	writeTimeline.Tween(p.unitOpacity, fadeStart, 1, 0, time.Second, mux.EasingLinear, order.Unit)
	slot := order.Unit
	writeTimeline.Call(fadeStart+time.Second, func(game *Game, _ mux.WriteTimeline[Game, GameDepth]) {
		game.Units[slot] = Unit{}
		game.FreeUnits = append(game.FreeUnits, slot)
	})
	return kernel.NoResult{}
}
```

- **The model tells the truth at once:** the unit is dead, and the AI skips
  it. Only the view goes on drawing it, fading.
- **Each callback is called exactly once, in time order**, even when a skip
  or a fast-forward passes it, so a skipped death still purges its unit.
- **`Call` allocates its closure**, once; `CancelCall(index)` drops a
  callback still to come, by the index `Call` answered. Both cost in
  proportion to the callbacks pending: little with tens, more with
  thousands.
- **Callbacks are not saved.** A timeline loaded has none pending.

A unit that appears needs nothing new. An update takes a free slot, or
appends one, and tweens its entrance; a hold keeps it hidden until then:

```go
slot := int64(len(model.Units))
if last := len(model.FreeUnits) - 1; last >= 0 {
	slot = model.FreeUnits[last]
	model.FreeUnits = model.FreeUnits[:last]
	model.Units[slot] = Unit{Position: at, Opacity: 1}
} else {
	model.Units = append(model.Units, Unit{Position: at, Opacity: 1})
}
writeTimeline.Hold(p.unitOpacity, writeTimeline.Now(), 0, time.Second, slot)
writeTimeline.Tween(p.unitOpacity, writeTimeline.Now()+time.Second, 0, 1, time.Second, mux.EasingLinear, slot)
```

## Keys

A hole is an `int64`. A map keyed by an integer type takes its keys as
holes. Any other key is **interned**: the timeline gives it an index, which
is its hole.

- **An update interns a key when it adds the element**, holding the write
  locks on the model and the timeline:

  ```go
  game.Get().Squads[name] = Squad{Morale: 1}
  mux.ElevateTimeline(timeline).Intern(name)
  ```

- **A view looks an index up** with `Index`, which writes nothing, so it
  holds the read lock:

  ```go
  if squad, found := timeline.Get().Index(name); found {
  	morale, _ := timeline.Get().Current(p.squadMorale, game.Get(), squad)
  	drawMorale(e, name, morale)
  }
  ```

- **`All` over a map yields interned indices** and skips a key never
  interned, as no hole reaches its element.
- **Indices live one run, so a game interns every key after loading.** A
  save holds the model's keys, not their indices:

  ```go
  func (p *gamePlugin) load(k *kernel.Kernel, _ kernel.NoArg, game kernel.Write[*Game], timeline kernel.Write[mux.Timeline[Game, GameDepth]]) kernel.NoResult {
  	*game.Get() = readSave()
  	writeTimeline := mux.ElevateTimeline(timeline)
  	for name := range game.Get().Squads {
  		writeTimeline.Intern(name)
  	}
  	return kernel.NoResult{}
  }
  ```

A key interned once keeps its index for the run: tables never shrink, and
interning a known key allocates nothing.

## Time

A timeline's time is its own: only `Step`, by its delta times the speed,
and `Skip` move it, so a test or a replay steps it deterministically.

```go
writeTimeline.Pause()      // the game's animations stop behind the menu
writeTimeline.Resume()     // and go on
writeTimeline.SetSpeed(4)  // the AI's turn plays four times faster
writeTimeline.Skip()       // "skip animations": the next Step finishes all
```

Each model's timeline has its own controls, so the menu's plays while the
game's is paused. `Now()` is on both sides: an update starts at it, and the
next frame samples there.

## Idle and the last end

A move's narration, its walk, hit and death, plays out after the update
that resolved it. `IsIdle()`, on both sides, answers whether nothing plays
on the timeline or is still to come: no callback waits, no override ends
after `Now`, and the last `Step` sampled none. A game gates input, the AI's
turn, a modal or income on it:

```go
func (p *gamePlugin) acceptInput(k *kernel.Kernel, _ kernel.NoArg, timeline kernel.Read[mux.Timeline[Game, GameDepth]]) kernel.NoResult {
	if !timeline.Get().IsIdle() {
		return kernel.NoResult{} // the player's move is still being shown
	}
	// ... read the player's input and publish their order.
	return kernel.NoResult{}
}
```

`LastEnd()` answers when everything scheduled has finished: the end of the
last override to end or the start of the last callback to come, whichever
is later, or `Now`. A sequence started there queues behind it all, so the
AI's move, chosen while the player's plays, is shown after it:

```go
aiMove := writeTimeline.MakeSequence(writeTimeline.LastEnd())
aiMove.Tween(p.unitPosition, from, to, time.Second, mux.EasingQuadInOut, unit)
```

- **What a callback schedules counts once it is called**, so a callback
  still to come may push `LastEnd` later and keep the timeline busy past it.
- **After `Skip` or `Cancel`, the timeline is idle from the next `Step`**:
  the overrides they ended show until then. `Skip` stops at the last
  override's end, short of `LastEnd` where a callback comes later.
- **`LastEnd` visits every override on the timeline**, as `Skip` does, so
  it costs in proportion to them; `IsIdle` stops at the first override that
  shows or has not ended.

## Cues

A callback is given only the model and the writing side, the locks `Step`
holds. A sound on a beat of the narration, or the AI's search starting once
the player's move has played, is a **cue**: a pointer-free value of the
game's that the callback raises, and that a job of the game's, ordered after
`Step`, acts on under whatever locks it needs:

```go
// HitSound and SearchStart are the game's cues: pointer-free, as events are.
type HitSound struct{ Unit int64 }
type SearchStart struct{ Turn int32 }

sequence.Call(func(game *Game, timeline mux.WriteTimeline[Game, GameDepth]) {
	timeline.Raise(HitSound{Unit: unit})
})
// ... the rest of the player's move.
sequence.Call(func(game *Game, timeline mux.WriteTimeline[Game, GameDepth]) {
	timeline.Raise(SearchStart{Turn: game.Turn})
})
```

The job reads each type's cues with `Cues[C]()`, each with when it was due,
in the order raised. It is scheduled after `Step` in the handler that
schedules `Step`, so it runs in the same frame:

```go
	step := ex.Schedule(stepGame, beat.Delta)
	// The views wait for Step alone, and read the timeline alongside the job.
	ex.Schedule(p.playCues, kernel.NoArg{}, step.Handle())
	return beat, ex.Join(in, step.Handle())
```

```go
func (p *gamePlugin) playCues(k *kernel.Kernel, _ kernel.NoArg, timeline kernel.Read[mux.Timeline[Game, GameDepth]], queue kernel.Write[sfx.Queue]) kernel.NoResult {
	now := timeline.Get().Now()
	for due := range timeline.Get().Cues[HitSound]() {
		// A hit Skip passed is not heard late.
		if now-due < 100*time.Millisecond {
			queue.Get().Play("sounds/hit.ogg", 0, sfx.VoiceOptions{})
		}
	}
	// The AI searches after a skipped move too.
	for _, cue := range timeline.Get().Cues[SearchStart]() {
		k.Publish(cue)
	}
	return kernel.NoResult{}
}
```

- **A callback's cue is due at its start**, so cues from callbacks that
  `Skip` passed, all raised in the next `Step`, are due before `Now`: the
  job drops a sound too late to hear and keeps an event the game needs.
- **An update raises one too**, due at `Now`, and a job reads it after the
  next `Step`, before that `Step`'s callbacks' cues.
- **What a job reads after a `Step` is what was raised since the `Step`
  before it ended**, and after the next `Step` it no longer reads it, so a
  job reads each cue in one frame.
- **A cue is pointer-free**, as an event is, so the job publishes it as
  one. Raising a type that is not panics.

## Performance

Nothing on a frame's path allocates once mux's stores have grown: `Step`,
`Current`, `All`, `Index`, `Get` and `Cues`, and in steady state `Tween`,
`Hold`, a sequence, `Cancel`, `CancelCall`, `Raise` and `Intern` of a known
key. `Call` allocates only its closure. Tests hold every one of them to it
in plain `go test`. The costs per element, against hand-written loops, are in the
design's [Performance](specs/mux.md#performance) section.
