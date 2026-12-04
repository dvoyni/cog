package mux

import (
	"fmt"
	"iter"
	"maps"
	"math"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
)

// timelineProbe is game registered with paths to tween and read, and handles
// on its model and timeline declared as a job's are: a test drives updates
// and views through them, and Step through the kernel.
type timelineProbe struct {
	harness  *harness
	model    kernel.Write[*game]
	timeline kernel.Write[Timeline[game, depth]]
	muxTasks Tasks[game, depth]
	cameraY  Path[game, float32]
	turn     Path[game, int32]
	name     Path[game, string]
	visible  Path[game, bool]
	terrain  Path[game, float32]
	// unitHealth crosses a slice at a hole.
	unitHealth Path[game, int32]
	// unitHealthBar is unitHealth projected into a float32, which a health
	// bar drains by.
	unitHealthBar Path[game, float32]
}

// spawnTimelineProbe spawns a kernel of mux's plugin, a timelineProbe, whose
// Init then runs init unless it is nil, and then others.
func spawnTimelineProbe(t *testing.T, init func(configurator *kernel.Configurator), others ...kernel.Plugin) *timelineProbe {
	probe := &timelineProbe{}
	probe.harness = spawn(t, func(configurator *kernel.Configurator) {
		RegisterModel[game, depth](configurator)
		probe.cameraY = MakePath[game, float32](configurator, "Camera.Y")
		probe.turn = MakePath[game, int32](configurator, "Turn")
		probe.name = MakePath[game, string](configurator, "Hero.Name")
		probe.visible = MakePath[game, bool](configurator, "Hero.Visible")
		probe.terrain = MakePath[game, float32](configurator, "Terrain[][]")
		probe.unitHealth = MakePath[game, int32](configurator, "Units[].Health")
		probe.unitHealthBar = probe.unitHealth.Project(configurator, func(health int32) float32 { return float32(health) })
		probe.model = declare[kernel.Write[*game]](configurator)
		probe.timeline = declare[kernel.Write[Timeline[game, depth]]](configurator)
		probe.muxTasks, _ = configurator.Resource[Tasks[game, depth]]()
		if init != nil {
			init(configurator)
		}
	}, others...)
	return probe
}

// runStep runs Step with delta, as a job.
func (p *timelineProbe) runStep(delta time.Duration) {
	p.harness.run(func(executor *kernel.Executor) kernel.JobHandle {
		return executor.Schedule(p.muxTasks.Step, delta).Handle()
	})
}

// stepAndRead runs Step with delta, then reads the camera's Y as a view
// does, failing t unless Current answers true.
func (p *timelineProbe) stepAndRead(t *testing.T, delta time.Duration) float32 {
	t.Helper()
	p.runStep(delta)
	value, ok := p.timeline.Get().Current(p.cameraY, p.model.Get())
	if !ok {
		t.Fatalf("Current answered %v, false for the camera's Y at %v, want true", value, p.timeline.Get().Now())
	}
	return value
}

// expectTween tweens path from from to to over a second from Now, eased by
// easing, and fails t unless its current value is want once at has passed.
// It then steps on to the tween's end.
func (p *timelineProbe) expectTween[T comparable](t *testing.T, path Path[game, T], from, to T, easing Easing, at time.Duration, want T) {
	t.Helper()
	timeline := ElevateTimeline(p.timeline)
	timeline.Tween(path, timeline.Now(), from, to, time.Second, easing)
	p.runStep(at)
	if got, _ := p.timeline.Get().Current(path, p.model.Get()); got != want {
		t.Errorf("%q tweened from %v to %v by easing %d is current at %v after %v, want %v", path.compiled.text, from, to, easing, got, at, want)
	}
	p.runStep(time.Second - at)
}

// expectCurrent fails t unless path's current value at the address holes
// fill is want, and true.
func (p *timelineProbe) expectCurrent[T comparable](t *testing.T, path Path[game, T], want T, holes ...int64) {
	t.Helper()
	if got, ok := p.timeline.Get().Current(path, p.model.Get(), holes...); got != want || !ok {
		t.Errorf("%q%v is current at %v, %v at %v, want %v, true", path.compiled.text, holes, got, ok, p.timeline.Get().Now(), want)
	}
}

// expectOverrideStates fails t unless path's override state at each hole is
// the one want holds for it.
func (p *timelineProbe) expectOverrideStates[T any](t *testing.T, path Path[game, T], want map[int64]OverrideState) {
	t.Helper()
	for hole, wantState := range want {
		if got := p.timeline.Get().OverrideState(path, hole); got != wantState {
			t.Errorf("%q[%d]'s override state is %v at %v, want %v", path.compiled.text, hole, got, p.timeline.Get().Now(), wantState)
		}
	}
}

// expectSampledHoles fails t unless path's sample holds the addresses holes
// fill, and in that order.
func (p *timelineProbe) expectSampledHoles[T any](t *testing.T, path Path[game, T], want ...depth) {
	t.Helper()
	sample := p.timeline.Get().state.findPathState(path).sample
	got := make([]depth, 0, len(sample))
	for _, sampled := range sample {
		got = append(got, sampled.holes)
	}
	if !slices.Equal(got, want) {
		t.Errorf("%q's sample holds %v at %v, want %v", path.compiled.text, got, p.timeline.Get().Now(), want)
	}
}

// expectSteps runs Step with each delta in turn, failing t unless the
// camera's Y is then current at the value wanted.
func (p *timelineProbe) expectSteps(t *testing.T, steps []timedValue) {
	t.Helper()
	for _, step := range steps {
		if got := p.stepAndRead(t, step.delta); got != step.want {
			t.Fatalf("the camera's Y is current at %v at %v, want %v", got, p.timeline.Get().Now(), step.want)
		}
	}
}

// expectSpans fails t unless the overrides on the address holes fill on
// path span want, a start and an end for each, in the order scheduled.
func (p *timelineProbe) expectSpans[T any](t *testing.T, path Path[game, T], want []time.Duration, holes ...int64) {
	t.Helper()
	var filledHoles depth
	path.compiled.fillHoles(&filledHoles, holes)
	var got []time.Duration
	for _, scheduled := range p.timeline.Get().state.findPathState(path).overrides {
		if scheduled.holes == filledHoles {
			got = append(got, scheduled.start, scheduled.start+scheduled.length)
		}
	}
	if !slices.Equal(got, want) {
		t.Errorf("%q%v's overrides start and end at %v, want %v", path.compiled.text, holes, got, want)
	}
}

// timedValue is a Step's delta and the current value a view should read
// after it.
type timedValue struct {
	delta time.Duration
	want  float32
}

func TestTweenCatchesTheModelUpWithNoJump(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.model.Get().Camera.Y = 10
	probe.model.Get().Turn = 7
	ElevateTimeline(probe.timeline).Tween(probe.cameraY, 0, 0, 10, time.Second, EasingLinear)
	probe.expectSteps(t, []timedValue{
		{250 * time.Millisecond, 2.5},
		{250 * time.Millisecond, 5},
		{375 * time.Millisecond, 8.75},
		{125 * time.Millisecond, 10},
		{time.Second, 10},
	})
	if turn, ok := probe.timeline.Get().Current(probe.turn, probe.model.Get()); turn != 7 || !ok {
		t.Fatalf("Current answered %v, %v on a path never tweened, want the model's 7, true", turn, ok)
	}
}

func TestTweenShowsOnlyWithinItsSpan(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	// The model holds neither end of the tween, so each read tells whose value
	// it is.
	probe.model.Get().Camera.Y = 10
	ElevateTimeline(probe.timeline).Tween(probe.cameraY, time.Second, 2, 6, 2*time.Second, EasingLinear)
	probe.expectSteps(t, []timedValue{
		{500 * time.Millisecond, 10},
		{500 * time.Millisecond, 2},
		{500 * time.Millisecond, 3},
		{time.Second, 5},
		{500 * time.Millisecond, 10},
		{time.Second, 10},
	})
}

func TestTweenStartedInThePastBeginsPartway(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.expectSteps(t, []timedValue{{time.Second, 0}})
	timeline := ElevateTimeline(probe.timeline)
	timeline.Tween(probe.cameraY, timeline.Now()-500*time.Millisecond, 0, 10, time.Second, EasingLinear)
	probe.expectSteps(t, []timedValue{{0, 5}, {250 * time.Millisecond, 7.5}})
}

func TestTweensOnElementsOfOnePathKeepSeparateCurrentValues(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.model.Get().Terrain = [2][3]float32{{1, 2, 3}, {4, 5, 6}}
	timeline := ElevateTimeline(probe.timeline)
	timeline.Tween(probe.terrain, 0, 0, 10, time.Second, EasingLinear, 0, 1)
	timeline.Tween(probe.terrain, 0, 20, 40, time.Second, EasingLinear, 1, 2)
	probe.runStep(500 * time.Millisecond)
	testCases := []struct {
		holes  []int64
		want   float32
		wantOK bool
	}{
		{[]int64{0, 1}, 5, true},
		{[]int64{1, 2}, 30, true},
		// No override is on this element, though others of its path have some.
		{[]int64{1, 1}, 5, true},
		{[]int64{0, 0}, 1, true},
		// Outside the arrays, with no override there.
		{[]int64{2, 1}, 0, false},
		{[]int64{0, 3}, 0, false},
		{[]int64{-1, 1}, 0, false},
	}
	for _, testCase := range testCases {
		if got, ok := probe.timeline.Get().Current(probe.terrain, probe.model.Get(), testCase.holes...); got != testCase.want || ok != testCase.wantOK {
			t.Errorf("Terrain%v is current at %v, %v, want %v, %v", testCase.holes, got, ok, testCase.want, testCase.wantOK)
		}
	}
}

func TestGetAndCurrentReadTheArrayASliceMovedTo(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	model := probe.model.Get()
	model.Units = []unit{{vitality: vitality{Health: 10}}, {vitality: vitality{Health: 20}}}
	timeline := ElevateTimeline(probe.timeline)
	timeline.Tween(probe.unitHealth, 0, 0, 100, time.Second, EasingLinear, 0)
	probe.runStep(500 * time.Millisecond)
	// The slice is full, so appending moves it to a new array, and the
	// element changed there is not changed in the old one.
	oldArray := &model.Units[0]
	model.Units = append(model.Units, unit{vitality: vitality{Health: 30}})
	if &model.Units[0] == oldArray {
		t.Fatal("appending to a full slice kept its array, so nothing moved")
	}
	model.Units[1].Health = 25
	testCases := []struct {
		hole   int64
		want   int32
		wantOK bool
	}{
		{0, 50, true},
		{1, 25, true},
		{2, 30, true},
		{3, 0, false},
	}
	for _, testCase := range testCases {
		if got, ok := probe.timeline.Get().Current(probe.unitHealth, model, testCase.hole); got != testCase.want || ok != testCase.wantOK {
			t.Errorf("Units[%d].Health is current at %v, %v, want %v, %v", testCase.hole, got, ok, testCase.want, testCase.wantOK)
		}
	}
	for _, testCase := range testCases[1:] {
		if got, ok := probe.unitHealth.Get(model, testCase.hole); got != testCase.want || ok != testCase.wantOK {
			t.Errorf("Units[%d].Health answered %v, %v, want %v, %v", testCase.hole, got, ok, testCase.want, testCase.wantOK)
		}
	}
}

func TestTweenPanicsNamingWhatIsWrong(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	expectPanic(t, `path "Camera.Y" is tweened over 0s, which is no positive length`, func() {
		timeline.Tween(probe.cameraY, 0, 0, 1, 0, EasingLinear)
	})
	expectPanic(t, `path "Camera.Y" is tweened over -1s, which is no positive length`, func() {
		timeline.Tween(probe.cameraY, 0, 0, 1, -time.Second, EasingLinear)
	})
	expectPanic(t, `path "Camera.Y" is tweened by easing 31, which is not registered`, func() {
		timeline.Tween(probe.cameraY, 0, 0, 1, time.Second, Easing(31))
	})
	expectPanic(t, `path "Hero.Name" is tweened, but no interpolator tweens its string`, func() {
		timeline.Tween(probe.name, 0, "ada", "bob", time.Second, EasingLinear)
	})
	expectPanic(t, `path "Camera.Y" has 0 holes, but is given 1`, func() {
		timeline.Tween(probe.cameraY, 0, 0, 1, time.Second, EasingLinear, 3)
	})
	expectPanic(t, `path "Camera.Y" has 0 holes, but is given 2`, func() {
		probe.timeline.Get().Current(probe.cameraY, probe.model.Get(), 3, 4)
	})
	expectPanic(t, `path "Terrain[][]" has 2 holes, but is given 1`, func() {
		timeline.Tween(probe.terrain, 0, 0, 1, time.Second, EasingLinear, 1)
	})
	expectPanic(t, `path "Terrain[][]" has 2 holes, but is given 0`, func() {
		probe.timeline.Get().Current(probe.terrain, probe.model.Get())
	})
	// A Current where a tween is active checks the count too.
	timeline.Tween(probe.terrain, 0, 0, 1, time.Second, EasingLinear, 1, 1)
	probe.runStep(time.Millisecond)
	expectPanic(t, `path "Terrain[][]" has 2 holes, but is given 3`, func() {
		probe.timeline.Get().Current(probe.terrain, probe.model.Get(), 1, 1, 0)
	})
}

// cameraYSink, headingSink, gaugeSink, turnSink, the terrain, unit and
// reserve sinks and bannerSink keep what
// TestTweenStepAndCurrentAllocateNothing reads, so the compiler cannot drop
// the reads it measures.
var (
	cameraYSink          float32
	headingSink          heading
	gaugeSink            int32
	turnSink             int32
	tweenedTerrainSink   float32
	untweenedTerrainSink float32
	bannerSink           float32
	tweenedUnitSink      int32
	untweenedUnitSink    int32
	reserveSink          int32
)

func TestTweenStepAndCurrentAllocateNothing(t *testing.T) {
	var headingPath Path[game, heading]
	var gaugePath Path[game, int32]
	var bannerPath Path[game, float32]
	var reservePath Path[game, int32]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		headingPath = MakePath[game, heading](configurator, "Gauge.Heading")
		gaugePath = MakePath[game, int32](configurator, "Gauge.Int32")
		bannerPath = MakePath[game, float32](configurator, "Squads[].Banner")
		reservePath = MakePath[game, int32](configurator, "Squads[].Reserves[].Health")
		RegisterInterpolator(configurator, turnShortestWay)
	})
	timeline := ElevateTimeline(probe.timeline)
	// Each round tweens over two Steps, so the round before's tweens end at
	// this round's Step and the timeline stays at the size the first rounds
	// grew it to. The easing is one of Penner's, so the sample eases by a
	// registered curve, and the paths' interpolators are float32's and int32's
	// built in and heading's registered. Current reads the active tweens, an
	// element of a tweened path with none, and paths with none, with and
	// without holes, through arrays and slices. The camera's Y overlaps four
	// tweens, and the heading a tween and a hold, which Step blends.
	probe.model.Get().Terrain[0][0] = 7
	probe.model.Get().Units = []unit{{vitality: vitality{Health: 6}}, {}}
	probe.model.Get().Squads[1].Reserves = []unit{{vitality: vitality{Health: 9}}}
	round := func() {
		for range 4 {
			timeline.Tween(probe.cameraY, timeline.Now(), 0, 10, 2*time.Millisecond, EasingQuadInOut)
		}
		timeline.Tween(headingPath, timeline.Now(), 0, 10, 2*time.Millisecond, EasingQuadInOut)
		timeline.Hold(headingPath, timeline.Now(), 5, 2*time.Millisecond)
		timeline.Tween(gaugePath, timeline.Now(), 0, 10, 2*time.Millisecond, EasingQuadInOut)
		timeline.Tween(probe.terrain, timeline.Now(), 0, 10, 2*time.Millisecond, EasingQuadInOut, 1, 2)
		timeline.Tween(probe.unitHealth, timeline.Now(), 0, 10, 2*time.Millisecond, EasingQuadInOut, 1)
		step(nil, time.Millisecond, probe.model, probe.timeline)
		cameraYSink, _ = probe.timeline.Get().Current(probe.cameraY, probe.model.Get())
		headingSink, _ = probe.timeline.Get().Current(headingPath, probe.model.Get())
		gaugeSink, _ = probe.timeline.Get().Current(gaugePath, probe.model.Get())
		turnSink, _ = probe.timeline.Get().Current(probe.turn, probe.model.Get())
		tweenedTerrainSink, _ = probe.timeline.Get().Current(probe.terrain, probe.model.Get(), 1, 2)
		untweenedTerrainSink, _ = probe.timeline.Get().Current(probe.terrain, probe.model.Get(), 0, 0)
		bannerSink, _ = probe.timeline.Get().Current(bannerPath, probe.model.Get(), 1)
		tweenedUnitSink, _ = probe.timeline.Get().Current(probe.unitHealth, probe.model.Get(), 1)
		untweenedUnitSink, _ = probe.timeline.Get().Current(probe.unitHealth, probe.model.Get(), 0)
		reserveSink, _ = probe.timeline.Get().Current(reservePath, probe.model.Get(), 1, 0)
	}
	round()
	round()
	if cameraYSink != 5 || headingSink != 5 || gaugeSink != 5 || tweenedTerrainSink != 5 || tweenedUnitSink != 5 {
		t.Fatalf("the tweens are current at %v, %v, %v, %v and %v, want 5, each InOut tween halfway", cameraYSink, headingSink, gaugeSink, tweenedTerrainSink, tweenedUnitSink)
	}
	if untweenedTerrainSink != 7 || untweenedUnitSink != 6 || reserveSink != 9 {
		t.Fatalf("Terrain[0][0], Units[0].Health and Squads[1].Reserves[0].Health are current at %v, %v and %v, want the model's 7, 6 and 9", untweenedTerrainSink, untweenedUnitSink, reserveSink)
	}
	if allocations := testing.AllocsPerRun(100, round); allocations != 0 {
		t.Fatalf("Tween, Step and Current allocated %v times per round", allocations)
	}
}

func TestInternGivesEachKeyOneIndexThatIndexFinds(t *testing.T) {
	_, timeline, writeTimeline := spawnGamePathSet(t)
	testCases := []struct {
		name string
		got  int64
		want int64
	}{
		{`Intern(unitName("bo"))`, writeTimeline.Intern(unitName("bo")), 0},
		{`Intern(unitName("cy"))`, writeTimeline.Intern(unitName("cy")), 1},
		{`Intern(unitName("bo")) again`, writeTimeline.Intern(unitName("bo")), 0},
		// Each key type numbers its own keys.
		{"Intern(cell{})", writeTimeline.Intern(cell{}), 0},
		{"Intern(chronicle{})", writeTimeline.Intern(chronicle{}), 0},
		{"Intern(cell{Row: 1})", writeTimeline.Intern(cell{Row: 1}), 1},
		{`Intern(unitName("di"))`, writeTimeline.Intern(unitName("di")), 2},
	}
	for _, testCase := range testCases {
		if testCase.got != testCase.want {
			t.Errorf("%s answered %d, want %d", testCase.name, testCase.got, testCase.want)
		}
	}
	expectIndex(t, timeline, unitName("cy"), 1, true)
	expectIndex(t, timeline, unitName("di"), 2, true)
	expectIndex(t, timeline, unitName("zed"), 0, false)
	expectIndex(t, timeline, cell{Row: 1}, 1, true)
	expectIndex(t, timeline, cell{Column: 1}, 0, false)
}

// expectIndex fails t unless timeline answers want and wantOK for key's
// index.
func expectIndex[K comparable](t *testing.T, timeline Timeline[game, depth], key K, want int64, wantOK bool) {
	t.Helper()
	if got, ok := timeline.Index(key); got != want || ok != wantOK {
		t.Errorf("Index(%#v) answered %d, %v, want %d, %v", key, got, ok, want, wantOK)
	}
}

func TestInternAndIndexPanicForAKeyTypeNoPathsMapInterns(t *testing.T) {
	_, timeline, writeTimeline := spawnGamePathSet(t)
	// game's maps key units by unitName, never by a plain string.
	expectPanic(t, "a string key is interned, but no path of model mux.game crosses a map interning string keys", func() {
		writeTimeline.Intern("bob")
	})
	expectPanic(t, "a string key is looked up, but no path of model mux.game crosses a map interning string keys", func() {
		timeline.Index("bob")
	})
	// An integer key is its own hole, so no map interns one.
	expectPanic(t, "a uint32 key is interned, but no path of model mux.game crosses a map interning uint32 keys", func() {
		writeTimeline.Intern(uint32(7))
	})
	// Only a map a path crosses interns keys.
	expectPanic(t, "a *mux.unit key is looked up, but no path of model mux.game crosses a map interning *mux.unit keys", func() {
		timeline.Index(&unit{})
	})
}

func TestTweenOnAMapElementShowsAtItsKeysIndex(t *testing.T) {
	var elevation Path[game, float32]
	var morale Path[game, float32]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		elevation = MakePath[game, float32](configurator, "Elevations[]")
		morale = MakePath[game, float32](configurator, "Morale[]")
	})
	model := probe.model.Get()
	model.Elevations = map[cell]float32{{Column: 1}: 3, {Column: 2}: 4}
	model.Morale = map[int8]float32{-1: 5}
	timeline := ElevateTimeline(probe.timeline)
	east := timeline.Intern(cell{Column: 1})
	west := timeline.Intern(cell{Column: 2})
	timeline.Tween(elevation, 0, 0, 10, time.Second, EasingLinear, east)
	timeline.Tween(morale, 0, 0, 10, time.Second, EasingLinear, -1)
	probe.runStep(250 * time.Millisecond)
	testCases := []struct {
		name   string
		path   Path[game, float32]
		hole   int64
		want   float32
		wantOK bool
	}{
		{"Elevations[{1 0}]", elevation, east, 2.5, true},
		{"Elevations[{2 0}]", elevation, west, 4, true},
		{"Elevations[] at a hole no key was interned for", elevation, west + 1, 0, false},
		{"Morale[-1]", morale, -1, 2.5, true},
		{"Morale[255], which no int8 holds", morale, 255, 0, false},
	}
	for _, testCase := range testCases {
		if got, ok := probe.timeline.Get().Current(testCase.path, model, testCase.hole); got != testCase.want || ok != testCase.wantOK {
			t.Errorf("%s is current at %v, %v, want %v, %v", testCase.name, got, ok, testCase.want, testCase.wantOK)
		}
	}
}

// elevationSink, indexSink and foundSink keep what
// TestMapStepsInternAndIndexAllocateNothing reads, so the compiler cannot
// drop the reads it measures.
var (
	elevationSink float32
	indexSink     int64
	foundSink     bool
)

func TestMapStepsInternAndIndexAllocateNothing(t *testing.T) {
	var elevation Path[game, float32]
	var unitPosition Path[game, vec2]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		elevation = MakePath[game, float32](configurator, "Elevations[]")
		unitPosition = MakePath[game, vec2](configurator, "UnitsByName[].Position")
	})
	model := probe.model.Get()
	model.Elevations = map[cell]float32{{Column: 1}: 3, {Column: 2}: 4}
	timeline := ElevateTimeline(probe.timeline)
	east := timeline.Intern(cell{Column: 1})
	west := timeline.Intern(cell{Column: 2})
	timeline.Intern(unitName("bo"))
	// Each round tweens over two Steps, so the round before's tween ends at
	// this round's Step and the timeline stays at the size the first rounds
	// grew it to. Current reads the active tween, an element of the tweened
	// path with none, and a key never interned; Intern and Index take keys
	// known, and Index one never interned.
	round := func() {
		timeline.Tween(elevation, timeline.Now(), 0, 10, 2*time.Millisecond, EasingQuadInOut, east)
		step(nil, time.Millisecond, probe.model, probe.timeline)
		elevationSink, _ = probe.timeline.Get().Current(elevation, model, east)
		elevationSink, _ = probe.timeline.Get().Current(elevation, model, west)
		elevationSink, _ = probe.timeline.Get().Current(elevation, model, west+1)
		indexSink = timeline.Intern(cell{Column: 2})
		indexSink = timeline.Intern(unitName("bo"))
		indexSink, foundSink = probe.timeline.Get().Index(unitName("bo"))
		indexSink, foundSink = probe.timeline.Get().Index(unitName("zed"))
		indexSink, foundSink = probe.timeline.Get().Index(cell{Column: 3})
		positionSink, _ = unitPosition.Get(model, 0)
	}
	round()
	round()
	if got, _ := probe.timeline.Get().Current(elevation, model, east); got != 5 {
		t.Fatalf("Elevations[{1 0}] is current at %v, want 5, the InOut tween halfway", got)
	}
	if allocations := testing.AllocsPerRun(100, round); allocations != 0 {
		t.Fatalf("Tween, Step, Current, Intern and Index allocated %v times per round", allocations)
	}
}

func TestInternOfANewKeyAllocatesOnlyWhileItsTablesGrow(t *testing.T) {
	_, _, timeline := spawnGamePathSet(t)
	const keyCount = 4096
	var nextColumn int16
	// AllocsPerRun interns keyCount new keys once before it counts, and
	// once while it counts, so the tables grow from keyCount keys to twice
	// that.
	allocations := testing.AllocsPerRun(1, func() {
		for range keyCount {
			timeline.Intern(cell{Column: nextColumn, Row: 1})
			nextColumn++
		}
	})
	if allocations >= keyCount/64 {
		t.Fatalf("interning %d new keys allocated %v times, want fewer than one for every 64 keys: only while the tables grow", keyCount, allocations)
	}
}

func TestHoldKeepsItsValueOverItsSpan(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.model.Get().Camera.Y = 10
	ElevateTimeline(probe.timeline).Hold(probe.cameraY, time.Second, 3, 2*time.Second)
	probe.expectSteps(t, []timedValue{
		{500 * time.Millisecond, 10},
		{500 * time.Millisecond, 3},
		{time.Second, 3},
		{999 * time.Millisecond, 3},
		{time.Millisecond, 10},
	})
}

func TestHoldWorksOnATypeNoInterpolatorTweens(t *testing.T) {
	var position Path[game, vec2]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		position = MakePath[game, vec2](configurator, "Hero.Position")
	})
	hero := &probe.model.Get().Hero
	hero.Visible = true
	hero.Name = "ada"
	hero.Position = vec2{X: 1, Y: 2}
	// A bool, a string and a struct, none of which an interpolator tweens,
	// are each held at a value the model does not hold.
	timeline := ElevateTimeline(probe.timeline)
	timeline.Hold(probe.visible, 0, false, time.Second)
	timeline.Hold(probe.name, 0, "bo", time.Second)
	timeline.Hold(position, 0, vec2{X: 3, Y: 4}, time.Second)
	probe.runStep(500 * time.Millisecond)
	probe.expectCurrent(t, probe.visible, false)
	probe.expectCurrent(t, probe.name, "bo")
	probe.expectCurrent(t, position, vec2{X: 3, Y: 4})
	probe.runStep(500 * time.Millisecond)
	probe.expectCurrent(t, probe.visible, true)
	probe.expectCurrent(t, probe.name, "ada")
	probe.expectCurrent(t, position, vec2{X: 1, Y: 2})
}

func TestHoldCallsNoInterpolatorToMakeItsValue(t *testing.T) {
	var position Path[game, vec2]
	interpolatorCalls := 0
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		position = MakePath[game, vec2](configurator, "Hero.Position")
		RegisterInterpolator(configurator, func(a, b vec2, t float32, ease func(a, b, t float32) float32) vec2 {
			interpolatorCalls++
			return vec2{X: ease(a.X, b.X, t), Y: ease(a.Y, b.Y, t)}
		})
	})
	timeline := ElevateTimeline(probe.timeline)
	timeline.Hold(position, 0, vec2{X: 3, Y: 4}, time.Second)
	probe.runStep(500 * time.Millisecond)
	probe.expectCurrent(t, position, vec2{X: 3, Y: 4})
	if interpolatorCalls != 0 {
		t.Fatalf("holding a vec2 called its interpolator %d times, want none", interpolatorCalls)
	}
	// A tween of the path calls the interpolator, so the hold had one to
	// call.
	timeline.Tween(position, timeline.Now(), vec2{}, vec2{X: 2}, time.Second, EasingLinear)
	probe.runStep(500 * time.Millisecond)
	probe.expectCurrent(t, position, vec2{X: 1})
	if interpolatorCalls == 0 {
		t.Fatal("tweening a vec2 never called its interpolator")
	}
}

func TestEndAnswersWhenAnAddressIsNextFree(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	probe.runStep(time.Second)
	// Terrain[0][1]'s tween ends last, though the hold is scheduled after
	// it and starts sooner.
	timeline.Tween(probe.terrain, 2*time.Second, 0, 1, time.Second, EasingLinear, 0, 1)
	timeline.Hold(probe.terrain, time.Second, 5, 500*time.Millisecond, 0, 1)
	timeline.Tween(probe.terrain, 0, 0, 1, 5*time.Second, EasingLinear, 1, 2)
	timeline.Tween(probe.cameraY, 0, 0, 1, 9*time.Second, EasingLinear)
	// Terrain[1][1]'s hold has ended, though no Step has retired it yet.
	timeline.Hold(probe.terrain, 0, 5, 500*time.Millisecond, 1, 1)
	expectEnds := func(wantFirst time.Duration) {
		t.Helper()
		testCases := []struct {
			name string
			got  time.Duration
			want time.Duration
		}{
			{"Terrain[0][1]", timeline.End(probe.terrain, 0, 1), wantFirst},
			{"Terrain[1][2]", timeline.End(probe.terrain, 1, 2), 5 * time.Second},
			{"Terrain[1][1], whose last override has ended", timeline.End(probe.terrain, 1, 1), timeline.Now()},
			{"Terrain[0][0], which has no override", timeline.End(probe.terrain, 0, 0), timeline.Now()},
			{"Turn, never scheduled on", timeline.End(probe.turn), timeline.Now()},
			{"Camera.Y", timeline.End(probe.cameraY), 9 * time.Second},
		}
		for _, testCase := range testCases {
			if testCase.got != testCase.want {
				t.Errorf("End of %s answered %v at %v, want %v", testCase.name, testCase.got, timeline.Now(), testCase.want)
			}
		}
	}
	expectEnds(3 * time.Second)
	probe.runStep(time.Second)
	expectEnds(3 * time.Second)
	// Terrain[0][1]'s overrides have all ended, and Step retired them.
	probe.runStep(1500 * time.Millisecond)
	expectEnds(3500 * time.Millisecond)
}

func TestCancelRemovesEveryOverrideOnTheAddress(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.model.Get().Terrain = [2][3]float32{{1, 2, 3}, {4, 5, 6}}
	timeline := ElevateTimeline(probe.timeline)
	// Terrain[0][1] has a tween running and a hold and a tween yet to start;
	// Terrain[1][2] has a tween running.
	timeline.Tween(probe.terrain, 0, 0, 10, 2*time.Second, EasingLinear, 0, 1)
	timeline.Hold(probe.terrain, 2*time.Second, 20, time.Second, 0, 1)
	timeline.Tween(probe.terrain, 3*time.Second, 0, 10, time.Second, EasingLinear, 0, 1)
	timeline.Tween(probe.terrain, 0, 0, 40, 4*time.Second, EasingLinear, 1, 2)
	probe.runStep(time.Second)
	probe.expectCurrent(t, probe.terrain, 5, 0, 1)
	timeline.Cancel(probe.terrain, 0, 1)
	if end := timeline.End(probe.terrain, 0, 1); end != time.Second {
		t.Errorf("End of Terrain[0][1] answered %v after Cancel, want Now, 1s", end)
	}
	// Current reads the sample the last Step took, so the model's own value
	// shows from the next.
	probe.expectCurrent(t, probe.terrain, 5, 0, 1)
	probe.runStep(0)
	probe.expectCurrent(t, probe.terrain, 2, 0, 1)
	probe.expectCurrent(t, probe.terrain, 10, 1, 2)
	// Neither the hold nor the last tween starts.
	probe.runStep(1500 * time.Millisecond)
	probe.expectCurrent(t, probe.terrain, 2, 0, 1)
	probe.expectCurrent(t, probe.terrain, 25, 1, 2)
	probe.runStep(time.Second)
	probe.expectCurrent(t, probe.terrain, 2, 0, 1)
	probe.expectCurrent(t, probe.terrain, 35, 1, 2)
	// An address with no override, and a path never scheduled on, are left
	// as they are.
	timeline.Cancel(probe.terrain, 0, 0)
	timeline.Cancel(probe.turn)
	probe.expectCurrent(t, probe.terrain, 35, 1, 2)
	probe.expectCurrent(t, probe.terrain, 1, 0, 0)
}

func TestEndAndCancelFindTheOverridesScheduledSinceTheLastStep(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.model.Get().Units = make([]unit, 16)
	for unitIndex := range probe.model.Get().Units {
		probe.model.Get().Units[unitIndex].Health = 1000
	}
	timeline := ElevateTimeline(probe.timeline)
	expectEnds := func(want map[int64]time.Duration) {
		t.Helper()
		for unitIndex := range int64(16) {
			wantEnd, ok := want[unitIndex]
			if !ok {
				wantEnd = timeline.Now()
			}
			if end := timeline.End(probe.unitHealth, unitIndex); end != wantEnd {
				t.Errorf("End of Units[%d].Health answered %v, want %v", unitIndex, end, wantEnd)
			}
		}
	}
	// Units 0 to 9 are tweened, unit 5 twice, and Step sorts them.
	want := map[int64]time.Duration{}
	for unitIndex := range int64(10) {
		want[unitIndex] = time.Duration(unitIndex+1) * time.Second
		timeline.Tween(probe.unitHealth, 0, 0, 10, want[unitIndex], EasingLinear, unitIndex)
	}
	want[5] = 20 * time.Second
	timeline.Tween(probe.unitHealth, 0, 0, 10, want[5], EasingLinear, 5)
	probe.runStep(0)
	expectEnds(want)
	// Since that Step, units 10 to 12 are tweened in hole order, and End
	// searches them too.
	for unitIndex := int64(10); unitIndex <= 12; unitIndex++ {
		want[unitIndex] = 30 * time.Second
		timeline.Tween(probe.unitHealth, 0, 0, 10, want[unitIndex], EasingLinear, unitIndex)
	}
	expectEnds(want)
	// Then units 3, 8 and 5, out of hole order, and End walks them.
	for _, unitIndex := range []int64{3, 8, 5} {
		want[unitIndex] = 40 * time.Second
		timeline.Tween(probe.unitHealth, 0, 0, 10, want[unitIndex], EasingLinear, unitIndex)
	}
	expectEnds(want)
	// Unit 5 has overrides both before and since the Step, unit 11 only
	// since, and unit 14 none.
	for _, unitIndex := range []int64{5, 11, 14} {
		timeline.Cancel(probe.unitHealth, unitIndex)
		delete(want, unitIndex)
	}
	expectEnds(want)
	probe.runStep(time.Second)
	expectEnds(want)
	probe.expectCurrent(t, probe.unitHealth, 1000, 5)
	probe.expectCurrent(t, probe.unitHealth, 1000, 11)
	if health, _ := probe.timeline.Get().Current(probe.unitHealth, probe.model.Get(), 3); health >= 1000 {
		t.Errorf("Units[3].Health is current at %v, its model's, want its tweens' blend", health)
	}
}

func TestCancellingBetweenStepsKeepsTheTimelineItsSize(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.model.Get().Units = make([]unit, 256)
	timeline := ElevateTimeline(probe.timeline)
	// Each round tweens every unit and cancels each, with no Step between
	// rounds to retire what was cancelled.
	round := func() {
		for unitIndex := range int64(256) {
			timeline.Tween(probe.unitHealth, timeline.Now(), 0, 10, time.Hour, EasingLinear, unitIndex)
		}
		for unitIndex := range int64(256) {
			timeline.Cancel(probe.unitHealth, unitIndex)
		}
	}
	round()
	round()
	if allocations := testing.AllocsPerRun(100, round); allocations != 0 {
		t.Fatalf("Tween and Cancel of 256 addresses with no Step between allocated %v times per round", allocations)
	}
	// The overrides cancelled retire once they outnumber the rest, so the
	// path never holds more than a round's.
	if overrideCount := len(probe.timeline.Get().state.findPathState(probe.unitHealth).overrides); overrideCount > 256 {
		t.Fatalf("after 102 rounds, Units[].Health holds %d overrides, want at most a round's 256", overrideCount)
	}
	probe.runStep(time.Minute)
	for unitIndex := range int64(256) {
		probe.expectCurrent(t, probe.unitHealth, 0, unitIndex)
	}
}

func TestHoldEndAndCancelPanicNamingWhatIsWrong(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	expectPanic(t, `path "Hero.Name" is held over 0s, which is no positive length`, func() {
		timeline.Hold(probe.name, 0, "bo", 0)
	})
	expectPanic(t, `path "Hero.Name" is held over -1s, which is no positive length`, func() {
		timeline.Hold(probe.name, 0, "bo", -time.Second)
	})
	expectPanic(t, `path "Terrain[][]" has 2 holes, but is given 1`, func() {
		timeline.Hold(probe.terrain, 0, 1, time.Second, 1)
	})
	expectPanic(t, `path "Terrain[][]" has 2 holes, but is given 3`, func() {
		timeline.End(probe.terrain, 1, 1, 1)
	})
	expectPanic(t, `path "Terrain[][]" has 2 holes, but is given 0`, func() {
		timeline.Cancel(probe.terrain)
	})
}

// visibleSink and endSink keep what TestHoldEndAndCancelAllocateNothing
// reads, beside nameSink and terrainSink, so the compiler cannot drop the
// reads it measures.
var (
	visibleSink bool
	endSink     time.Duration
)

func TestHoldEndAndCancelAllocateNothing(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	// Each round holds and tweens over two Steps, so the round before's
	// overrides end at this round's Step and the timeline stays at the size
	// the first rounds grew it to. It holds a string, a bool and a float32,
	// cancels a tween yet to be sampled and one running, and asks End of an
	// address with overrides, one with none and a path never scheduled on. The
	// string is held twice, so Step shows the hold that weighs most, as on a
	// type no interpolator blends.
	round := func() {
		timeline.Hold(probe.name, timeline.Now(), "bo", 2*time.Millisecond)
		timeline.Hold(probe.name, timeline.Now(), "bo", 2*time.Millisecond)
		timeline.Hold(probe.visible, timeline.Now(), true, 2*time.Millisecond)
		timeline.Hold(probe.terrain, timeline.Now(), 5, 2*time.Millisecond, 0, 1)
		timeline.Tween(probe.terrain, timeline.Now(), 0, 10, 2*time.Millisecond, EasingLinear, 0, 2)
		timeline.Tween(probe.terrain, timeline.Now(), 0, 10, 2*time.Millisecond, EasingLinear, 1, 2)
		timeline.Cancel(probe.terrain, 0, 2)
		endSink = timeline.End(probe.terrain, 0, 1)
		endSink = timeline.End(probe.terrain, 1, 1)
		endSink = timeline.End(probe.turn)
		step(nil, time.Millisecond, probe.model, probe.timeline)
		timeline.Cancel(probe.terrain, 1, 2)
		nameSink, _ = probe.timeline.Get().Current(probe.name, probe.model.Get())
		visibleSink, _ = probe.timeline.Get().Current(probe.visible, probe.model.Get())
		terrainSink, _ = probe.timeline.Get().Current(probe.terrain, probe.model.Get(), 0, 1)
	}
	round()
	round()
	if nameSink != "bo" || !visibleSink || terrainSink != 5 {
		t.Fatalf("the holds are current at %q, %v and %v, want bo, true and 5", nameSink, visibleSink, terrainSink)
	}
	if allocations := testing.AllocsPerRun(100, round); allocations != 0 {
		t.Fatalf("Hold, End, Cancel, Step and Current allocated %v times per round", allocations)
	}
}

func TestStepSamplesAPathInHoleOrder(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	// Scheduled out of hole order, a hold among the tweens, and a tween yet
	// to start, which the sample leaves out. The order compares the first
	// hole before the second: Terrain[0][2] comes before Terrain[1][0].
	timeline.Tween(probe.terrain, 0, 0, 10, time.Second, EasingLinear, 1, 2)
	timeline.Tween(probe.terrain, 0, 0, 10, time.Second, EasingLinear, 0, 2)
	timeline.Hold(probe.terrain, 0, 5, time.Second, 1, 0)
	timeline.Tween(probe.terrain, time.Hour, 0, 10, time.Second, EasingLinear, 0, 0)
	timeline.Tween(probe.terrain, 0, 0, 10, time.Second, EasingLinear, 0, 1)
	probe.runStep(time.Millisecond)
	probe.expectSampledHoles(t, probe.terrain, depth{0, 1}, depth{0, 2}, depth{1, 0}, depth{1, 2})
	// Scheduled again out of order, with an address cancelled since.
	timeline.Tween(probe.terrain, 0, 0, 10, time.Second, EasingLinear, 1, 1)
	timeline.Hold(probe.terrain, 0, 5, time.Second, 0, 0)
	timeline.Cancel(probe.terrain, 0, 2)
	probe.runStep(time.Millisecond)
	probe.expectSampledHoles(t, probe.terrain, depth{0, 0}, depth{0, 1}, depth{1, 0}, depth{1, 1}, depth{1, 2})
}

func TestCurrentFindsEachOfManyAddressesOnOnePath(t *testing.T) {
	var unitNamePath Path[game, string]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		unitNamePath = MakePath[game, string](configurator, "Units[].Name")
	})
	probe.model.Get().Units = make([]unit, 64)
	for index := range probe.model.Get().Units {
		probe.model.Get().Units[index].Health = int32(index)
		probe.model.Get().Units[index].Name = "model"
	}
	timeline := ElevateTimeline(probe.timeline)
	// Every odd unit is tweened and held twice, its units in falling order
	// each time, so Step moves every override as it sorts them. The two at
	// one address weigh the same and start together: the tweens blend
	// halfway, and of the holds, on a type no interpolator tweens, the one
	// scheduled last shows.
	passes := []struct {
		from int32
		name string
	}{{100, "first"}, {200, "second"}}
	for _, pass := range passes {
		for index := 63; index > 0; index -= 2 {
			timeline.Tween(probe.unitHealth, 0, pass.from, pass.from+10, time.Second, EasingLinear, int64(index))
			timeline.Hold(unitNamePath, 0, pass.name, time.Second, int64(index))
		}
	}
	probe.runStep(500 * time.Millisecond)
	for index := range 64 {
		wantHealth := int32(index)
		wantName := "model"
		if index%2 == 1 {
			wantHealth = 155
			wantName = "second"
		}
		probe.expectCurrent(t, probe.unitHealth, wantHealth, int64(index))
		probe.expectCurrent(t, unitNamePath, wantName, int64(index))
	}
}

func TestCurrentFindsEachAddressHoweverTheSampledHolesSpread(t *testing.T) {
	// Current guesses where an address lies in the sample from where its
	// hole falls between the first and the last sampled, so each spread
	// lands the guesses differently. Some holes lie past the slice's ends,
	// where Get misses but a hold still shows.
	testCases := []struct {
		name  string
		holes []int64
	}{
		{"one hole", []int64{500}},
		{"a run", makeHoleRange(0, 64, 1)},
		{"every seventh", makeHoleRange(0, 1100, 7)},
		{"two clusters", append(makeHoleRange(0, 10, 1), makeHoleRange(1090, 1100, 1)...)},
		{"far apart, past both ends", []int64{math.MinInt64, -1000, 3, 4, 5, 1 << 40, math.MaxInt64}},
	}
	for _, testCase := range testCases {
		t.Run(testCase.name, func(t *testing.T) {
			probe := spawnTimelineProbe(t, nil)
			model := probe.model.Get()
			model.Units = make([]unit, 1100)
			for unitIndex := range model.Units {
				model.Units[unitIndex].Health = int32(unitIndex)
			}
			timeline := ElevateTimeline(probe.timeline)
			held := map[int64]int32{}
			for position, hole := range testCase.holes {
				held[hole] = int32(-1 - position)
				timeline.Hold(probe.unitHealth, 0, held[hole], time.Second, hole)
			}
			probe.runStep(0)
			// Every hole of the slice is read, and each hole held with its
			// neighbours, which wrap round at the ends of an int64.
			readHoles := makeHoleRange(-2, 1102, 1)
			for _, hole := range testCase.holes {
				readHoles = append(readHoles, hole-1, hole, hole+1)
			}
			for _, hole := range readHoles {
				want, wantOK := held[hole]
				if !wantOK {
					want, wantOK = probe.unitHealth.Get(model, hole)
				}
				if got, ok := probe.timeline.Get().Current(probe.unitHealth, model, hole); got != want || ok != wantOK {
					t.Errorf("Units[%d].Health is current at %v, %v, want %v, %v", hole, got, ok, want, wantOK)
				}
			}
		})
	}
}

func TestCurrentFindsEachAddressOfAPathOfTwoHoles(t *testing.T) {
	var memberHealth Path[game, int32]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		memberHealth = MakePath[game, int32](configurator, "Platoons[].Members[].Health")
	})
	model := probe.model.Get()
	model.Platoons = make([]platoon, 8)
	for platoonIndex := range model.Platoons {
		model.Platoons[platoonIndex].Members = make([]unit, 50)
		for memberIndex := range model.Platoons[platoonIndex].Members {
			model.Platoons[platoonIndex].Members[memberIndex].Health = int32(100*platoonIndex + memberIndex)
		}
	}
	timeline := ElevateTimeline(probe.timeline)
	// Platoon 0's every third member is held, all of platoon 3's, and
	// platoon 7's last: the platoon, the first hole, rises unevenly along
	// the sample.
	held := map[[2]int64]int32{}
	hold := func(platoonIndex, memberIndex int64) {
		held[[2]int64{platoonIndex, memberIndex}] = int32(-1 - len(held))
		timeline.Hold(memberHealth, 0, held[[2]int64{platoonIndex, memberIndex}], time.Second, platoonIndex, memberIndex)
	}
	for _, memberIndex := range makeHoleRange(0, 50, 3) {
		hold(0, memberIndex)
	}
	for _, memberIndex := range makeHoleRange(0, 50, 1) {
		hold(3, memberIndex)
	}
	hold(7, 49)
	probe.runStep(0)
	for platoonIndex := int64(-1); platoonIndex <= 8; platoonIndex++ {
		for memberIndex := int64(-1); memberIndex <= 50; memberIndex++ {
			want, wantOK := held[[2]int64{platoonIndex, memberIndex}]
			if !wantOK {
				want, wantOK = memberHealth.Get(model, platoonIndex, memberIndex)
			}
			if got, ok := probe.timeline.Get().Current(memberHealth, model, platoonIndex, memberIndex); got != want || ok != wantOK {
				t.Errorf("Platoons[%d].Members[%d].Health is current at %v, %v, want %v, %v", platoonIndex, memberIndex, got, ok, want, wantOK)
			}
		}
	}
}

// makeHoleRange answers the holes from first, every stride, up to but not
// including end.
func makeHoleRange(first, end, stride int64) []int64 {
	var holes []int64
	for hole := first; hole < end; hole += stride {
		holes = append(holes, hole)
	}
	return holes
}

func TestTweenStepAndCurrentOfManyAddressesOnOnePathAllocateNothing(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.model.Get().Units = make([]unit, 256)
	timeline := ElevateTimeline(probe.timeline)
	// Each round tweens every unit, in falling order, so Step sorts the
	// path, over two Steps, so the round before's tweens end at this round's
	// Step and the timeline stays at the size the first rounds grew it to.
	round := func() {
		for index := 255; index >= 0; index-- {
			timeline.Tween(probe.unitHealth, timeline.Now(), 0, 10, 2*time.Millisecond, EasingLinear, int64(index))
		}
		step(nil, time.Millisecond, probe.model, probe.timeline)
		for index := range 256 {
			tweenedUnitSink, _ = probe.timeline.Get().Current(probe.unitHealth, probe.model.Get(), int64(index))
		}
	}
	round()
	round()
	if tweenedUnitSink != 5 {
		t.Fatalf("the last unit is current at %v, want 5, its tween halfway", tweenedUnitSink)
	}
	if allocations := testing.AllocsPerRun(100, round); allocations != 0 {
		t.Fatalf("Tween, Step and Current of 256 addresses on one path allocated %v times per round", allocations)
	}
}

func TestOverlappingOverridesBlendByTriangleWeight(t *testing.T) {
	var headingPath Path[game, heading]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		headingPath = MakePath[game, heading](configurator, "Gauge.Heading")
		RegisterInterpolator(configurator, turnShortestWay)
	})
	timeline := ElevateTimeline(probe.timeline)
	// At 1s the first tween is a quarter through, weighing 0.5, at 2; the
	// second, eased by QuadIn, a quarter through too, weighing 0.5, at 1; the
	// hold halfway, weighing 1, at 20. Their average by weight is 10.75,
	// which the fold reaches only by Linear easing, whatever theirs.
	timeline.Tween(probe.cameraY, 0, 0, 8, 4*time.Second, EasingLinear)
	timeline.Tween(probe.cameraY, 750*time.Millisecond, 0, 16, time.Second, EasingQuadIn)
	timeline.Hold(probe.cameraY, 500*time.Millisecond, 20, time.Second)
	// Before the others start and after they end, the first tween is alone,
	// and shows its own value, though it weighs less than 1.
	probe.expectSteps(t, []timedValue{
		{250 * time.Millisecond, 0.5},
		{750 * time.Millisecond, 10.75},
		{750 * time.Millisecond, 3.5},
	})
	// Two headings of equal weight blend through heading's interpolator, the
	// shortest way round from 350°, not back through 180°.
	timeline.Hold(headingPath, timeline.Now(), 350, 2*time.Second)
	timeline.Hold(headingPath, timeline.Now(), 10, 2*time.Second)
	probe.runStep(time.Second)
	probe.expectCurrent(t, headingPath, 360)
}

func TestOverridesThatAllWeighNothingShowTheOneStartedLast(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	probe.runStep(time.Second)
	// A tween so near its end that its progress rounds to 1 weighs nothing,
	// as do a tween and a hold scheduled after it, which start now. Of those
	// two, started last, the hold was scheduled last.
	timeline.Tween(probe.cameraY, 0, 30, 9, time.Second+time.Nanosecond, EasingLinear)
	timeline.Tween(probe.cameraY, time.Second, 5, 50, time.Second, EasingLinear)
	timeline.Hold(probe.cameraY, time.Second, 7, time.Second)
	probe.expectSteps(t, []timedValue{
		{0, 7},
		// Once they weigh something, the two left blend, the first tween
		// having ended, and go on blending in the Steps that follow.
		{250 * time.Millisecond, 11.625},
		{250 * time.Millisecond, 17.25},
	})
}

func TestATypeWithNoInterpolatorShowsTheOverrideThatWeighsMost(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.model.Get().Hero.Name = "ada"
	probe.model.Get().Hero.Visible = true
	timeline := ElevateTimeline(probe.timeline)
	// At 1s the first name hold is a quarter through, and the second and
	// the fourth are halfway, weighing the same and more: of those two, the
	// second started last, though the fourth was scheduled after it.
	timeline.Hold(probe.name, 0, "bo", 4*time.Second)
	timeline.Hold(probe.name, 500*time.Millisecond, "cy", time.Second)
	timeline.Hold(probe.name, 750*time.Millisecond, "di", time.Second)
	timeline.Hold(probe.name, 250*time.Millisecond, "ed", 1500*time.Millisecond)
	// Both visibility holds are halfway at 1s: the first started last.
	timeline.Hold(probe.visible, 500*time.Millisecond, false, time.Second)
	timeline.Hold(probe.visible, 250*time.Millisecond, true, 1500*time.Millisecond)
	probe.runStep(time.Second)
	probe.expectCurrent(t, probe.name, "cy")
	probe.expectCurrent(t, probe.visible, false)
	probe.runStep(250 * time.Millisecond)
	probe.expectCurrent(t, probe.name, "di")
	probe.runStep(500 * time.Millisecond)
	probe.expectCurrent(t, probe.name, "bo")
}

func TestTwoOverlappingTweensBlendWithNoJump(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	// The second tween starts at 1s, halfway through the first, which ends
	// at 2s. Alone, each moves 0.005 a millisecond; blended, they move 0.02.
	timeline.Tween(probe.cameraY, 0, 0, 10, 2*time.Second, EasingLinear)
	timeline.Tween(probe.cameraY, time.Second, 20, 30, 2*time.Second, EasingLinear)
	previous := probe.stepAndRead(t, 990*time.Millisecond)
	for probe.timeline.Get().Now() < 2010*time.Millisecond {
		current := probe.stepAndRead(t, time.Millisecond)
		if math.Abs(float64(current-previous)) > 0.025 {
			t.Fatalf("the camera's Y jumped from %v to %v at %v", previous, current, probe.timeline.Get().Now())
		}
		previous = current
	}
}

// expectWalk fails t unless walk yields want, each hole once, in any order.
func expectWalk[T comparable](t *testing.T, name string, walk iter.Seq2[int64, T], want map[int64]T) {
	t.Helper()
	got := map[int64]T{}
	for hole, value := range walk {
		if _, ok := got[hole]; ok {
			t.Errorf("All of %s yielded hole %d twice", name, hole)
		}
		got[hole] = value
	}
	if !maps.Equal(got, want) {
		t.Errorf("All of %s yielded %v, want %v", name, got, want)
	}
}

// expectWalkInIndexOrder fails t unless walk yields want, each hole once, in
// rising order.
func expectWalkInIndexOrder[T comparable](t *testing.T, name string, walk iter.Seq2[int64, T], want map[int64]T) {
	t.Helper()
	previousHole := int64(-1)
	for hole := range walk {
		if hole <= previousHole {
			t.Errorf("All of %s yielded hole %d after %d", name, hole, previousHole)
		}
		previousHole = hole
	}
	expectWalk(t, name, walk, want)
}

func TestAllWalksAnArrayOrASliceInIndexOrder(t *testing.T) {
	var heightsPath Path[game, float32]
	var memberHealth Path[game, int32]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		heightsPath = MakePath[game, float32](configurator, "Heights[][0]")
		memberHealth = MakePath[game, int32](configurator, "Platoons[].Members[].Health")
	})
	model := probe.model.Get()
	model.Terrain = [2][3]float32{{1, 2, 3}, {4, 7, 6}}
	model.Units = []unit{{}, {vitality: vitality{Health: 10}}, {vitality: vitality{Health: 20}}, {vitality: vitality{Health: 30}}, {vitality: vitality{Health: 40}}}
	model.Heights = [][]float32{{1, 2}, {}, {3, 4}, {}}
	model.Platoons = []platoon{{Members: []unit{{vitality: vitality{Health: 80}}, {vitality: vitality{Health: 85}}}}, {}}
	timeline := ElevateTimeline(probe.timeline)
	// Terrain[1][1] is tweened, and Terrain[0][2], another row's, which the
	// walk of row 1 leaves out. Units 3, 1 and 0 are tweened, out of order.
	timeline.Tween(probe.terrain, 0, 0, 10, time.Second, EasingLinear, 1, 1)
	timeline.Tween(probe.terrain, 0, 0, 100, time.Second, EasingLinear, 0, 2)
	timeline.Tween(probe.unitHealth, 0, 100, 200, time.Second, EasingLinear, 3)
	timeline.Tween(probe.unitHealth, 0, 100, 200, time.Second, EasingLinear, 1)
	timeline.Tween(probe.unitHealth, 0, 100, 200, time.Second, EasingLinear, 0)
	// Heights[1] and Heights[3] are empty, so their first heights miss: the
	// walk skips Heights[3][0], but a hold shows at Heights[1][0], as Current
	// shows it. Heights[2][0] is held too.
	timeline.Hold(heightsPath, 0, 8, time.Second, 1)
	timeline.Hold(heightsPath, 0, 9, time.Second, 2)
	probe.runStep(500 * time.Millisecond)
	view := probe.timeline.Get()
	expectWalkInIndexOrder(t, "Terrain[1][]", view.All(probe.terrain, model, 1), map[int64]float32{0: 4, 1: 5, 2: 6})
	expectWalkInIndexOrder(t, "Units[].Health", view.All(probe.unitHealth, model), map[int64]int32{0: 150, 1: 150, 2: 20, 3: 150, 4: 40})
	expectWalkInIndexOrder(t, "Heights[][0]", view.All(heightsPath, model), map[int64]float32{0: 1, 1: 8, 2: 9})
	expectWalkInIndexOrder(t, "Platoons[0].Members[].Health", view.All(memberHealth, model, 0), map[int64]int32{0: 80, 1: 85})
	// Platoon 1 has no members, and there is no platoon 5.
	expectWalk(t, "Platoons[1].Members[].Health", view.All(memberHealth, model, 1), map[int64]int32{})
	expectWalk(t, "Platoons[5].Members[].Health", view.All(memberHealth, model, 5), map[int64]int32{})
}

func TestAllWalksAMapAtItsIntegerKeysOrInternedIndices(t *testing.T) {
	var healthByID, healthByName Path[game, int32]
	var morale, elevation, drill, chronicleNote, sectorValue, postValue, callsignValue Path[game, float32]
	var grade Path[game, int8]
	var medal Path[game, int16]
	var rank Path[game, int32]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		healthByID = MakePath[game, int32](configurator, "UnitsByID[].Health")
		healthByName = MakePath[game, int32](configurator, "UnitsByName[].Health")
		morale = MakePath[game, float32](configurator, "Morale[]")
		elevation = MakePath[game, float32](configurator, "Elevations[]")
		drill = MakePath[game, float32](configurator, "Platoons[].Drills[]")
		chronicleNote = MakePath[game, float32](configurator, "Chronicles[][35]")
		sectorValue = MakePath[game, float32](configurator, "Sectors[]")
		postValue = MakePath[game, float32](configurator, "Posts[]")
		callsignValue = MakePath[game, float32](configurator, "Callsigns[]")
		grade = MakePath[game, int8](configurator, "Grades[]")
		medal = MakePath[game, int16](configurator, "Medals[]")
		rank = MakePath[game, int32](configurator, "Ranks[]")
	})
	model := probe.model.Get()
	model.UnitsByID = map[uint32]unit{7: {vitality: vitality{Health: 70}}, 1<<32 - 1: {vitality: vitality{Health: 90}}}
	model.UnitsByName = map[unitName]unit{"bo": {vitality: vitality{Health: 30}}, "cy": {vitality: vitality{Health: 40}}, "di": {vitality: vitality{Health: 50}}}
	model.Morale = map[int8]float32{-128: 0.25, 3: 0.75}
	model.Elevations = map[cell]float32{{Column: 1, Row: 2}: 0.5, {Column: -1}: 1.5}
	model.Platoons = []platoon{{Drills: map[int]float32{-5: 0.125, 6: 0.5}}, {}}
	model.Chronicles = map[chronicle]annal{{Era: 1}: {35: 7.5}, {Era: 2}: {35: 8.5}}
	model.Grades = map[int8]int8{-2: 9, 4: -1}
	model.Medals = map[int16]int16{-300: 9, 300: -1}
	model.Ranks = map[uint32]int32{5: 7, 1<<32 - 1: -3}
	model.Sectors = map[sector]float32{{X: 1, Y: 2}: 0.5, {X: 3}: 1.5}
	model.Posts = map[post]float32{{Rank: 1, Number: 2}: 0.5, {Rank: 3}: 1.5}
	model.Callsigns = map[callsign]float32{{Name: "ace"}: 0.5, {Name: "bee"}: 1.5}
	timeline := ElevateTimeline(probe.timeline)
	// "cy", Elevations' {-1, 0}, the second era, sector {3, 0}, post {3, 0}
	// and "bee" are never interned, so no path reaches them, and the walks
	// skip them.
	diIndex := timeline.Intern(unitName("di"))
	boIndex := timeline.Intern(unitName("bo"))
	timeline.Intern(cell{Column: 1, Row: 2})
	timeline.Intern(chronicle{Era: 1})
	sectorIndex := timeline.Intern(sector{X: 1, Y: 2})
	postIndex := timeline.Intern(post{Rank: 1, Number: 2})
	callsignIndex := timeline.Intern(callsign{Name: "ace"})
	timeline.Tween(healthByID, 0, 100, 200, time.Second, EasingLinear, 7)
	timeline.Tween(healthByName, 0, 100, 200, time.Second, EasingLinear, boIndex)
	timeline.Tween(morale, 0, 0, 1, time.Second, EasingLinear, -128)
	timeline.Tween(morale, 0, 2, 4, time.Second, EasingLinear, 3)
	// Platoon 1's drill 6 is tweened, though platoon 1 has no drills: the
	// walk of platoon 0's drills leaves it out.
	timeline.Tween(drill, 0, 8, 10, time.Second, EasingLinear, 1, 6)
	probe.runStep(500 * time.Millisecond)
	view := probe.timeline.Get()
	expectWalk(t, "UnitsByID[].Health", view.All(healthByID, model), map[int64]int32{7: 150, 1<<32 - 1: 90})
	expectWalk(t, "UnitsByName[].Health", view.All(healthByName, model), map[int64]int32{diIndex: 50, boIndex: 150})
	expectWalk(t, "Morale[]", view.All(morale, model), map[int64]float32{-128: 0.5, 3: 3})
	expectWalk(t, "Elevations[]", view.All(elevation, model), map[int64]float32{0: 0.5})
	expectWalk(t, "Platoons[0].Drills[]", view.All(drill, model, 0), map[int64]float32{-5: 0.125, 6: 0.5})
	expectWalk(t, "Chronicles[][35]", view.All(chronicleNote, model), map[int64]float32{0: 7.5})
	expectWalk(t, "Grades[]", view.All(grade, model), map[int64]int8{-2: 9, 4: -1})
	expectWalk(t, "Medals[]", view.All(medal, model), map[int64]int16{-300: 9, 300: -1})
	expectWalk(t, "Ranks[]", view.All(rank, model), map[int64]int32{5: 7, 1<<32 - 1: -3})
	expectWalk(t, "Sectors[]", view.All(sectorValue, model), map[int64]float32{sectorIndex: 0.5})
	expectWalk(t, "Posts[]", view.All(postValue, model), map[int64]float32{postIndex: 0.5})
	expectWalk(t, "Callsigns[]", view.All(callsignValue, model), map[int64]float32{callsignIndex: 0.5})
	// Platoon 1's drills are a nil map.
	expectWalk(t, "Platoons[1].Drills[]", view.All(drill, model, 1), map[int64]float32{})
}

func TestAllFindsEachKeyHeldHoweverTheKeysSpread(t *testing.T) {
	var bounty Path[game, float32]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		bounty = MakePath[game, float32](configurator, "Bounties[]")
	})
	model := probe.model.Get()
	// A uint64 key past an int64's greatest is a negative hole, so the holes
	// run from the least an int64 holds to the greatest.
	keys := []uint64{0, 1, 2, 3, 1 << 20, 1 << 40, 1 << 62, 1 << 63, 1<<64 - 1}
	model.Bounties = map[uint64]float32{}
	want := map[int64]float32{}
	for position, key := range keys {
		model.Bounties[key] = float32(position)
		want[int64(key)] = float32(position)
	}
	timeline := ElevateTimeline(probe.timeline)
	for position, key := range keys {
		if position%2 == 1 || key == 1<<63 {
			want[int64(key)] = float32(100 + position)
			timeline.Hold(bounty, 0, want[int64(key)], time.Second, int64(key))
		}
	}
	probe.runStep(0)
	expectWalk(t, "Bounties[]", probe.timeline.Get().All(bounty, model), want)
}

func TestAllStopsWhereTheViewBreaks(t *testing.T) {
	var healthByID Path[game, int32]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		healthByID = MakePath[game, int32](configurator, "UnitsByID[].Health")
	})
	model := probe.model.Get()
	model.Units = make([]unit, 4)
	model.UnitsByID = map[uint32]unit{1: {}, 2: {}, 3: {}}
	view := probe.timeline.Get()
	walkCount := 0
	for range view.All(probe.unitHealth, model) {
		walkCount++
		break
	}
	for range view.All(healthByID, model) {
		walkCount++
		break
	}
	if walkCount != 2 {
		t.Fatalf("two walks broken at their first element yielded %d times, want 2", walkCount)
	}
}

func TestAllPanicsNamingWhatIsWrong(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	view := probe.timeline.Get()
	model := probe.model.Get()
	expectPanic(t, `path "Camera.Y" has no hole for All to walk`, func() {
		for range view.All(probe.cameraY, model) {
		}
	})
	expectPanic(t, `path "Terrain[][]" has 2 holes, so All takes 1 fixed, but is given 2`, func() {
		for range view.All(probe.terrain, model, 1, 1) {
		}
	})
	expectPanic(t, `path "Units[].Health" has 1 hole, so All takes 0 fixed, but is given 1`, func() {
		for range view.All(probe.unitHealth, model, 1) {
		}
	})
}

func TestRangingOverAllAllocatesNothing(t *testing.T) {
	var healthByName Path[game, int32]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		healthByName = MakePath[game, int32](configurator, "UnitsByName[].Health")
	})
	model := probe.model.Get()
	model.Units = make([]unit, 64)
	model.UnitsByName = map[unitName]unit{}
	timeline := ElevateTimeline(probe.timeline)
	for index := range 64 {
		name := unitName(fmt.Sprint("unit", index))
		model.UnitsByName[name] = unit{}
		timeline.Intern(name)
	}
	// Every other unit is tweened, in the slice and in the map, so each walk
	// merges or looks up a sample; the tweens outlast the measurement.
	for index := 0; index < 64; index += 2 {
		timeline.Tween(probe.unitHealth, 0, 0, 10, time.Hour, EasingLinear, int64(index))
		timeline.Tween(healthByName, 0, 0, 10, time.Hour, EasingLinear, int64(index))
	}
	probe.runStep(time.Minute)
	view := probe.timeline.Get()
	walk := func() {
		for _, health := range view.All(probe.unitHealth, model) {
			healthSink += health
		}
		for _, health := range view.All(healthByName, model) {
			healthSink += health
		}
		for _, health := range view.All(probe.unitHealth, model) {
			healthSink += health
			break
		}
		for _, health := range view.All(healthByName, model) {
			healthSink += health
			break
		}
	}
	walk()
	if allocations := testing.AllocsPerRun(100, walk); allocations != 0 {
		t.Fatalf("ranging over All, to the end and to a break, over a slice and a map allocated %v times per walk", allocations)
	}
}

// callRecorder schedules callbacks on probe's timeline that record their
// names, in the order called, with the time each was called at.
type callRecorder struct {
	probe  *timelineProbe
	called []string
}

// call schedules a callback named name at start, which records its name and
// the time it is called at, and answers its index.
func (r *callRecorder) call(start time.Duration, name string) int {
	return ElevateTimeline(r.probe.timeline).Call(start, r.makeRecording(name))
}

// makeRecording answers a callback named name, which records its name and
// the time it is called at.
func (r *callRecorder) makeRecording(name string) func(*game, WriteTimeline[game, depth]) {
	return func(_ *game, timeline WriteTimeline[game, depth]) {
		r.called = append(r.called, fmt.Sprintf("%s at %v", name, timeline.Now()))
	}
}

// expectCalled fails t unless the callbacks called since the last check are
// want, in order.
func (r *callRecorder) expectCalled(t *testing.T, want ...string) {
	t.Helper()
	if !slices.Equal(r.called, want) {
		t.Errorf("the callbacks called by %v are %q, want %q", r.probe.timeline.Get().Now(), r.called, want)
	}
	r.called = nil
}

func TestStepCallsEachCallbackOnceInTimeOrder(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	recorder := &callRecorder{probe: probe}
	recorder.call(3*time.Second, "c")
	recorder.call(time.Second, "a")
	recorder.call(2*time.Second, "b1")
	recorder.call(2*time.Second, "b2")
	recorder.call(-time.Second, "past")
	probe.runStep(0)
	recorder.expectCalled(t, "past at 0s")
	probe.runStep(500 * time.Millisecond)
	recorder.expectCalled(t)
	probe.runStep(time.Second)
	recorder.expectCalled(t, "a at 1.5s")
	// Callbacks that start together are called in the order scheduled.
	probe.runStep(time.Second)
	recorder.expectCalled(t, "b1 at 2.5s", "b2 at 2.5s")
	// A callback scheduled before Now is called at the next Step, before one
	// that comes due later.
	recorder.call(2*time.Second, "late")
	probe.runStep(time.Second)
	recorder.expectCalled(t, "late at 3.5s", "c at 3.5s")
	// A Step that passes several starts calls each callback in time order.
	recorder.call(6*time.Second, "f")
	recorder.call(4*time.Second, "d")
	recorder.call(5*time.Second, "e")
	probe.runStep(3 * time.Second)
	recorder.expectCalled(t, "d at 6.5s", "e at 6.5s", "f at 6.5s")
	// Each was called once.
	probe.runStep(time.Second)
	recorder.expectCalled(t)
}

func TestACallbackChangesTheModelAndSchedulesOnTheTimeline(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	recorder := &callRecorder{probe: probe}
	timeline := ElevateTimeline(probe.timeline)
	timeline.Call(time.Second, func(model *game, timeline WriteTimeline[game, depth]) {
		recorder.called = append(recorder.called, fmt.Sprintf("first at %v", timeline.Now()))
		if model != probe.model.Get() {
			t.Errorf("a callback is given %p, want the model, %p", model, probe.model.Get())
		}
		model.Camera.Y = 10
		timeline.Tween(probe.cameraY, timeline.Now(), 0, 10, time.Second, EasingLinear)
		// A callback scheduled at or before Now is called in this Step, in
		// time order: this one before second, which starts after it.
		recorder.call(timeline.Now()-time.Second, "inner")
		recorder.call(timeline.Now()+time.Second, "later")
	})
	recorder.call(1250*time.Millisecond, "second")
	probe.model.Get().Camera.Y = 0
	probe.runStep(1500 * time.Millisecond)
	recorder.expectCalled(t, "first at 1.5s", "inner at 1.5s", "second at 1.5s")
	// The tween the callback scheduled shows from the next Step on; until
	// then, the model's new value does.
	probe.expectCurrent(t, probe.cameraY, 10)
	probe.runStep(250 * time.Millisecond)
	probe.expectCurrent(t, probe.cameraY, 2.5)
	probe.runStep(time.Second)
	recorder.expectCalled(t, "later at 2.75s")
}

func TestAFighterFadedOutIsPurgedByACallbackAtTheFadesEnd(t *testing.T) {
	var (
		fighterOpacity Path[battle, float32]
		reserveOpacity Path[battle, float32]
		model          kernel.Write[*battle]
		timeline       kernel.Write[Timeline[battle, depth]]
		muxTasks       Tasks[battle, depth]
	)
	harness := spawn(t, func(configurator *kernel.Configurator) {
		RegisterModel[battle, depth](configurator)
		fighterOpacity = MakePath[battle, float32](configurator, "Fighters[].Opacity")
		reserveOpacity = MakePath[battle, float32](configurator, "Reserves[].Opacity")
		model = declare[kernel.Write[*battle]](configurator)
		timeline = declare[kernel.Write[Timeline[battle, depth]]](configurator)
		muxTasks, _ = configurator.Resource[Tasks[battle, depth]]()
	})
	runStep := func(delta time.Duration) {
		harness.run(func(executor *kernel.Executor) kernel.JobHandle {
			return executor.Schedule(muxTasks.Step, delta).Handle()
		})
	}
	field := model.Get()
	field.Fighters = []fighter{{Opacity: 1}, {Opacity: 1}, {Opacity: 1}}
	field.Reserves = map[unitName]fighter{"north": {Opacity: 1}, "south": {Opacity: 1}}
	writeTimeline := ElevateTimeline(timeline)
	north := writeTimeline.Intern(unitName("north"))
	south := writeTimeline.Intern(unitName("south"))
	// The update kills fighter 1 and the north reserve: the model holds them
	// dead and transparent at once, and their fades play out.
	field.Fighters[1] = fighter{Dead: true}
	field.Reserves["north"] = fighter{Dead: true}
	writeTimeline.Tween(fighterOpacity, writeTimeline.Now(), 1, 0, time.Second, EasingLinear, 1)
	writeTimeline.Tween(reserveOpacity, writeTimeline.Now(), 1, 0, time.Second, EasingLinear, north)
	writeTimeline.Call(writeTimeline.End(fighterOpacity, 1), func(field *battle, _ WriteTimeline[battle, depth]) {
		field.Fighters[1] = fighter{}
		field.FreeSlots = append(field.FreeSlots, 1)
		delete(field.Reserves, "north")
	})
	runStep(500 * time.Millisecond)
	expectWalkInIndexOrder(t, "the fighters' opacities mid-fade", timeline.Get().All(fighterOpacity, field), map[int64]float32{0: 1, 1: 0.5, 2: 1})
	expectWalk(t, "the reserves' opacities mid-fade", timeline.Get().All(reserveOpacity, field), map[int64]float32{north: 0.5, south: 1})
	if !field.Fighters[1].Dead || len(field.FreeSlots) != 0 {
		t.Errorf("mid-fade, fighter 1 is %+v and the free slots %v, want it dead and none free", field.Fighters[1], field.FreeSlots)
	}
	runStep(500 * time.Millisecond)
	expectWalkInIndexOrder(t, "the fighters' opacities once faded", timeline.Get().All(fighterOpacity, field), map[int64]float32{0: 1, 1: 0, 2: 1})
	expectWalk(t, "the reserves' opacities once faded", timeline.Get().All(reserveOpacity, field), map[int64]float32{south: 1})
	if field.Fighters[1] != (fighter{}) || !slices.Equal(field.FreeSlots, []int64{1}) {
		t.Errorf("once faded, fighter 1 is %+v and the free slots %v, want it purged and slot 1 free", field.Fighters[1], field.FreeSlots)
	}
	if _, ok := field.Reserves["north"]; ok {
		t.Error("once faded, the north reserve is still in the model, want it purged")
	}
}

func TestCancelCallDropsACallbackStillToCome(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	recorder := &callRecorder{probe: probe}
	timeline := ElevateTimeline(probe.timeline)
	calledIndex := recorder.call(time.Second, "a")
	cancelledIndex := recorder.call(time.Second, "b")
	pendingIndex := recorder.call(2*time.Second, "c")
	// A callback cancels one that comes due in the same Step, after it.
	var cancelledByCallbackIndex int
	timeline.Call(3*time.Second, func(_ *game, timeline WriteTimeline[game, depth]) {
		recorder.called = append(recorder.called, fmt.Sprintf("canceller at %v", timeline.Now()))
		timeline.CancelCall(cancelledByCallbackIndex)
	})
	cancelledByCallbackIndex = recorder.call(3*time.Second, "d")
	timeline.CancelCall(cancelledIndex)
	probe.runStep(time.Second)
	recorder.expectCalled(t, "a at 1s")
	// a's and b's indices are free, so cancelling them drops nothing, and the
	// next callbacks take them.
	timeline.CancelCall(calledIndex)
	timeline.CancelCall(cancelledIndex)
	freedIndices := []int{recorder.call(2*time.Second, "e"), recorder.call(2*time.Second, "f")}
	slices.Sort(freedIndices)
	if want := []int{min(calledIndex, cancelledIndex), max(calledIndex, cancelledIndex)}; !slices.Equal(freedIndices, want) {
		t.Errorf("the next two Calls answered indices %v, want the ones freed, %v", freedIndices, want)
	}
	if index := recorder.call(2*time.Second, "g"); index == pendingIndex || index == cancelledByCallbackIndex || slices.Contains(freedIndices, index) {
		t.Errorf("Call answered index %d, which a callback still to come holds", index)
	}
	probe.runStep(time.Second)
	recorder.expectCalled(t, "c at 2s", "e at 2s", "f at 2s", "g at 2s")
	probe.runStep(time.Second)
	recorder.expectCalled(t, "canceller at 3s")
	// A callback has left the schedule once called, so cancelling its own
	// index drops nothing, not even a callback it schedules after.
	var selfIndex int
	selfIndex = timeline.Call(4*time.Second, func(_ *game, timeline WriteTimeline[game, depth]) {
		recorder.called = append(recorder.called, "self")
		timeline.CancelCall(selfIndex)
		recorder.call(timeline.Now(), "h")
		recorder.call(timeline.Now(), "i")
	})
	probe.runStep(time.Second)
	recorder.expectCalled(t, "self", "h at 4s", "i at 4s")
	expectPanic(t, "callback -1 is cancelled, but Call never answered it", func() { timeline.CancelCall(-1) })
	expectPanic(t, "callback 99 is cancelled, but Call never answered it", func() { timeline.CancelCall(99) })
	expectPanic(t, "a nil function is called back at 4s", func() { timeline.Call(4*time.Second, nil) })
}

// calledCount counts the callbacks TestCallCancelCallAndCallingAllocateNothing
// schedules as they are called.
var calledCount int

// countCall is a callback that captures nothing, so scheduling it allocates
// nothing.
func countCall(*game, WriteTimeline[game, depth]) { calledCount++ }

func TestCallCancelCallAndCallingAllocateNothing(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	// Each round schedules three callbacks, one in the past, cancels one,
	// and steps past the other two, so the timeline stays at the size the
	// first round grew it to.
	round := func() {
		timeline.Call(timeline.Now()+time.Millisecond, countCall)
		cancelledIndex := timeline.Call(timeline.Now()+time.Millisecond, countCall)
		timeline.Call(timeline.Now()-time.Millisecond, countCall)
		timeline.CancelCall(cancelledIndex)
		step(nil, time.Millisecond, probe.model, probe.timeline)
	}
	round()
	if calledCount != 2 {
		t.Fatalf("a round called %d callbacks, want 2", calledCount)
	}
	if allocations := testing.AllocsPerRun(100, round); allocations != 0 {
		t.Fatalf("Call, CancelCall and Step allocated %v times per round", allocations)
	}
	// A closure that captures a value allocates once, as it is made, and
	// Call nothing more.
	captured := 0
	callCapturing := func() {
		timeline.Call(timeline.Now(), func(*game, WriteTimeline[game, depth]) { calledCount += captured })
		step(nil, 0, probe.model, probe.timeline)
		captured++
	}
	callCapturing()
	if allocations := testing.AllocsPerRun(100, callCapturing); allocations != 1 {
		t.Fatalf("Call of a capturing closure allocated %v times, want its closure's 1", allocations)
	}
}

func TestPauseHoldsTheTimelineAndResumeGoesOn(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	recorder := &callRecorder{probe: probe}
	timeline := ElevateTimeline(probe.timeline)
	timeline.Tween(probe.cameraY, 0, 0, 10, time.Second, EasingLinear)
	recorder.call(600*time.Millisecond, "a")
	probe.runStep(250 * time.Millisecond)
	probe.expectCurrent(t, probe.cameraY, 2.5)
	timeline.Pause()
	probe.runStep(500 * time.Millisecond)
	if now := timeline.Now(); now != 250*time.Millisecond {
		t.Errorf("a paused Step moved Now to %v, want it held at 250ms", now)
	}
	probe.expectCurrent(t, probe.cameraY, 2.5)
	recorder.expectCalled(t)
	// A paused Step still samples, so a cancel shows, and still calls a
	// callback scheduled at Now, as it does one scheduled in the past.
	timeline.Cancel(probe.cameraY)
	recorder.call(timeline.Now(), "now")
	probe.runStep(500 * time.Millisecond)
	probe.expectCurrent(t, probe.cameraY, 0)
	recorder.expectCalled(t, "now at 250ms")
	timeline.Tween(probe.cameraY, 0, 0, 10, time.Second, EasingLinear)
	timeline.Resume()
	probe.runStep(500 * time.Millisecond)
	probe.expectCurrent(t, probe.cameraY, 7.5)
	recorder.expectCalled(t, "a at 750ms")
	// Pausing twice, or resuming a running timeline, changes nothing more.
	timeline.Pause()
	timeline.Pause()
	timeline.Resume()
	timeline.Resume()
	probe.runStep(100 * time.Millisecond)
	probe.expectCurrent(t, probe.cameraY, 8.5)
}

func TestSetSpeedScalesEachStepsDelta(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	timeline.Tween(probe.cameraY, 0, 0, 10, time.Second, EasingLinear)
	timeline.SetSpeed(4)
	probe.runStep(100 * time.Millisecond)
	probe.expectCurrent(t, probe.cameraY, 4)
	timeline.SetSpeed(0.5)
	probe.runStep(200 * time.Millisecond)
	probe.expectCurrent(t, probe.cameraY, 5)
	// A speed of zero stops time as a pause does.
	timeline.SetSpeed(0)
	probe.runStep(time.Second)
	probe.expectCurrent(t, probe.cameraY, 5)
	// A paused timeline keeps the speed set while paused for its resume.
	timeline.Pause()
	timeline.SetSpeed(2)
	probe.runStep(time.Second)
	probe.expectCurrent(t, probe.cameraY, 5)
	timeline.Resume()
	probe.runStep(100 * time.Millisecond)
	probe.expectCurrent(t, probe.cameraY, 7)
	if now := timeline.Now(); now != 700*time.Millisecond {
		t.Errorf("Now is %v, want 700ms", now)
	}
	expectPanic(t, "speed -1, which is negative", func() { timeline.SetSpeed(-1) })
	expectPanic(t, "speed NaN, which is not a number", func() { timeline.SetSpeed(math.NaN()) })
	expectPanic(t, "speed +Inf, which is infinite", func() { timeline.SetSpeed(math.Inf(1)) })
}

func TestSkipFinishesEveryOverrideAndCallsEachCallbackItPasses(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	recorder := &callRecorder{probe: probe}
	timeline := ElevateTimeline(probe.timeline)
	probe.model.Get().Camera.Y = 10
	probe.model.Get().Turn = 4
	timeline.Tween(probe.cameraY, 0, 0, 10, time.Second, EasingLinear)
	timeline.Tween(probe.turn, 500*time.Millisecond, 0, 4, 2*time.Second, EasingLinear)
	timeline.Hold(probe.visible, time.Second, true, time.Second)
	timeline.Call(time.Second, func(_ *game, timeline WriteTimeline[game, depth]) {
		recorder.called = append(recorder.called, fmt.Sprintf("a at %v", timeline.Now()))
		// A callback scheduled along the way is called in its turn.
		recorder.call(2*time.Second, "inner")
	})
	recorder.call(2500*time.Millisecond, "end")
	recorder.call(2*time.Second, "b")
	recorder.call(3*time.Second, "after")
	probe.runStep(250 * time.Millisecond)
	// Skip jumps to the end of the last override, the turn's.
	timeline.Skip()
	if now := timeline.Now(); now != 2500*time.Millisecond {
		t.Errorf("Skip moved Now to %v, want the last end, 2.5s", now)
	}
	probe.runStep(0)
	probe.expectCurrent(t, probe.cameraY, 10)
	probe.expectCurrent(t, probe.turn, 4)
	probe.expectCurrent(t, probe.visible, false)
	recorder.expectCalled(t, "a at 2.5s", "b at 2.5s", "inner at 2.5s", "end at 2.5s")
	// A callback after the last end is still to come.
	probe.runStep(500 * time.Millisecond)
	recorder.expectCalled(t, "after at 3s")
	// With nothing left to play, Skip leaves Now where it is.
	timeline.Skip()
	if now := timeline.Now(); now != 3*time.Second {
		t.Errorf("Skip with nothing scheduled moved Now to %v, want it held at 3s", now)
	}
}

func TestEachTimelinesTimeControlsAreItsOwn(t *testing.T) {
	var (
		menuOpacity  Path[menu, float32]
		menuTimeline kernel.Write[Timeline[menu, depth]]
		menuTasks    Tasks[menu, depth]
	)
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		RegisterModel[menu, depth](configurator)
		menuOpacity = MakePath[menu, float32](configurator, "Opacity")
		menuTimeline = declare[kernel.Write[Timeline[menu, depth]]](configurator)
		menuTasks, _ = configurator.Resource[Tasks[menu, depth]]()
	})
	gameTimeline := ElevateTimeline(probe.timeline)
	writeMenuTimeline := ElevateTimeline(menuTimeline)
	gameTimeline.Tween(probe.cameraY, 0, 0, 10, 10*time.Second, EasingLinear)
	writeMenuTimeline.Tween(menuOpacity, 0, 0, 1, time.Second, EasingLinear)
	stepBoth := func(delta time.Duration) {
		probe.harness.run(func(executor *kernel.Executor) kernel.JobHandle {
			return executor.Join(executor.Schedule(probe.muxTasks.Step, delta).Handle(), executor.Schedule(menuTasks.Step, delta).Handle())
		})
	}
	gameTimeline.Pause()
	writeMenuTimeline.SetSpeed(2)
	stepBoth(250 * time.Millisecond)
	if gameNow, menuNow := gameTimeline.Now(), writeMenuTimeline.Now(); gameNow != 0 || menuNow != 500*time.Millisecond {
		t.Errorf("the game's paused timeline is at %v and the menu's, at double speed, at %v, want 0s and 500ms", gameNow, menuNow)
	}
	gameTimeline.Resume()
	writeMenuTimeline.Skip()
	stepBoth(time.Second)
	if gameNow, menuNow := gameTimeline.Now(), writeMenuTimeline.Now(); gameNow != time.Second || menuNow != 3*time.Second {
		t.Errorf("after the menu's skip, the game's timeline is at %v and the menu's at %v, want 1s and 3s", gameNow, menuNow)
	}
	probe.expectCurrent(t, probe.cameraY, 1)
}

func TestTimeControlsAllocateNothing(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	// Each round tweens, pauses and steps, resumes at double speed, skips
	// and steps past the tween's end, so the timeline stays at the size the
	// first round grew it to.
	round := func() {
		timeline.Tween(probe.cameraY, timeline.Now(), 0, 10, time.Second, EasingLinear)
		timeline.Call(timeline.Now()+time.Second, countCall)
		timeline.Pause()
		step(nil, time.Millisecond, probe.model, probe.timeline)
		timeline.Resume()
		timeline.SetSpeed(2)
		step(nil, time.Millisecond, probe.model, probe.timeline)
		timeline.Skip()
		step(nil, time.Millisecond, probe.model, probe.timeline)
		timeline.SetSpeed(1)
	}
	round()
	if allocations := testing.AllocsPerRun(100, round); allocations != 0 {
		t.Fatalf("Pause, Resume, SetSpeed, Skip and Step allocated %v times per round", allocations)
	}
}

func TestSequencePlacesEachOverrideAfterEverythingPlacedSoFar(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	recorder := &callRecorder{probe: probe}
	timeline := ElevateTimeline(probe.timeline)
	// A unit walks, turning as it sets off, shows itself as its walk ends,
	// waits, and attacks, raising its banner for longer than the attack
	// lasts; a callback then purges its target, and the camera pans after.
	recorder.call(0, "before")
	sequence := timeline.MakeSequence(time.Second)
	sequence.Tween(probe.cameraY, 0, 10, time.Second, EasingLinear)
	sequence.With(probe.terrain, 0, 1, 300*time.Millisecond, EasingLinear, 0, 0)
	sequence.With(probe.terrain, 0, 1, 200*time.Millisecond, EasingLinear, 0, 2)
	sequence.Hold(probe.visible, true, 500*time.Millisecond)
	sequence.With(probe.terrain, 0, 1, 100*time.Millisecond, EasingLinear, 1, 1)
	sequence.Wait(250 * time.Millisecond)
	sequence.Tween(probe.unitHealth, 10, 7, 400*time.Millisecond, EasingLinear, 0)
	sequence.With(probe.terrain, 0, 1, time.Second, EasingLinear, 0, 1)
	index := sequence.Call(recorder.makeRecording("purge"))
	// A callback has no length, so a tween with it starts with it, and the
	// pan after that tween.
	sequence.With(probe.terrain, 0, 1, 100*time.Millisecond, EasingLinear, 1, 2)
	sequence.Tween(probe.cameraY, 10, 0, time.Second, EasingLinear)
	sequence.Wait(time.Second)
	sequence.With(probe.terrain, 1, 0, time.Second, EasingLinear, 1, 0)
	probe.expectSpans(t, probe.cameraY, []time.Duration{time.Second, 2 * time.Second, 3850 * time.Millisecond, 4850 * time.Millisecond})
	probe.expectSpans(t, probe.terrain, []time.Duration{time.Second, 1300 * time.Millisecond}, 0, 0)
	probe.expectSpans(t, probe.terrain, []time.Duration{time.Second, 1200 * time.Millisecond}, 0, 2)
	probe.expectSpans(t, probe.terrain, []time.Duration{2 * time.Second, 2100 * time.Millisecond}, 1, 1)
	probe.expectSpans(t, probe.terrain, []time.Duration{3750 * time.Millisecond, 3850 * time.Millisecond}, 1, 2)
	probe.expectSpans(t, probe.visible, []time.Duration{2 * time.Second, 2500 * time.Millisecond})
	probe.expectSpans(t, probe.unitHealth, []time.Duration{2750 * time.Millisecond, 3150 * time.Millisecond}, 0)
	probe.expectSpans(t, probe.terrain, []time.Duration{2750 * time.Millisecond, 3750 * time.Millisecond}, 0, 1)
	// With goes alongside the pan, the last override placed, not after the
	// wait.
	probe.expectSpans(t, probe.terrain, []time.Duration{3850 * time.Millisecond, 4850 * time.Millisecond}, 1, 0)
	if index != 1 {
		t.Errorf("the sequence's Call answered index %d, want 1, the second", index)
	}
	probe.runStep(3700 * time.Millisecond)
	recorder.expectCalled(t, "before at 3.7s")
	probe.runStep(50 * time.Millisecond)
	recorder.expectCalled(t, "purge at 3.75s")
}

func TestSequenceFirstWithStartsAtTheSequencesStart(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	sequence := ElevateTimeline(probe.timeline).MakeSequence(time.Second)
	sequence.With(probe.cameraY, 0, 10, time.Second, EasingLinear)
	sequence.Wait(time.Second)
	sequence.Tween(probe.cameraY, 10, 0, time.Second, EasingLinear)
	probe.expectSpans(t, probe.cameraY, []time.Duration{time.Second, 2 * time.Second, 3 * time.Second, 4 * time.Second})
}

func TestSequenceStartedAtEndQueuesAfterWhatPlays(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	timeline.Tween(probe.cameraY, 0, 0, 10, 2*time.Second, EasingLinear)
	probe.runStep(500 * time.Millisecond)
	sequence := timeline.MakeSequence(timeline.End(probe.cameraY))
	sequence.Tween(probe.cameraY, 10, 20, time.Second, EasingLinear)
	probe.expectSpans(t, probe.cameraY, []time.Duration{0, 2 * time.Second, 2 * time.Second, 3 * time.Second})
}

func TestSequencePanicsNamingWhatIsWrong(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	sequence := ElevateTimeline(probe.timeline).MakeSequence(0)
	expectPanic(t, "-1s, which is no gap", func() { sequence.Wait(-time.Second) })
	expectPanic(t, "which is no positive length", func() { sequence.Tween(probe.cameraY, 0, 1, 0, EasingLinear) })
	expectPanic(t, "which is no positive length", func() { sequence.With(probe.cameraY, 0, 1, 0, EasingLinear) })
	expectPanic(t, "which is no positive length", func() { sequence.Hold(probe.cameraY, 0, 0) })
	expectPanic(t, "nil function", func() { sequence.Call(nil) })
}

func TestBuildingASequenceAllocatesNothing(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	// Each round builds a sequence over two Steps and steps past its end, so
	// the timeline stays at the size the first rounds grew it to.
	round := func() {
		sequence := timeline.MakeSequence(timeline.Now())
		sequence.Tween(probe.cameraY, 0, 10, time.Millisecond, EasingLinear)
		sequence.With(probe.terrain, 0, 1, time.Millisecond, EasingLinear, 0, 1)
		sequence.Hold(probe.visible, true, time.Millisecond)
		sequence.Wait(0)
		sequence.Call(countCall)
		step(nil, time.Millisecond, probe.model, probe.timeline)
		step(nil, time.Millisecond, probe.model, probe.timeline)
	}
	round()
	round()
	if allocations := testing.AllocsPerRun(100, round); allocations != 0 {
		t.Fatalf("building a sequence and stepping past it allocated %v times per round", allocations)
	}
}

func TestAProjectionDrainsAnIntegerPropertySmoothly(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	model := probe.model.Get()
	model.Units = []unit{{vitality: vitality{Health: 3}}, {vitality: vitality{Health: 5}}}
	view := probe.timeline.Get()
	timeline := ElevateTimeline(probe.timeline)
	// A hit takes unit 0 from 3 to 2: the model drops at once, and its bar
	// drains from the value shown to the model's new one, read through the
	// projection.
	from, _ := view.Current(probe.unitHealthBar, model, 0)
	model.Units[0].Health = 2
	to, _ := probe.unitHealthBar.Get(model, 0)
	timeline.Tween(probe.unitHealthBar, timeline.Now(), from, to, time.Second, EasingLinear, 0)
	probe.runStep(250 * time.Millisecond)
	probe.expectCurrent(t, probe.unitHealthBar, 2.75, 0)
	expectWalkInIndexOrder(t, "Units[].Health as a bar", view.All(probe.unitHealthBar, model), map[int64]float32{0: 2.75, 1: 5})
	// The property itself is overridden by nothing, so it shows the model's
	// own value.
	probe.expectCurrent(t, probe.unitHealth, 2, 0)
	probe.runStep(time.Second)
	probe.expectCurrent(t, probe.unitHealthBar, 2, 0)
}

func TestAProjectionCrossfadesAnEnumThroughItsOwnInterpolator(t *testing.T) {
	var unitColour Path[game, colour]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		unitColour = MakePath[game, owner](configurator, "Units[].Owner").Project(configurator, func(unitOwner owner) colour { return ownerColours[unitOwner] })
		RegisterInterpolator(configurator, mixColours)
	})
	model := probe.model.Get()
	model.Units = []unit{{Owner: ownerRed}, {}}
	view := probe.timeline.Get()
	timeline := ElevateTimeline(probe.timeline)
	// Blue captures unit 0, whose colour crossfades from red to blue.
	from, _ := view.Current(unitColour, model, 0)
	model.Units[0].Owner = ownerBlue
	to, _ := unitColour.Get(model, 0)
	timeline.Tween(unitColour, timeline.Now(), from, to, time.Second, EasingLinear, 0)
	probe.runStep(250 * time.Millisecond)
	probe.expectCurrent(t, unitColour, colour{R: 0.75, B: 0.25}, 0)
	expectWalkInIndexOrder(t, "Units[].Owner as a colour", view.All(unitColour, model), map[int64]colour{0: {R: 0.75, B: 0.25}, 1: ownerColours[ownerNone]})
	probe.runStep(time.Second)
	probe.expectCurrent(t, unitColour, ownerColours[ownerBlue], 0)
}

func TestAProjectionOfAProjectionComposesThemAndEachShowsOnItsOwn(t *testing.T) {
	var heroHealthBar, heroHealthShare Path[game, float32]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		heroHealthBar = MakePath[game, int32](configurator, "Hero.Health").Project(configurator, func(health int32) float32 { return float32(health) })
		heroHealthShare = heroHealthBar.Project(configurator, func(health float32) float32 { return health / 100 })
	})
	model := probe.model.Get()
	model.Hero.Health = 30
	expectGet(t, "Hero.Health as a share", heroHealthShare, model, 0.3)
	timeline := ElevateTimeline(probe.timeline)
	timeline.Tween(heroHealthBar, timeline.Now(), 50, 30, time.Second, EasingLinear)
	probe.runStep(500 * time.Millisecond)
	probe.expectCurrent(t, heroHealthBar, 40)
	probe.expectCurrent(t, heroHealthShare, 0.3)
}

func TestAProjectionToATypeWithNoInterpolatorTakesOnlyHolds(t *testing.T) {
	var heroHealthLabel Path[game, string]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		heroHealthLabel = MakePath[game, int32](configurator, "Hero.Health").Project(configurator, func(health int32) string { return fmt.Sprint(health, " HP") })
	})
	probe.model.Get().Hero.Health = 2
	timeline := ElevateTimeline(probe.timeline)
	expectPanic(t, `path "Hero.Health" is tweened, but no interpolator tweens its string`, func() {
		timeline.Tween(heroHealthLabel, 0, "3 HP", "2 HP", time.Second, EasingLinear)
	})
	timeline.Hold(heroHealthLabel, 0, "3 HP", time.Second)
	probe.runStep(500 * time.Millisecond)
	probe.expectCurrent(t, heroHealthLabel, "3 HP")
	probe.runStep(time.Second)
	probe.expectCurrent(t, heroHealthLabel, "2 HP")
}

func TestProjectPanicsAfterInit(t *testing.T) {
	var keptConfigurator *kernel.Configurator
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) { keptConfigurator = configurator })
	expectPanic(t, `path "Units[].Health" of model mux.game is projected after Init`, func() {
		probe.unitHealth.Project(keptConfigurator, func(health int32) float64 { return float64(health) })
	})
}

func TestOverrideStateTellsAnActiveOverrideFromAPendingOne(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	model := probe.model.Get()
	model.Units = make([]unit, 3)
	timeline := ElevateTimeline(probe.timeline)
	// Nothing was ever scheduled on the path.
	probe.expectOverrideStates(t, probe.unitHealth, map[int64]OverrideState{0: OverrideStateAbsent})
	// Unit 0's tween starts later, and unit 1's now, but no Step has sampled
	// it. Unit 9 has no element, but a hold on it is overridden all the same.
	timeline.Tween(probe.unitHealth, time.Second, 0, 10, time.Second, EasingLinear, 0)
	timeline.Tween(probe.unitHealth, 0, 0, 10, time.Second, EasingLinear, 1)
	timeline.Hold(probe.unitHealth, 0, 4, 3*time.Second, 9)
	probe.expectOverrideStates(t, probe.unitHealth, map[int64]OverrideState{0: OverrideStatePending, 1: OverrideStatePending, 2: OverrideStateAbsent, 9: OverrideStatePending})
	probe.runStep(500 * time.Millisecond)
	probe.expectOverrideStates(t, probe.unitHealth, map[int64]OverrideState{0: OverrideStatePending, 1: OverrideStateActive, 2: OverrideStateAbsent, 9: OverrideStateActive})
	// A projection's overrides are its own.
	timeline.Tween(probe.unitHealthBar, 0, 0, 1, time.Second, EasingLinear, 2)
	probe.runStep(0)
	probe.expectOverrideStates(t, probe.unitHealthBar, map[int64]OverrideState{2: OverrideStateActive})
	probe.expectOverrideStates(t, probe.unitHealth, map[int64]OverrideState{2: OverrideStateAbsent})
	// A cancelled tween stays active as Current shows it, until the next Step.
	timeline.Cancel(probe.unitHealth, 1)
	probe.expectOverrideStates(t, probe.unitHealth, map[int64]OverrideState{1: OverrideStateActive})
	probe.runStep(time.Second)
	probe.expectOverrideStates(t, probe.unitHealth, map[int64]OverrideState{0: OverrideStateActive, 1: OverrideStateAbsent, 9: OverrideStateActive})
	probe.runStep(2 * time.Second)
	probe.expectOverrideStates(t, probe.unitHealth, map[int64]OverrideState{0: OverrideStateAbsent, 1: OverrideStateAbsent, 9: OverrideStateAbsent})
}

func TestProjectionReadsAndOverrideStateAllocateNothing(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	model := probe.model.Get()
	model.Units = make([]unit, 64)
	timeline := ElevateTimeline(probe.timeline)
	for index := 0; index < 64; index += 2 {
		timeline.Tween(probe.unitHealthBar, 0, 0, 10, time.Hour, EasingLinear, int64(index))
	}
	timeline.Tween(probe.unitHealthBar, time.Hour, 0, 10, time.Hour, EasingLinear, 1)
	probe.runStep(time.Minute)
	view := probe.timeline.Get()
	read := func() {
		terrainSink, _ = probe.unitHealthBar.Get(model, 3)
		terrainSink, _ = view.Current(probe.unitHealthBar, model, 2)
		terrainSink, _ = view.Current(probe.unitHealthBar, model, 3)
		for _, value := range view.All(probe.unitHealthBar, model) {
			terrainSink += value
		}
		overrideStateSink = view.OverrideState(probe.unitHealthBar, 1)
		overrideStateSink = view.OverrideState(probe.unitHealthBar, 2)
		overrideStateSink = view.OverrideState(probe.unitHealthBar, 3)
	}
	read()
	if allocations := testing.AllocsPerRun(100, read); allocations != 0 {
		t.Fatalf("Get, Current and All through a projection, and OverrideState, allocated %v times per read", allocations)
	}
}

// overrideStateSink keeps what the allocation tests read of override states,
// so the compiler keeps the reads.
var overrideStateSink OverrideState

func TestLastEndAnswersWhenEverythingScheduledHasFinished(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.model.Get().Units = make([]unit, 2)
	timeline := ElevateTimeline(probe.timeline)
	expectLastEnd := func(want time.Duration) {
		t.Helper()
		if writingEnd, readingEnd := timeline.LastEnd(), probe.timeline.Get().LastEnd(); writingEnd != want || readingEnd != want {
			t.Errorf("at %v, LastEnd answers %v on the writing side and %v on the reading side, want %v", timeline.Now(), writingEnd, readingEnd, want)
		}
	}
	// With nothing scheduled, it is Now.
	expectLastEnd(0)
	timeline.Tween(probe.cameraY, 0, 0, 10, 2*time.Second, EasingLinear)
	timeline.Hold(probe.unitHealth, time.Second, 4, 2*time.Second, 1)
	expectLastEnd(3 * time.Second)
	// A callback still to come counts by its start, and what it schedules
	// counts once it is called.
	timeline.Call(4*time.Second, func(_ *game, timeline WriteTimeline[game, depth]) {
		timeline.Tween(probe.unitHealth, timeline.Now(), 4, 0, time.Second, EasingLinear, 0)
		timeline.Call(timeline.Now()+2*time.Second, countCall)
	})
	expectLastEnd(4 * time.Second)
	probe.runStep(3500 * time.Millisecond)
	expectLastEnd(4 * time.Second)
	probe.runStep(time.Second)
	expectLastEnd(6500 * time.Millisecond)
	probe.runStep(time.Second)
	expectLastEnd(6500 * time.Millisecond)
	// Once everything has finished, it is Now again.
	probe.runStep(2 * time.Second)
	expectLastEnd(7500 * time.Millisecond)
}

func TestIsIdleOnceNothingPlaysOrWaits(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	expectIdle := func(want bool, when string) {
		t.Helper()
		if writingIdle, readingIdle := timeline.IsIdle(), probe.timeline.Get().IsIdle(); writingIdle != want || readingIdle != want {
			t.Errorf("at %v, %s, IsIdle answers %v on the writing side and %v on the reading side, want %v", timeline.Now(), when, writingIdle, readingIdle, want)
		}
	}
	expectIdle(true, "with nothing ever scheduled")
	timeline.Tween(probe.cameraY, time.Second, 0, 10, time.Second, EasingLinear)
	expectIdle(false, "with a tween to come")
	probe.runStep(1500 * time.Millisecond)
	expectIdle(false, "with a tween playing")
	probe.runStep(time.Second)
	expectIdle(true, "once the tween has ended")
	// A callback come due waits until Step calls it, and what it schedules
	// plays on.
	timeline.Call(timeline.Now(), func(_ *game, timeline WriteTimeline[game, depth]) {
		timeline.Hold(probe.visible, timeline.Now(), true, time.Second)
	})
	expectIdle(false, "with a callback come due")
	probe.runStep(0)
	expectIdle(false, "with the hold the callback scheduled to come")
	probe.runStep(500 * time.Millisecond)
	expectIdle(false, "with the hold playing")
	// A skipped hold shows until the next Step, which samples it no more.
	timeline.Skip()
	expectIdle(false, "after Skip, before the next Step")
	probe.runStep(0)
	expectIdle(true, "at the Step after Skip")
	// So does a cancelled tween.
	timeline.Tween(probe.cameraY, timeline.Now(), 0, 10, time.Second, EasingLinear)
	probe.runStep(0)
	timeline.Cancel(probe.cameraY)
	expectIdle(false, "after Cancel, before the next Step")
	probe.runStep(0)
	expectIdle(true, "at the Step after Cancel")
}

func TestASequenceStartedAtLastEndQueuesBehindEverything(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	probe.model.Get().Units = make([]unit, 2)
	timeline := ElevateTimeline(probe.timeline)
	// The player's move: the camera pans, a unit is hit, and after a pause
	// the turn passes.
	playerMove := timeline.MakeSequence(timeline.LastEnd())
	playerMove.Tween(probe.cameraY, 0, 10, time.Second, EasingLinear)
	playerMove.Tween(probe.unitHealth, 10, 4, time.Second, EasingLinear, 0)
	playerMove.Wait(time.Second)
	playerMove.Call(countCall)
	probe.runStep(500 * time.Millisecond)
	// The AI's move, chosen meanwhile, queues behind the player's, its pause
	// and callback included.
	aiMove := timeline.MakeSequence(timeline.LastEnd())
	aiMove.Tween(probe.unitHealth, 10, 7, time.Second, EasingLinear, 1)
	probe.expectSpans(t, probe.unitHealth, []time.Duration{3 * time.Second, 4 * time.Second}, 1)
}

func TestLastEndAndIsIdleAllocateNothing(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	timeline.Tween(probe.cameraY, 0, 0, 10, time.Second, EasingLinear)
	timeline.Hold(probe.terrain, 0, 5, 2*time.Second, 0, 1)
	timeline.Call(3*time.Second, countCall)
	probe.runStep(500 * time.Millisecond)
	read := func() {
		endSink = timeline.LastEnd()
		isIdleSink = probe.timeline.Get().IsIdle()
	}
	read()
	if endSink != 3*time.Second || isIdleSink {
		t.Fatalf("LastEnd and IsIdle answer %v and %v, want 3s and false", endSink, isIdleSink)
	}
	if allocations := testing.AllocsPerRun(100, read); allocations != 0 {
		t.Fatalf("LastEnd and IsIdle allocated %v times per read", allocations)
	}
}

// isIdleSink keeps what TestLastEndAndIsIdleAllocateNothing reads, beside
// endSink, so the compiler keeps the reads.
var isIdleSink bool

// hitSound is a cue a hit raises, which a job plays as a sound.
type hitSound struct{ Unit int64 }

// searchStart is a cue the end of the player's move raises, which a job
// publishes as an event for the AI to start its search on.
type searchStart struct{ Turn int32 }

// timedCue is a cue Cues answers, and when it was due.
type timedCue[C any] struct {
	due time.Duration
	cue C
}

// expectCues fails t unless the cues of type C on probe's timeline are want,
// each with when it was due, in order.
func expectCues[C comparable](t *testing.T, probe *timelineProbe, want ...timedCue[C]) {
	t.Helper()
	var got []timedCue[C]
	for due, cue := range probe.timeline.Get().Cues[C]() {
		got = append(got, timedCue[C]{due: due, cue: cue})
	}
	if !slices.Equal(got, want) {
		t.Errorf("the %T cues at %v are %v, want %v", *new(C), probe.timeline.Get().Now(), got, want)
	}
}

func TestCuesAnswerWhatTheCallbacksOfTheLastStepRaisedInTheOrderRaised(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	timeline.Call(2*time.Second, func(_ *game, timeline WriteTimeline[game, depth]) {
		timeline.Raise(hitSound{Unit: 2})
		timeline.Raise(searchStart{Turn: 8})
	})
	timeline.Call(time.Second, func(_ *game, timeline WriteTimeline[game, depth]) { timeline.Raise(hitSound{Unit: 1}) })
	probe.runStep(500 * time.Millisecond)
	expectCues[hitSound](t, probe)
	// Each cue is due at its callback's start, though Step calls both at
	// 2.5s, and each type keeps its own.
	probe.runStep(2 * time.Second)
	expectCues(t, probe, timedCue[hitSound]{due: time.Second, cue: hitSound{Unit: 1}}, timedCue[hitSound]{due: 2 * time.Second, cue: hitSound{Unit: 2}})
	expectCues(t, probe, timedCue[searchStart]{due: 2 * time.Second, cue: searchStart{Turn: 8}})
	// The next Step drops them.
	probe.runStep(time.Second)
	expectCues[hitSound](t, probe)
	expectCues[searchStart](t, probe)
}

func TestACueAnUpdateRaisesIsDueAtNowAndReadAfterTheNextStep(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	probe.runStep(time.Second)
	timeline.Raise(hitSound{Unit: 3})
	timeline.Call(1500*time.Millisecond, func(_ *game, timeline WriteTimeline[game, depth]) { timeline.Raise(hitSound{Unit: 4}) })
	// A job reads it before the next Step, and after it, beside the cues
	// that Step's callbacks raise, in the order raised.
	expectCues(t, probe, timedCue[hitSound]{due: time.Second, cue: hitSound{Unit: 3}})
	probe.runStep(time.Second)
	expectCues(t, probe, timedCue[hitSound]{due: time.Second, cue: hitSound{Unit: 3}}, timedCue[hitSound]{due: 1500 * time.Millisecond, cue: hitSound{Unit: 4}})
	probe.runStep(time.Second)
	expectCues[hitSound](t, probe)
}

func TestACallbackSkipPassedRaisesACueDueWhenItWas(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	timeline.Tween(probe.cameraY, 0, 0, 10, 6*time.Second, EasingLinear)
	for _, start := range []time.Duration{time.Second, 5 * time.Second} {
		timeline.Call(start, func(_ *game, timeline WriteTimeline[game, depth]) {
			timeline.Raise(hitSound{Unit: int64(start / time.Second)})
		})
	}
	timeline.Skip()
	probe.runStep(0)
	// Both are raised in the Step at 6s, so a reader tells a sound due 5s
	// ago from one due 1s ago.
	expectCues(t, probe, timedCue[hitSound]{due: time.Second, cue: hitSound{Unit: 1}}, timedCue[hitSound]{due: 5 * time.Second, cue: hitSound{Unit: 5}})
}

func TestACueAnUpdateRaisesAfterACallbackPanickedIsDueAtNow(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	timeline.Call(time.Second, func(_ *game, _ WriteTimeline[game, depth]) { panic("a callback's mistake") })
	// Step's body runs outside a job, so the panic reaches the test.
	expectPanic(t, "a callback's mistake", func() { step(nil, 2*time.Second, probe.model, probe.timeline) })
	timeline.Raise(hitSound{Unit: 1})
	expectCues(t, probe, timedCue[hitSound]{due: 2 * time.Second, cue: hitSound{Unit: 1}})
}

func TestRaisingACueThatIsNotPointerFreePanics(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	expectPanic(t, "a struct { Clip string } cue is raised on model mux.game's timeline, but a cue must be pointer-free", func() {
		ElevateTimeline(probe.timeline).Raise(struct{ Clip string }{Clip: "hit.ogg"})
	})
}

// hitsRaised counts the cues TestRaiseStepAndCuesAllocateNothing reads.
var hitsRaised int64

// raiseHit is a callback that raises a hit and captures nothing, so
// scheduling it allocates nothing.
func raiseHit(_ *game, timeline WriteTimeline[game, depth]) { timeline.Raise(hitSound{Unit: 1}) }

func TestRaiseStepAndCuesAllocateNothing(t *testing.T) {
	probe := spawnTimelineProbe(t, nil)
	timeline := ElevateTimeline(probe.timeline)
	// Each round raises a cue from an update and two from callbacks, steps,
	// and reads them to the end and to a break, so each list stays at the
	// size the first rounds grew it to.
	round := func() {
		timeline.Raise(hitSound{Unit: 1})
		timeline.Call(timeline.Now(), raiseHit)
		timeline.Call(timeline.Now(), raiseHit)
		step(nil, time.Millisecond, probe.model, probe.timeline)
		for _, cue := range probe.timeline.Get().Cues[hitSound]() {
			hitsRaised += cue.Unit
		}
		for _, cue := range probe.timeline.Get().Cues[hitSound]() {
			hitsRaised += cue.Unit
			break
		}
		for range probe.timeline.Get().Cues[searchStart]() {
			hitsRaised++
		}
	}
	round()
	round()
	if hitsRaised != 8 {
		t.Fatalf("two rounds read %d hits, want 8", hitsRaised)
	}
	if allocations := testing.AllocsPerRun(100, round); allocations != 0 {
		t.Fatalf("Raise, Step and Cues allocated %v times per round", allocations)
	}
}

// soundQueue stands in for sfx.Queue: the units whose hits were played, in
// the order played.
type soundQueue struct{ played []int64 }

func TestAJobAfterStepPlaysTheCuesSoundsAndPublishesItsEventsToAnotherPlugin(t *testing.T) {
	var searched []int32
	searchedTurns := make(chan int32, 4)
	ai := testPlugin{name: "ai", init: func(configurator *kernel.Configurator) {
		search := configurator.RegisterTask0(func(_ *kernel.Kernel, event searchStart) kernel.NoResult {
			searchedTurns <- event.Turn
			return kernel.NoResult{}
		})
		configurator.Subscribe(func(_ *kernel.Kernel, executor *kernel.Executor, in kernel.JobHandle, event searchStart) (searchStart, kernel.JobHandle) {
			searched = append(searched, event.Turn)
			return event, executor.Schedule(search, event).Handle()
		})
	}}
	var queue kernel.Read[*soundQueue]
	var playCues *kernel.Task[kernel.NoArg, kernel.NoResult]
	probe := spawnTimelineProbe(t, func(configurator *kernel.Configurator) {
		configurator.InitResource(&soundQueue{})
		queue = declare[kernel.Read[*soundQueue]](configurator)
		// The job holds the timeline's read lock and the queue's write lock,
		// neither of which Step needs beyond the timeline it already holds.
		playCues = configurator.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, timeline kernel.Read[Timeline[game, depth]], queue kernel.Write[*soundQueue]) kernel.NoResult {
			for _, cue := range timeline.Get().Cues[hitSound]() {
				queue.Get().played = append(queue.Get().played, cue.Unit)
			}
			for _, cue := range timeline.Get().Cues[searchStart]() {
				k.Publish(cue)
			}
			return kernel.NoResult{}
		})
	}, ai)
	// A frame steps the game and then plays the cues the Step raised, in one
	// batch, as a game's handler of gfx.RenderEvent schedules them.
	runFrame := func(delta time.Duration) {
		probe.harness.run(func(executor *kernel.Executor) kernel.JobHandle {
			stepped := executor.Schedule(probe.muxTasks.Step, delta)
			return executor.Schedule(playCues, kernel.NoArg{}, stepped.Handle()).Handle()
		})
	}
	writeTimeline := ElevateTimeline(probe.timeline)
	writeTimeline.Call(time.Second, func(_ *game, timeline WriteTimeline[game, depth]) { timeline.Raise(hitSound{Unit: 1}) })
	writeTimeline.Call(2*time.Second, func(model *game, timeline WriteTimeline[game, depth]) {
		timeline.Raise(hitSound{Unit: 2})
		timeline.Raise(searchStart{Turn: model.Turn})
		timeline.Raise(hitSound{Unit: 3})
	})
	probe.model.Get().Turn = 4
	runFrame(500 * time.Millisecond)
	runFrame(2 * time.Second)
	// The sounds were played, and the event reached the AI's handler, in the
	// frame the callbacks were called in, in the order raised.
	if !slices.Equal(queue.Get().played, []int64{1, 2, 3}) || !slices.Equal(searched, []int32{4}) {
		t.Fatalf("the frame played hits %v and published searches %v, want [1 2 3] and [4]", queue.Get().played, searched)
	}
	if turn := <-searchedTurns; turn != 4 {
		t.Fatalf("the AI's task searched turn %d, want 4", turn)
	}
	runFrame(time.Second)
	if !slices.Equal(queue.Get().played, []int64{1, 2, 3}) || !slices.Equal(searched, []int32{4}) {
		t.Fatalf("a frame after played hits %v and published searches %v, want no more", queue.Get().played, searched)
	}
}
