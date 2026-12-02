package sfx_test

import (
	"encoding/json"
	"fmt"
	"math"
	"reflect"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/sfx"
)

// agentPlugin stands in for mcp in sfx's tests: it makes a capability.Caller
// in Init, which declares mcp's socket so sfx binds its capability, and keeps
// the kernel in Start, for callVoices to call it in.
type agentPlugin struct {
	caller *capability.Caller
	kernel *kernel.Kernel
}

func (*agentPlugin) Name() kernel.PluginName { return "agent" }

func (*agentPlugin) Dependencies() []kernel.PluginName { return nil }

func (p *agentPlugin) Init(configurator *kernel.Configurator, _ any) error {
	p.caller = capability.NewCaller(configurator)
	return nil
}

func (p *agentPlugin) Start(k *kernel.Kernel) error {
	p.kernel = k
	return nil
}

func (*agentPlugin) Stop(*kernel.Kernel) error { return nil }

func (*agentPlugin) Destroy() error { return nil }

// callVoices calls sfx_voices once, as an agent does, and fails the test when
// it does not answer.
func callVoices(t *testing.T, agent *agentPlugin) sfx.VoicesResponse {
	t.Helper()
	response, err := agent.caller.Call[sfx.VoicesResponse](agent.kernel, sfx.PluginName, "voices", sfx.VoicesRequest{})
	if err != nil {
		t.Fatalf("sfx_voices answered %v", err)
	}
	return response
}

// socketPlugin declares mcp's socket in the broker's place and keeps it, so a
// test reads what sfx bound to it.
type socketPlugin struct {
	socket kernel.Socket[capability.Socket]
}

func (*socketPlugin) Name() kernel.PluginName { return "mcp" }

func (*socketPlugin) Dependencies() []kernel.PluginName { return nil }

func (p *socketPlugin) Init(configurator *kernel.Configurator, _ any) error {
	p.socket = configurator.DeclareSocket[capability.Socket](true)
	return nil
}

func (*socketPlugin) Start(*kernel.Kernel) error { return nil }

func (*socketPlugin) Stop(*kernel.Kernel) error { return nil }

func (*socketPlugin) Destroy() error { return nil }

// sfx offers an agent one capability, and it only looks: its parts are one
// answer to one question, and split, an agent would take three calls to learn
// it heard nothing because there is no device. Its description says what a
// reader handed the numbers without it gets wrong, and how many endings it
// holds, which Config.EndingsHeld sets.
func TestSfxOffersOneReadOnlyCapabilityThatSaysWhatAReaderGetsWrong(t *testing.T) {
	for _, test := range []struct {
		endingsHeld int
		want        string
	}{
		{0, "last 32 that ended"},
		{8, "last 8 that ended"},
	} {
		t.Run(fmt.Sprint(test.endingsHeld), func(t *testing.T) {
			mcp := &socketPlugin{}
			newHarness(t, &sfx.Config{EndingsHeld: test.endingsHeld}, mcp)

			var offered []capability.Socket
			for _, entry := range mcp.socket.Entries() {
				if entry.Plugin == sfx.PluginName {
					offered = append(offered, entry.Value)
				}
			}
			if len(offered) != 1 {
				t.Fatalf("sfx offers %d capabilities, want 1", len(offered))
			}
			voices := offered[0]
			if voices.Name() != "voices" || !voices.ReadOnly() {
				t.Errorf("sfx offers %q, read-only %t, want voices, read-only", voices.Name(), voices.ReadOnly())
			}
			if voices.RequestType() != reflect.TypeFor[sfx.VoicesRequest]() || voices.ResponseType() != reflect.TypeFor[sfx.VoicesResponse]() {
				t.Errorf("voices takes %v and answers %v", voices.RequestType(), voices.ResponseType())
			}
			for _, said := range []string{
				test.want,
				"`audibility: 0` is playing and cannot be heard",
				"`azimuth: 90` on every sound at once means the listener is oriented wrongly",
				"`voicesInUse` against `maxVoices`",
				"If `device.ready` is false",
				"playheads advance and sounds still end on time",
				"never changes the game",
			} {
				if !strings.Contains(voices.Description(), said) {
					t.Errorf("the description never says %q", said)
				}
			}
		})
	}
}

// Nothing is playing and there is no device are different answers, which move
// on their own: a silent game with a working device, a game playing into a
// device it has not got, and its playhead advancing through it all.
func TestNothingIsPlayingAndThereIsNoDeviceAreDifferentAnswers(t *testing.T) {
	backend := &fakeBackend{}
	agent := &agentPlugin{}
	h := newFakeHarness(t, backend, agent)

	h.Step()
	silent := callVoices(t, agent)
	if len(silent.Voices) != 0 || silent.VoicesInUse != 0 || silent.MaxVoices != 64 {
		t.Fatalf("a game that played nothing answers %d voices, %d of %d in use", len(silent.Voices), silent.VoicesInUse, silent.MaxVoices)
	}
	if !silent.Device.Ready || silent.Device.Name != "fake" || silent.Device.SampleRate != 48000 || silent.Device.Channels != 2 || silent.Device.LatencyMilliseconds != 10 {
		t.Fatalf("the device answers %+v, want the fake one, ready, its latency in milliseconds", silent.Device)
	}

	backend.setReady(false)
	play(h)
	playing := callVoices(t, agent)
	if len(playing.Voices) != 1 || playing.VoicesInUse != 1 {
		t.Fatalf("one play answers %d voices, %d in use", len(playing.Voices), playing.VoicesInUse)
	}
	if playing.Device.Ready || playing.Device.Name != "fake" {
		t.Fatalf("the device went away and answers %+v", playing.Device)
	}

	h.Step()
	later := callVoices(t, agent)
	if later.Voices[0].Playhead <= playing.Voices[0].Playhead {
		t.Fatalf("the playhead sat at %v with no device, and it advances whether anyone hears it or not", later.Voices[0].Playhead)
	}
	if later.FlushCount != 3 {
		t.Fatalf("the answer counts %d flushes, want the 3 stepped", later.FlushCount)
	}
}

// Audibility is the point of the tool: the scalar before panning, which an
// orbit at one radius does not move while the bearing beside it travels from
// one ear to the other. Read off the gain matrix, it would tell an agent a
// sound beside the listener is louder than the same sound in front of it.
func TestTheAnswerReportsTheDerivedGainAndNeverThePan(t *testing.T) {
	agent := &agentPlugin{}
	h := newHarness(t, nil, agent)

	const radius = 5
	voice := playWith(h, sfx.VoiceOptions{Loop: m.Some(true), Position: m.Some(m.Vec3{Z: -radius})})
	first := callVoices(t, agent).Voices[0]
	if first.Audibility <= 0 || first.Audibility >= 1 {
		t.Fatalf("a voice %v away is audible at %v, and the falloff is doing nothing", radius, first.Audibility)
	}

	var hardLeft, hardRight bool
	for degrees := 6; degrees < 360; degrees += 6 {
		radians := float64(degrees) * math.Pi / 180
		position := m.Vec3{X: float32(math.Sin(radians) * radius), Z: float32(-math.Cos(radians) * radius)}
		h.Record(func(queue sfx.Queue) { queue.SetVoice(voice, sfx.VoiceOptions{Position: m.Some(position)}) })
		h.Step()

		entry := callVoices(t, agent).Voices[0]
		if !isClose(entry.Audibility, first.Audibility) {
			t.Fatalf("%v degrees round the orbit the voice is audible at %v, want %v at every point", degrees, entry.Audibility, first.Audibility)
		}
		if !isClose(entry.Distance.Or(0), radius) {
			t.Fatalf("%v degrees round the orbit the voice is %v away, want %v", degrees, entry.Distance.Or(0), radius)
		}
		azimuth := entry.Azimuth.Or(0)
		hardLeft = hardLeft || isClose(azimuth, -90)
		hardRight = hardRight || isClose(azimuth, 90)
	}
	if !hardLeft || !hardRight {
		t.Fatalf("the orbit reached hard left %t and hard right %t, want both: a constant audibility proves nothing if the bearing never moved", hardLeft, hardRight)
	}
}

// The failure the bearing is answered to catch: a 2D game that never rotated
// its listener has every sprite with a positive X hard right, whatever its Y,
// while every other field looks normal. An agent reading azimuth 90 on every
// voice sees it at once.
func TestAnUnrotatedListenerShowsAsTheSameBearingOnEveryVoice(t *testing.T) {
	agent := &agentPlugin{}
	h := newHarness(t, nil, agent)

	h.Record(func(queue sfx.Queue) {
		for _, at := range []m.Vec3{{X: 1}, {X: 3, Y: -50}, {X: 0.5, Y: 200}} {
			queue.Play(clipPath, 0, sfx.VoiceOptions{Position: m.Some(at)})
		}
	})
	h.Step()

	response := callVoices(t, agent)
	if len(response.Voices) != 3 {
		t.Fatalf("three plays answer %d voices", len(response.Voices))
	}
	for index, entry := range response.Voices {
		if !isClose(entry.Azimuth.Or(0), 90) {
			t.Errorf("voice %d, spread across the screen, is at azimuth %v, want the 90 an unrotated listener gives each", index, entry.Azimuth.Or(0))
		}
	}
	if listener := response.Listener; listener.Position != (m.Vec3{}) || listener.Forward != (m.Vec3{Z: -1}) || listener.Up != (m.Vec3{Y: 1}) {
		t.Errorf("the listener answers %+v, want at the origin facing -Z with +Y up", listener)
	}
}

// A voice heard centred has no position, distance or bearing, which are
// absent rather than zero, while a positional voice dead ahead answers a
// present zero; both survive JSON as they read here, since omitzero on an
// absent value and a present zero is where a field quietly vanishes.
func TestABearingIsAbsentOnANonPositionalVoiceAndPresentAtZero(t *testing.T) {
	agent := &agentPlugin{}
	h := newHarness(t, nil, agent)

	h.Record(func(queue sfx.Queue) {
		queue.Play(clipPath, 0, sfx.VoiceOptions{Volume: m.Some[float32](0.5)})
		queue.Play(clipPath, 0, sfx.VoiceOptions{Position: m.Some(m.Vec3{Z: -1})})
	})
	h.Step()

	response := callVoices(t, agent)
	click, ahead := response.Voices[0], response.Voices[1]
	if click.Position.Present() || click.Distance.Present() || click.Azimuth.Present() || click.Elevation.Present() {
		t.Fatalf("a non-positional voice answers a place: %+v", click)
	}
	if azimuth, present := ahead.Azimuth.Get(); !present || !isClose(azimuth, 0) {
		t.Fatalf("a voice dead ahead answers azimuth %v, want a present 0", ahead.Azimuth)
	}

	document, err := json.Marshal(response)
	if err != nil {
		t.Fatalf("marshalling the answer: %v", err)
	}
	var wire struct {
		Voices []map[string]any `json:"voices"`
	}
	if err := json.Unmarshal(document, &wire); err != nil {
		t.Fatalf("reading the answer back: %v", err)
	}
	for _, field := range []string{"position", "distance", "azimuth", "elevation"} {
		if _, carried := wire.Voices[0][field]; carried {
			t.Errorf("a non-positional voice crosses the wire carrying %q", field)
		}
		if _, carried := wire.Voices[1][field]; !carried {
			t.Errorf("a voice dead ahead crosses the wire without %q", field)
		}
	}
}

// An agent's question is rarely "is it sounding now" but "did the alarm
// sound", and a one-shot over between two calls is invisible to the live
// voices. The ring answers it, stamped with the flush it ended in.
func TestAOneShotThatEndedBetweenTwoLooksIsStillInTheRing(t *testing.T) {
	agent := &agentPlugin{}
	h := newHarness(t, nil, agent)

	play(h)
	for step := 2; step <= endsOnStep; step++ {
		h.Step()
	}

	response := callVoices(t, agent)
	if len(response.Voices) != 0 {
		t.Fatalf("the one-shot is over and the answer still holds %d voices", len(response.Voices))
	}
	want := []sfx.EndingEntry{{Path: clipPath, Reason: "finished", FlushCount: endsOnStep}}
	if !slices.Equal(response.Endings, want) || response.FlushCount != endsOnStep {
		t.Fatalf("the ring holds %+v at flush %d, want %+v at flush %d", response.Endings, response.FlushCount, want, endsOnStep)
	}
}

// The ring tells finished from stolen, two different bugs, and the cap is the
// other half of that answer: a game at its cap is one where sounds are being
// stolen.
func TestTheRingAndTheCapTellAStolenSoundFromAFinishedOne(t *testing.T) {
	agent := &agentPlugin{}
	h := newHarness(t, &sfx.Config{MaxVoices: 1}, agent)

	play(h)
	if response := callVoices(t, agent); response.VoicesInUse != 1 || response.MaxVoices != 1 {
		t.Fatalf("one voice on a cap of one answers %d of %d", response.VoicesInUse, response.MaxVoices)
	}

	play(h)
	response := callVoices(t, agent)
	if response.VoicesInUse != 1 || response.MaxVoices != 1 {
		t.Fatalf("a steal left %d of %d in use, and a steal nets to none", response.VoicesInUse, response.MaxVoices)
	}
	want := []sfx.EndingEntry{{Path: clipPath, Reason: "stolen", FlushCount: 2}}
	if !slices.Equal(response.Endings, want) {
		t.Fatalf("the ring holds %+v, want %+v", response.Endings, want)
	}
}

// The ring holds the last Config.EndingsHeld endings, zero meaning 32, and
// loses the oldest, answered in the order they happened.
func TestTheRingHoldsTheLastEndingsHeldAndLosesTheOldest(t *testing.T) {
	for _, test := range []struct {
		endingsHeld int
		heldCount   int
	}{
		{0, 32},
		{4, 4},
	} {
		t.Run(fmt.Sprint(test.endingsHeld), func(t *testing.T) {
			agent := &agentPlugin{}
			h := newHarness(t, &sfx.Config{EndingsHeld: test.endingsHeld}, agent)

			const playedCount = 40
			var voices []sfx.Voice
			h.Record(func(queue sfx.Queue) {
				for range playedCount {
					voices = append(voices, queue.Play(clipPath, 0, sfx.VoiceOptions{}))
				}
			})
			h.Step()
			// One stop a flush, so the flush an ending is stamped with names
			// it: voice i ends in flush i+2.
			for _, voice := range voices {
				h.Record(func(queue sfx.Queue) { queue.Stop(voice) })
				h.Step()
			}

			response := callVoices(t, agent)
			if len(response.Endings) != test.heldCount {
				t.Fatalf("the ring holds %d endings after %d, want %d", len(response.Endings), playedCount, test.heldCount)
			}
			for index, ending := range response.Endings {
				if want := uint64(playedCount + 2 - test.heldCount + index); ending.FlushCount != want || ending.Reason != "stopped" {
					t.Fatalf("ending %d is %+v, want stopped in flush %d: the ring is out of order or kept the wrong end", index, ending, want)
				}
			}
		})
	}
}

// A released voice is in the ring under the path of the clip it played,
// though its slot is cleared before the endings are published.
func TestTheRingNamesTheClipOfAReleasedVoice(t *testing.T) {
	agent := &agentPlugin{}
	h := newHarness(t, nil, agent)
	h.Mount(drumPath, readFixtureClip(t))

	h.Record(func(queue sfx.Queue) {
		queue.Play(clipPath, 0, sfx.VoiceOptions{Loop: m.Some(true)})
		queue.Play(drumPath, 0, sfx.VoiceOptions{Loop: m.Some(true)})
	})
	h.Step()
	h.Record(func(queue sfx.Queue) { queue.Release(clipPath) })
	h.Step()

	response := callVoices(t, agent)
	want := []sfx.EndingEntry{{Path: clipPath, Reason: "released", FlushCount: 2}}
	if !slices.Equal(response.Endings, want) {
		t.Fatalf("the ring holds %+v, want %+v", response.Endings, want)
	}
	if len(response.Voices) != 1 || response.Voices[0].Path != drumPath {
		t.Fatalf("the answer holds %+v, want the drum alone", response.Voices)
	}
}

// Every voice played is answered exactly once, live or in the ring, whatever
// ended it: finished, run past its end by a seek, stopped, stolen at the cap,
// losing at it, or released. The ring's endings are the VoiceEndedEvents a
// game subscribes to, in their order.
func TestEveryVoiceIsLiveOrInTheRing(t *testing.T) {
	agent := &agentPlugin{}
	h := newHarness(t, &sfx.Config{MaxVoices: 4}, agent)
	clip := readFixtureClip(t)
	paths := make([]string, 12)
	for index := range paths {
		paths[index] = fmt.Sprintf("clips/%d.ogg", index)
		h.Mount(paths[index], clip)
	}

	// Each step's plays are ranked against the table the step before left,
	// so a step that frees slots plays nothing.
	voices := map[string]sfx.Voice{}
	steps := []func(queue sfx.Queue){
		func(queue sfx.Queue) {
			voices[paths[0]] = queue.Play(paths[0], 0, sfx.VoiceOptions{Priority: m.Some(1), Loop: m.Some(true)})
			voices[paths[1]] = queue.Play(paths[1], 0, sfx.VoiceOptions{Priority: m.Some(1), Loop: m.Some(true)})
			voices[paths[2]] = queue.Play(paths[2], 0, sfx.VoiceOptions{Priority: m.Some(1)})
			voices[paths[3]] = queue.Play(paths[3], 0, sfx.VoiceOptions{})
		},
		// The first steals the one-shot a band down, the second outranks
		// nothing and loses.
		func(queue sfx.Queue) {
			queue.Play(paths[4], 0, sfx.VoiceOptions{})
			queue.Play(paths[5], 0, sfx.VoiceOptions{})
		},
		func(queue sfx.Queue) {
			queue.Stop(voices[paths[0]])
			queue.Release(paths[1])
			queue.Seek(voices[paths[2]], clipDuration)
		},
		// Three take the freed slots, and the one a band up steals the
		// oldest a band down.
		func(queue sfx.Queue) {
			queue.Play(paths[6], 0, sfx.VoiceOptions{})
			queue.Play(paths[7], 0, sfx.VoiceOptions{})
			queue.Play(paths[8], 0, sfx.VoiceOptions{})
			queue.Play(paths[9], 0, sfx.VoiceOptions{Priority: m.Some(1), Loop: m.Some(true)})
		},
		func(queue sfx.Queue) {
			queue.Play(paths[10], 0, sfx.VoiceOptions{})
			queue.Play(paths[11], 0, sfx.VoiceOptions{})
		},
	}
	for _, step := range steps {
		h.Record(step)
		h.Step()
	}
	for range endsOnStep {
		h.Step()
	}

	response := callVoices(t, agent)
	if want := uint64(len(steps) + endsOnStep); response.FlushCount != want {
		t.Fatalf("the answer counts %d flushes, want the %d stepped", response.FlushCount, want)
	}
	answeredCounts := map[string]int{}
	for _, entry := range response.Voices {
		answeredCounts[entry.Path]++
	}
	for _, ending := range response.Endings {
		answeredCounts[ending.Path]++
	}
	for _, path := range paths {
		if answeredCounts[path] != 1 {
			t.Errorf("%s is answered %d times, live or in the ring, want exactly once", path, answeredCounts[path])
		}
	}
	var published, kept []string
	for _, ending := range h.Endings() {
		published = append(published, ending.Reason.String())
	}
	for _, ending := range response.Endings {
		kept = append(kept, ending.Reason)
	}
	if !slices.Equal(kept, published) {
		t.Errorf("the ring holds endings %v, want the %v published", kept, published)
	}
	for _, reason := range []string{"finished", "stopped", "stolen", "released"} {
		if !slices.Contains(kept, reason) {
			t.Errorf("no voice ended %s: %v", reason, kept)
		}
	}
	if len(response.Voices) != 1 || response.Voices[0].Path != paths[9] || response.VoicesInUse != 1 {
		t.Errorf("the answer holds %+v, %d in use, want the looping voice a band up alone", response.Voices, response.VoicesInUse)
	}
}

// The answer holds what the last flush left of everything else an agent
// asks about: each voice's clip, bus, playhead, duration, loop and pause, the
// listener where the game put it, and each bus whose volume is not 1.
func TestTheAnswerHoldsTheVoicesTheListenerAndTheBusesOffUnity(t *testing.T) {
	agent := &agentPlugin{}
	h := newHarness(t, nil, agent)

	h.Record(func(queue sfx.Queue) {
		queue.Play(clipPath, 0, sfx.VoiceOptions{Bus: m.Some(busMusic), Loop: m.Some(true), Paused: m.Some(true)})
		queue.SetBus(busMusic, 0.5)
		queue.SetBus(busEffects, 1)
		queue.SetListener(sfx.ListenerOptions{Position: m.Some(m.Vec3{X: 2}), Orientation: m.Some(m.QuatRotationX(-math.Pi / 2))})
	})
	h.Step()

	response := callVoices(t, agent)
	if len(response.Voices) != 1 {
		t.Fatalf("one play answers %d voices", len(response.Voices))
	}
	music := response.Voices[0]
	if music.Path != clipPath || music.Bus != busMusic || !music.Loop || !music.Paused || music.Playhead != 0 || music.Duration != clipDuration.Seconds() || !isClose(music.Audibility, 0.5) {
		t.Errorf("the voice answers %+v, want the paused looping music at its head, at its bus's 0.5", music)
	}
	if !slices.Equal(response.Buses, []sfx.BusVolumeEntry{{Bus: busMusic, Volume: 0.5}}) {
		t.Errorf("the buses off unity are %+v, want the music's at 0.5 alone", response.Buses)
	}
	listener := response.Listener
	if listener.Position != (m.Vec3{X: 2}) || !isClose(listener.Forward.Y, -1) || !isClose(listener.Up.Z, -1) {
		t.Errorf("the listener answers %+v, want at X 2, turned a quarter about X to face -Y with -Z up", listener)
	}
}

// The answer describes the last flush and causes none: calls with no step
// between them answer the same, and hand the backend nothing.
func TestTheAnswerCostsNoFlush(t *testing.T) {
	agent := &agentPlugin{}
	seam := &seam{}
	h := newHarness(t, nil, agent, seamPlugin{seam: seam})

	playWith(h, sfx.VoiceOptions{Position: m.Some(m.Vec3{X: 1})})
	before := callVoices(t, agent)
	emittedCount := len(seam.emitted())
	for range 5 {
		if again := callVoices(t, agent); !reflect.DeepEqual(again, before) {
			t.Fatalf("a second call answered %+v, want the same %+v", again, before)
		}
	}
	if after := len(seam.emitted()); after != emittedCount {
		t.Fatalf("five calls handed the backend %d flushes' changes, want none", after-emittedCount)
	}
}
