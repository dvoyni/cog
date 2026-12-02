package sfx

import (
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// voicesName is the name sfx binds its capability under, which the broker
// prefixes with sfx's: the agent calls sfx_voices.
const voicesName = "voices"

// voicesDescription is the prose an agent reads to decide whether to call
// sfx_voices, its one verb, %d, the number of endings the ring holds. It
// names what a reader handed the answer without it would get wrong: a zero
// audibility read as a volume, an azimuth of 90 everywhere read as sounds
// that really are beside the listener, and a device that is not ready read as
// a frozen game.
const voicesDescription = "List every sound the game is playing right now, plus the last %d that " +
	"ended, the listener they are heard from, the audio device, and each bus whose volume is not 1. " +
	"Use it when the game looks stuck or unchanged on screen but may be waiting on a sound, when you " +
	"need to know whether an alarm, a voice line or a cue actually played, or when you want to check " +
	"a sound you triggered was audible rather than merely started.\n\n" +
	"Each playing sound reports its clip's path, its bus, how far through its clip it is, in seconds, " +
	"and **audibility**: the gain the game actually derived, after its own volume, its bus's volume, " +
	"the distance falloff and the cone. A sound with `audibility: 0` is playing and cannot be heard, " +
	"which is a different bug from one that never played. A positional sound also reports its " +
	"position, its distance from the listener and its bearing as `azimuth` and `elevation` in " +
	"degrees; `azimuth: 90` on every sound at once means the listener is oriented wrongly, not that " +
	"everything is to the right.\n\n" +
	"A one-shot is usually over before you can look, so read `endings`, oldest first: each says which " +
	"clip ended, why (`finished`, `stopped`, `stolen` by the voice cap, `failed` to load, or " +
	"`released`), and the `flushCount` of the flush it ended in; the answer's own `flushCount` is the " +
	"last flush's, so the two say how many flushes ago it was. `voicesInUse` against `maxVoices` " +
	"tells you the game is at its cap and sounds are being stolen.\n\n" +
	"If `device.ready` is false nothing is audible at all, and the game is still running normally: " +
	"playheads advance and sounds still end on time whether or not anyone can hear them.\n\n" +
	"It describes the last flush and never changes the game: two calls with no flush between them " +
	"answer the same."

// voicesRequest is what an agent sends sfx_voices: nothing, since the answer,
// at most Config.MaxVoices voices and Config.EndingsHeld endings, is small
// enough to come back whole.
type voicesRequest struct{}

// voicesResponse is sfx_voices's answer, as of the last flush: what is
// playing, what just ended, where it is heard from, and whether anything
// could be heard at all, which are different answers. Its lists are never
// nil, so an empty one crosses as one and says "none" rather than vanishing.
type voicesResponse struct {
	// FlushCount is the count of the last flush, 1 at the first, which every
	// figure here describes.
	FlushCount uint64 `json:"flushCount"`
	// Voices is every live voice, in slot order.
	Voices []liveVoiceEntry `json:"voices"`
	// VoicesInUse and MaxVoices are LiveVoices' Len and Cap, read under one
	// lock: a game at its cap is one where sounds are being stolen.
	VoicesInUse int `json:"voicesInUse"`
	MaxVoices   int `json:"maxVoices"`
	// Listener is where every distance and bearing is from.
	Listener listenerAnswer `json:"listener"`
	// Device is whether anything is audible at all.
	Device deviceAnswer `json:"device"`
	// Endings is the ring's endings, oldest first, so that with Voices every
	// voice ever played is answered: it is live, or it is here, until the
	// ring has written over it.
	Endings []endingEntry `json:"endings"`
	// Buses is each bus whose volume is not 1, in bus order.
	Buses []busVolumeEntry `json:"buses"`
}

// makeVoicesResponse answers sfx_voices's answer from the views and the ring
// of endings, copying what it reads, so the answer shares no memory with
// them.
func makeVoicesResponse(voices liveVoices, heardFrom listener, device deviceView, buses busVolumes, lastEndings *endingRing) voicesResponse {
	front, up := heardFrom.resolveAxes()
	response := voicesResponse{
		FlushCount:  lastEndings.flushCount,
		Voices:      make([]liveVoiceEntry, 0, voices.Len()),
		VoicesInUse: voices.Len(),
		MaxVoices:   voices.Cap(),
		Listener:    listenerAnswer{Position: heardFrom.position, Forward: front, Up: up},
		Device: deviceAnswer{
			Ready:               device.device.Ready,
			Name:                device.device.Name,
			SampleRate:          device.device.SampleRate,
			Channels:            device.device.Channels,
			LatencyMilliseconds: float64(device.device.Latency) / float64(time.Millisecond),
		},
		Endings: slices.AppendSeq(make([]endingEntry, 0, len(lastEndings.entries)), lastEndings.all()),
		Buses:   []busVolumeEntry{},
	}
	for entry := range voices.All() {
		response.Voices = append(response.Voices, makeLiveVoiceEntry(entry, heardFrom.position, front, up))
	}
	for bus, volume := range buses.volumes {
		if volume != 1 {
			response.Buses = append(response.Buses, busVolumeEntry{Bus: Bus(bus), Volume: volume})
		}
	}
	return response
}

// liveVoiceEntry is one live voice as sfx_voices answers it. It carries no
// handle, since an agent can do nothing with one, and no gain matrix, whose
// pan its bearing says in a form a reader acts on.
type liveVoiceEntry struct {
	// Path is the path of the voice's clip.
	Path string `json:"path"`
	// Bus is the bus the voice plays on, Master being 0.
	Bus Bus `json:"bus"`
	// Playhead is where the voice is in its clip, and Duration the clip's
	// length, zero while the voice waits on its clip, both in seconds and
	// flush-accurate.
	Playhead float64 `json:"playhead"`
	Duration float64 `json:"duration"`
	// Loop is whether the voice repeats rather than ending, and Paused
	// whether its playhead is stopped, by its own option or by the pause of
	// every voice.
	Loop   bool `json:"loop"`
	Paused bool `json:"paused"`
	// Audibility is the voice's gain before panning, as VoiceEntry's is: a
	// voice at full volume on a bus at zero, or far behind its falloff, is
	// playing and inaudible.
	Audibility float32 `json:"audibility"`
	// Position, Distance, Azimuth and Elevation are a positional voice's
	// alone, absent on one heard centred, so a voice dead ahead still
	// answers a present zero: where it is, in the game's units, how far from
	// the listener, and its bearing from it in degrees, ahead being azimuth
	// 0, the right +90 and overhead elevation +90.
	Position  m.Maybe[m.Vec3]  `json:"position,omitzero"`
	Distance  m.Maybe[float32] `json:"distance,omitzero"`
	Azimuth   m.Maybe[float32] `json:"azimuth,omitzero"`
	Elevation m.Maybe[float32] `json:"elevation,omitzero"`
}

// makeLiveVoiceEntry answers voice, as LiveVoices shows it, as sfx_voices
// answers it, its bearing from a listener at listenerAt whose axes are front
// and up computed by the equations the flush ran, against the listener and
// position the flush left, so it is the bearing the flush panned by.
func makeLiveVoiceEntry(voice VoiceEntry, listenerAt, front, up m.Vec3) liveVoiceEntry {
	entry := liveVoiceEntry{
		Path:       voice.Path,
		Bus:        voice.Bus,
		Playhead:   voice.Playhead.Seconds(),
		Duration:   voice.Duration.Seconds(),
		Loop:       voice.Options.Loop.Or(false),
		Paused:     voice.Paused,
		Audibility: voice.Audibility,
	}
	if position, positional := voice.Options.Position.Get(); positional {
		azimuth, elevation := computeAzimuthElevation(position, listenerAt, front, up)
		entry.Position = m.Some(position)
		entry.Distance = m.Some(voice.Distance)
		entry.Azimuth = m.Some(float32(azimuth))
		entry.Elevation = m.Some(float32(elevation))
	}
	return entry
}

// listenerAnswer is the listener as sfx_voices answers it: where it stands,
// and the axes its orientation turns forward and up to, which make an
// unrotated listener one glance: forward -Z, up +Y.
type listenerAnswer struct {
	Position m.Vec3 `json:"position"`
	Forward  m.Vec3 `json:"forward"`
	Up       m.Vec3 `json:"up"`
}

// deviceAnswer is the device as sfx_voices answers it, from DeviceView: ready
// or not, which backend got it, and its rate, channels and latency, absent
// until it is ready, the latency in milliseconds.
type deviceAnswer struct {
	Ready               bool    `json:"ready"`
	Name                string  `json:"name"`
	SampleRate          int     `json:"sampleRate,omitempty"`
	Channels            int     `json:"channels,omitempty"`
	LatencyMilliseconds float64 `json:"latencyMilliseconds,omitempty"`
}

// busVolumeEntry is a bus whose volume is not 1, and its volume.
type busVolumeEntry struct {
	Bus    Bus     `json:"bus"`
	Volume float32 `json:"volume"`
}
