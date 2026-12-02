package metronome

import (
	"context"
	"fmt"
	"sync"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// PluginName is metronome's plugin name.
const PluginName kernel.PluginName = "metronome"

// Plugin is metronome: it runs one goroutine per track its Config declares,
// between Start and Stop, each publishing its track's beats. It is listed
// before the plugins handling those beats, so it stops last.
type Plugin struct {
	clock  Clock
	tracks []*track
	// mutex guards each track's settling state and the walk of the steps once
	// asked, which settleChanged is broadcast on.
	mutex         sync.Mutex
	settleChanged sync.Cond
	// pauseState is the pause state the PauseControl resource acts on, which
	// the track goroutines walk the steps once asked through.
	pauseState *pauseState
	stop       chan struct{}
	trackGroup sync.WaitGroup
}

// Config is metronome's part of the kernel's config, under PluginName. A
// kernel spawned without one gets the zero Config.
type Config struct {
	// Clock is where metronome reads time and whose timers its tracks wait
	// on. Nil is a WallClock: monotonic time, with the epoch at Start.
	Clock Clock
	// Tracks are the tracks metronome paces, each made by NewTrack.
	Tracks []Track
}

// NewPlugin returns metronome. It is configured by its Config, given to Init.
func NewPlugin() *Plugin {
	plugin := &Plugin{}
	plugin.settleChanged.L = &plugin.mutex
	return plugin
}

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies answers none: metronome reads no other plugin's resource.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init takes the clock and the tracks from config, a *Config or nil, installs
// the clock as the Clock resource, builds each track's state, and installs the
// PauseControl resource over the tracks. It binds metronome_time, a
// capability.Func acting on the same pause state, with BindSocketIfDeclared,
// so a kernel that lists no mcp runs without it. A config of another type, or
// two tracks of one name or of one event type, is a composition error, and
// panics naming the tracks.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	metronomeConfig := kernel.PluginConfigOrDefault[Config](config)
	p.clock = metronomeConfig.Clock
	if p.clock == nil {
		p.clock = NewWallClock()
	}
	configurator.InitResource[Clock](p.clock)
	for _, declared := range metronomeConfig.Tracks {
		for _, t := range p.tracks {
			if t.name == declared.name {
				panic(fmt.Sprintf("metronome: two tracks named %q, of %v and %v", declared.name, t.eventType, declared.eventType))
			}
			if t.eventType == declared.eventType {
				panic(fmt.Sprintf("metronome: tracks %q and %q both of %v", t.name, declared.name, declared.eventType))
			}
		}
		signals := make([]*kernel.Signal, max(declared.settings.MaxInFlight, 1))
		for i := range signals {
			signals[i] = kernel.NewSignal()
		}
		p.tracks = append(p.tracks, &track{
			name:         declared.name,
			eventType:    declared.eventType,
			settings:     declared.settings,
			nextDeadline: declared.settings.Step + declared.settings.MinInterval,
			signals:      signals,
			publish:      declared.newPublish(),
			pause:        trackPause{changed: make(chan struct{}, 1)},
		})
	}
	p.pauseState = &pauseState{clock: p.clock, tracks: p.tracks, mutex: &p.mutex, settleChanged: &p.settleChanged}
	configurator.InitResource[PauseControl](pauseControl{state: p.pauseState})
	configurator.BindSocketIfDeclared(capability.Func(timeName, timeDescription, p.pauseState.answerTime))
	return nil
}

// Start starts the default clock's epoch and one goroutine per track, each
// publishing its track's beats on it, and hands the clock its wait callback.
// On a ManualClock it gives each variable track a timer that fires only at
// the end of an Advance or a Jump.
//
// It first finds each track's reference track, every track being declared by
// then. A track interpolating against no fixed-step track is a composition
// error, and panics.
func (p *Plugin) Start(kernel *kernel.Kernel) error {
	for _, t := range p.tracks {
		if t.settings.InterpolateAgainst == nil {
			continue
		}
		for _, reference := range p.tracks {
			if reference.eventType == t.settings.InterpolateAgainst && reference.settings.Step > 0 {
				t.reference = reference
			}
		}
		if t.reference == nil {
			panic(fmt.Sprintf("metronome: track %q of %v interpolates against %v, not a fixed-step track", t.name, t.eventType, t.settings.InterpolateAgainst))
		}
	}
	if clock, ok := p.clock.(*WallClock); ok {
		clock.start()
	}
	p.stop = make(chan struct{})
	manual, isManual := p.clock.(*ManualClock)
	for _, t := range p.tracks {
		if isManual && t.settings.Step == 0 {
			t.timer = manual.newVariableTimer()
		} else {
			t.timer = p.clock.NewTimer()
		}
		t.timer.Reset(t.nextDeadline)
		p.mutex.Lock()
		t.running = true
		p.mutex.Unlock()
		p.trackGroup.Add(1)
		go t.run(p, kernel)
	}
	p.clock.SetWaitCallback(p.wait)
	return nil
}

// Stop takes the wait callback back from the clock, then signals every track
// goroutine and joins them, so no beat is published after it returns. It does
// not wait on beats in flight, which the kernel finishes.
func (p *Plugin) Stop(kernel *kernel.Kernel) error {
	p.clock.SetWaitCallback(nil)
	close(p.stop)
	p.trackGroup.Wait()
	return nil
}

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }

// wait is the clock's wait callback: it returns once every track has settled,
// none with a beat in flight nor owing one, or with ctx's error if ctx ends
// first. A track not running, or paused, counts as settled; a track resumed
// does not, until its goroutine has shifted its deadlines.
func (p *Plugin) wait(ctx context.Context) error {
	return waitUntil(ctx, &p.mutex, &p.settleChanged, p.settled)
}

// settled answers whether every track has settled. The caller holds the
// mutex.
func (p *Plugin) settled() bool {
	now := p.clock.Now()
	for _, t := range p.tracks {
		if !t.running {
			continue
		}
		paused, spentPaused := t.pause.load()
		if paused {
			continue
		}
		if t.paused || spentPaused != t.spentPaused || t.inFlightCount > 0 || t.owes(now) {
			return false
		}
	}
	return true
}

// waitUntil returns once done answers true, or with ctx's error if ctx ends
// first. done is asked with mutex held, at first and each time changed is
// broadcast, which ctx's end also does.
func waitUntil(ctx context.Context, mutex *sync.Mutex, changed *sync.Cond, done func() bool) error {
	// A context that is never done needs no waking, and Advance waits on one
	// every step: skipping AfterFunc keeps that wait from allocating.
	if ctx.Done() != nil {
		stopWaking := context.AfterFunc(ctx, func() {
			mutex.Lock()
			defer mutex.Unlock()
			changed.Broadcast()
		})
		defer stopWaking()
	}
	mutex.Lock()
	defer mutex.Unlock()
	for !done() {
		if err := ctx.Err(); err != nil {
			return err
		}
		changed.Wait()
	}
	return nil
}
