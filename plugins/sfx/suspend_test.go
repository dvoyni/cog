package sfx_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/sfx"
	"github.com/dvoyni/cog/plugins/sfx/sfxtest"
)

// The suspend pauses every voice at once, in a flush of its own, since it
// pauses the track the game flushes on, and then lets the device rest; the
// resume's flush resumes every voice, and then wakes the device. Neither
// moves a playhead, so the music resumes on the sample it stopped on.
func TestTheSuspendPausesEveryVoiceAndTheResumeResumesItOnTheSameSample(t *testing.T) {
	seam := &seam{}
	h := newHarness(t, nil, seamPlugin{seam: seam})

	voice := play(h)
	h.Step()
	h.Suspend()
	emitted := seam.emitted()
	wantOnlyUpdates(t, emitted[len(emitted)-1], true, 0)
	if got, want := seam.suspended(), []seamSuspend{{suspended: true, emitCount: len(emitted)}}; !slices.Equal(got, want) {
		t.Fatalf("the suspend told the device %v, want %v, after the flush pausing the voices", got, want)
	}
	suspended, _ := readLiveVoice(h, voice)
	if !suspended.Paused || suspended.Playhead != 2*sfxtest.StepInterval {
		t.Fatalf("suspended, the voice reads paused %v at %v, want paused at %v", suspended.Paused, suspended.Playhead, 2*sfxtest.StepInterval)
	}

	h.Resume()
	emitted = seam.emitted()
	wantOnlyUpdates(t, emitted[len(emitted)-1], false, 0)
	if got, want := seam.suspended(), []seamSuspend{{suspended: true, emitCount: len(emitted) - 1}, {suspended: false, emitCount: len(emitted)}}; !slices.Equal(got, want) {
		t.Fatalf("the resume told the device %v, want %v", got, want)
	}
	h.Step()
	resumed, _ := readLiveVoice(h, voice)
	if resumed.Paused || resumed.Playhead != 3*sfxtest.StepInterval {
		t.Fatalf("once back, the voice reads paused %v at %v, want playing at %v", resumed.Paused, resumed.Playhead, 3*sfxtest.StepInterval)
	}
}

// The game's pause is its own: a game that paused before the suspend, behind
// a menu, finds its music still paused once back, and the resume restates no
// voice.
func TestTheGamesPauseOutlastsTheResume(t *testing.T) {
	seam := &seam{}
	h := newHarness(t, nil, seamPlugin{seam: seam})

	voice := play(h)
	setPaused(h, true)
	h.Suspend()
	h.Resume()
	emitted := seam.emitted()
	wantOnlyUpdates(t, emitted[len(emitted)-2], true)
	wantOnlyUpdates(t, emitted[len(emitted)-1], true)
	if entry, _ := readLiveVoice(h, voice); !entry.Paused {
		t.Fatal("once back, a voice the game paused reads playing")
	}
	setPaused(h, false)
	if entry, _ := readLiveVoice(h, voice); entry.Paused {
		t.Fatal("the game's pause ended, and the voice reads paused")
	}
}

// A game playing on through the suspend, as a music player would, turns it
// off: no flush of sfx's own, and the device left awake.
func TestPlayingWhileSuspendedIgnoresTheSuspend(t *testing.T) {
	seam := &seam{}
	h := newHarness(t, &sfx.Config{PlayWhileSuspended: true}, seamPlugin{seam: seam})

	voice := play(h)
	emittedBefore := len(seam.emitted())
	h.Suspend()
	if got := len(seam.emitted()); got != emittedBefore {
		t.Fatalf("the suspend flushed %d times, want none", got-emittedBefore)
	}
	if entry, _ := readLiveVoice(h, voice); entry.Paused {
		t.Fatal("suspended, a voice playing while suspended reads paused")
	}
	h.Resume()
	if got := seam.suspended(); len(got) != 0 {
		t.Fatalf("the device was told %v, want nothing", got)
	}
}
