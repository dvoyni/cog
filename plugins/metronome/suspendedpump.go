package metronome

import (
	"time"

	"github.com/dvoyni/cog/kernel"
)

// defaultSuspendedPumpInterval is Config.SuspendedPumpInterval when it is
// zero.
const defaultSuspendedPumpInterval = 100 * time.Millisecond

// suspendedPumpEvent is what the suspended pump publishes, each time platform's
// pump is due while the application is suspended; its one handler schedules
// the pump.
type suspendedPumpEvent struct{}

// suspendedPump runs platform's pump while the application is suspended,
// every interval, on a goroutine of its own between Start and Stop: a game
// runs the pump on a track's beat, and the suspend pauses that track, so
// without it the resume would never be read. It publishes one event at a
// time, the next once the last one's jobs have finished. armed, deadline and
// inFlight are guarded by the plugin's mutex.
type suspendedPump struct {
	interval time.Duration
	timer    Timer
	signal   *kernel.Signal
	// armed is whether the timer is armed, which it is while the
	// application is suspended, and deadline when it fires.
	armed    bool
	deadline time.Duration
	// inFlight is whether an event published has jobs not finished, armed
	// on signal.
	inFlight bool
}

// newSuspendedPump answers a suspended pump publishing every interval on a
// timer of clock's.
func newSuspendedPump(interval time.Duration, clock Clock) *suspendedPump {
	return &suspendedPump{interval: interval, timer: clock.NewTimer(), signal: kernel.NewSignal()}
}

// run is the suspended pump's goroutine. It waits on its timer, on its event
// in flight, on a change of the suspend, and on stop. While the application
// is suspended it keeps its timer armed and publishes its event once the
// timer has fired and no event is in flight, rearming it interval later; once
// the application comes back it stops the timer, until the plugin stops.
func (s *suspendedPump) run(p *Plugin, k *kernel.Kernel) {
	defer p.goroutineGroup.Done()
	defer s.timer.Stop()
	fired := false
	for {
		var inFlight <-chan struct{}
		if s.inFlight {
			inFlight = s.signal.C()
		}
		finished := false
		select {
		case <-s.timer.C():
			fired = true
		case <-inFlight:
			finished = true
		case <-p.pauseState.suspendChanged:
		case <-p.stop:
			return
		}
		var publish bool
		publish, fired = s.publishDue(p, fired, finished)
		if publish {
			_, out := k.Publish(suspendedPumpEvent{})
			k.Notify(s.signal, out)
		}
	}
}

// publishDue takes the end of the event in flight, when finished, brings the
// timer in line with the suspend, and answers whether an event is due: the
// timer has fired, the application is still suspended, and no event is in
// flight, which then marks one in flight and rearms the timer. It also
// answers whether a fire is still owed, one received while an event was in
// flight; a fire received before the timer is stopped or first armed no
// longer counts. It broadcasts settleChanged where the pump may have settled.
func (s *suspendedPump) publishDue(p *Plugin, fired, finished bool) (publish, stillFired bool) {
	p.mutex.Lock()
	defer p.mutex.Unlock()
	if finished {
		s.inFlight = false
		p.settleChanged.Broadcast()
	}
	switch suspended := p.pauseState.suspended; {
	case !suspended:
		if s.armed {
			s.timer.Stop()
			s.armed = false
			p.settleChanged.Broadcast()
		}
		return false, false
	case !s.armed:
		s.rearm(p.clock.Now())
		p.settleChanged.Broadcast()
		return false, false
	case !fired || s.inFlight:
		return false, fired
	}
	s.inFlight = true
	s.rearm(p.clock.Now())
	return true, false
}

// settled answers whether the suspended pump has followed the suspend and
// has nothing in flight nor due at now, by the clock. The caller holds the
// plugin's mutex.
func (s *suspendedPump) settled(suspended bool, now time.Duration) bool {
	return s.armed == suspended && !s.inFlight && !(s.armed && now >= s.deadline)
}

// rearm arms the timer interval after now. The caller holds the plugin's
// mutex.
func (s *suspendedPump) rearm(now time.Duration) {
	s.armed = true
	s.deadline = now + s.interval
	s.timer.Reset(s.deadline)
}
