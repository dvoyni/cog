package metronome

// timeName is the name metronome binds its capability under, which the broker
// prefixes with metronome's: the agent calls metronome_time.
const timeName = "time"

// timeDescription is the prose an agent reads to decide whether to call
// metronome_time, and how. It names what a reader would otherwise get wrong:
// that only the tracks named stop, that resuming catches nothing up, and that a
// step outliving the call goes on.
const timeDescription = "Pause, resume or step once the game's tracks, each by its name, and read where " +
	"every track is. A track is a source of beats the game declares, such as `update`, which moves the " +
	"game, and `render`, which draws it. Every answer, `status`'s included, lists each track's name, " +
	"kind, step, whether it is paused, whether the application's suspend holds it, and its last `tick`, the number a snapshot of that beat reports.\n\n" +
	"`pause` stops only the tracks named, and answers once their last beats have finished: pause `update` and leave `render` beating, and the window " +
	"keeps drawing the paused game, can still be captured and inspected, and does not look hung. " +
	"`resume` lets them run again from exactly where they stopped: the time spent paused does not exist " +
	"for them, so nothing catches up. Pausing a paused track or resuming a running one changes nothing.\n\n" +
	"`stepOnce` pauses the tracks named, if they run, moves them on by `times` steps of the first track " +
	"named (default 1, at most 600), and answers once their beats have finished, `beats` saying how many " +
	"the first track published. With a fixed-step track first, the other tracks named publish what falls " +
	"due in that span, so stepping `update` then `render` moves the game and draws it. With a variable " +
	"track first, every track named must be variable, and each beats `times` times without moving any " +
	"time: stepping `render` alone draws the paused game again while `update` holds still. A step that " +
	"outlasts the call goes on publishing; `status` shows where it got to.\n\n" +
	"Use it to take an observation nothing moved underneath, or to hold a key for exactly one step: press " +
	"it, step once, release it, step once. Nothing resumes the game when you disconnect: a paused track " +
	"stays paused until something resumes it."

// TimeRequest is metronome_time's request: what to do, and to which tracks.
type TimeRequest struct {
	// Action is pause, resume, stepOnce or status.
	Action string `json:"action" jsonschema:"one of pause, resume, stepOnce or status"`
	// Tracks names the tracks pause, resume and stepOnce act on; status
	// ignores it.
	Tracks []string `json:"tracks,omitempty" jsonschema:"the tracks pause, resume and stepOnce act on, by name; for stepOnce the first counts the steps, and a variable first steps variable tracks alone"`
	// Times is how many steps of the first track named stepOnce moves the
	// tracks on by, or, with a variable track first, how many times each
	// beats: zero is 1, at most 600. The other actions ignore it.
	Times int `json:"times,omitempty" jsonschema:"stepOnce: how many steps of the first track named; default 1, at most 600"`
}

// TimeResponse is metronome_time's answer: every track as the call left it.
type TimeResponse struct {
	// Tracks is every track, in the order Config.Tracks declares them.
	Tracks []TrackEntry `json:"tracks" jsonschema:"every track, as the call left it"`
	// Beats is how many beats the first track named published during the
	// call; zero for status.
	Beats int `json:"beats" jsonschema:"how many beats the first track named published during this call"`
}

// TrackEntry is one track, in TimeResponse.
type TrackEntry struct {
	Name string `json:"name" jsonschema:"the track's name, by which every action names it"`
	// Kind is fixedStep or variable.
	Kind string `json:"kind" jsonschema:"fixedStep, each beat standing for the same step, or variable, each for the time since the last"`
	// Step is a fixed-step track's Settings.Step, in seconds.
	Step float64 `json:"step" jsonschema:"a fixed-step track's step, the time each beat stands for, in seconds; zero on a variable track"`
	// MinInterval is a variable track's Settings.MinInterval, in seconds.
	MinInterval float64 `json:"minInterval" jsonschema:"a variable track's least time between beats, in seconds, zero for none; zero on a fixed-step track"`
	Paused      bool    `json:"paused" jsonschema:"whether the track is paused by pause or stepOnce"`
	// Suspended is whether the application's suspend alone holds the track
	// paused.
	Suspended bool `json:"suspended" jsonschema:"whether the track is paused only because the application is suspended, in the background; it beats again once the application comes back"`
	// Tick is the tick of the track's last beat; zero before the first.
	Tick uint64 `json:"tick" jsonschema:"the tick of the track's last beat, zero before its first"`
}
