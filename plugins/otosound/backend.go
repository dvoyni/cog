//go:build !js

package otosound

import (
	"slices"
	"time"

	"github.com/dvoyni/cog/plugins/sfx"
)

// backend is otosound's sfx.BackendSocket, the flush side of the seam, over
// the plugin, which holds the state it works on. sfx calls it from its Start
// and from the flush alone, one call at a time; what it shares with the
// device goroutine crosses through the plugin's atomics.
type backend struct {
	plugin *Plugin
}

// Voices sizes the handoff ring, the mixer's voice table and the table of
// each slot's read-ahead for n slots, an n of zero or less taken as one, and
// only then starts the device goroutine, which starts this kernel's player
// over the mixer: the mixer must exist complete before anything can pull a
// block out of it. It takes the device synchronously, since that does not
// wait for it, and so settles the settings in force and the rate every clip
// is converted to and the mixer produces: it asks the machine whether it has
// an output device and, if it does, takes the process's oto context or
// creates it. A retry on the device goroutine never moves the rate settled
// here, since the rate is the context's, fixed when it was created. The
// player is started on the device goroutine, which waits for the context to
// be ready and then sets the Device ready, at the rate and buffer size in
// force. It never blocks or fails the game: a device that cannot be taken,
// or whose player cannot start, leaves the Device not ready, is logged once
// as a warning, and is retried every Config.DeviceRetry.
func (b backend) Voices(n int) {
	voiceCount := max(n, 1)
	b.plugin.mixer = makeMixer(newHandoffRing(b.plugin.config.RingDepth, voiceCount), voiceCount, b.plugin.outputSampleRate)
	b.plugin.readAheads = make([]*readAhead, voiceCount)
	settings, err := b.plugin.deviceGoroutine.take()
	if err == nil {
		b.plugin.outputSampleRate = settings.sampleRate
		b.plugin.mixer.outputSampleRate = settings.sampleRate
	}
	b.plugin.deviceGoroutine.start(settings, err)
}

// Emit copies one flush's changes, which are sfx's and valid only for the
// call, into the staging changes, in the order the seam states: the stops
// first, each halting the slot's read-ahead, then the starts, each ClipID
// resolved to the clip it names while the clip table is still the flush
// side's own, and a start on a streamed clip given its read-ahead ring, then
// the updates, then the destroys, each moving its clip out of the table to be held until the mixer
// has passed it. Stops come before starts because a steal puts both in one
// flush's changes, and recorded the other way round the stop would fade out
// the voice that had just replaced it.
//
// It then publishes the staging changes onto the handoff ring, or, when the
// ring is full, leaves them for the next Emit to merge into, and lets go of
// every destroyed clip the mixer has passed. It never waits on the mixer.
//
// While no player pulls the ring, it records and publishes nothing, halts
// every slot's read-ahead and opens none, empties the staging changes a lost
// device left, and lets go at once of every
// destroyed clip and every one still held: sfx restates every live voice as
// a start when the device turns ready, so nothing is lost, and a ring nobody
// drains holds nothing and keeps no clip alive. It is called only after
// Voices, and panics before.
func (b backend) Emit(changes *sfx.FlushChanges) {
	ring := b.plugin.mixer.ring
	if ring == nil {
		panic("otosound: Emit was called before Voices")
	}
	staging := ring.staging
	if !ring.pulled.Load() {
		// No voice is audible while nothing pulls, so no read-ahead fills a
		// ring anything reads: every slot's is halted, and none is opened.
		for slot := range b.plugin.readAheads {
			b.haltReadAhead(sfx.VoiceSlot(slot))
		}
		// Each list is cleared before it is truncated: a clip left in its
		// spare capacity would keep its samples alive.
		clear(staging.operations)
		staging.operations = staging.operations[:0]
		for _, clipID := range changes.Destroys {
			delete(b.plugin.clips, clipID)
		}
		clear(b.plugin.releases)
		b.plugin.releases = b.plugin.releases[:0]
		return
	}
	// Staging changes left over hold what a full ring did not take, so this
	// Emit merges into them: the one case in which an update coalesces.
	merging := len(staging.operations) > 0
	for _, slot := range changes.Stops {
		staging.record(operation{kind: operationKindStop, slot: slot}, merging)
		b.haltReadAhead(slot)
	}
	for index := range changes.Starts {
		start := &changes.Starts[index]
		clip := b.plugin.clips[start.Clip]
		staging.record(operation{
			kind:   operationKindStart,
			slot:   start.Slot,
			clipID: start.Clip,
			clip:   clip,
			ring:   b.openReadAhead(start.Slot, clip, start.Offset, start.Loop),
			offset: start.Offset,
			loop:   start.Loop,
			params: start.Params,
		}, merging)
	}
	for _, update := range changes.Updates {
		staging.record(operation{kind: operationKindUpdate, slot: update.Slot, params: update.Params}, merging)
	}
	for _, clipID := range changes.Destroys {
		clip, installed := b.plugin.clips[clipID]
		if !installed {
			continue
		}
		delete(b.plugin.clips, clipID)
		staging.record(operation{kind: operationKindDestroy, clipID: clipID}, merging)
		// The staging changes go out as the sequence published counts now,
		// however many full-ring publishes they wait through first.
		b.plugin.releases = append(b.plugin.releases, clipRelease{clip: clip, sequence: ring.published.Load()})
	}
	ring.publish()
	// A clip whose changes the mixer has not applied yet is let go a flush or
	// two later, the price of the flush never waiting. While no mixer has
	// drained the ring, nothing is mid-copy out of anything, so every clip is
	// let go at once rather than held against a counter nothing moves.
	// DeleteFunc clears the slice behind what it keeps: a clip left in its
	// spare capacity would keep its samples alive.
	pulled := ring.pulled.Load()
	applied := ring.applied.Load()
	b.plugin.releases = slices.DeleteFunc(b.plugin.releases, func(release clipRelease) bool {
		return !pulled || release.sequence < applied
	})
}

// Device answers the Device as it is now: one atomic load and a copy, cheap
// enough to poll every flush.
func (b backend) Device() sfx.Device { return *b.plugin.status.Load() }

// Prepare answers not done and prepares the clip on a goroutine of its own,
// off both the flush and the device thread: a clip whose decoded size is
// within Config.DecodedClipLimit is decoded there, once, and converted to
// the rate the mixer produces, and the encoded bytes, otosound's from the
// call on, are let go behind it. The clip still answers its source's facts,
// its rate among them, never the device's. Its completion,
// the prepared clip or the error, comes back under token through
// TakePrepared. A clip over the limit streams: its completion keeps the
// bytes, and its voices decode them on read-aheads of their own. The
// prepare's errors are ErrNotOggVorbis, ErrNoStreamFormat and
// ErrNoStreamLength, a length that reads zero among them.
func (b backend) Prepare(token any, encoded []byte) (sfx.PreparedClip, bool, error) {
	decodedClipLimit := b.plugin.config.DecodedClipLimit
	outputSampleRate := b.plugin.outputSampleRate
	b.plugin.prepareGoroutines.Go(func() {
		completion := sfx.Prepared{Token: token}
		// A failed prepare hands sfx a nil clip, never a typed nil, which sfx
		// would install rather than report.
		if clip, err := prepareClip(encoded, decodedClipLimit, outputSampleRate); err != nil {
			completion.Err = err
		} else {
			completion.Clip = clip
		}
		b.plugin.finishedPreparesMutex.Lock()
		defer b.plugin.finishedPreparesMutex.Unlock()
		b.plugin.finishedPrepares = append(b.plugin.finishedPrepares, completion)
	})
	return nil, false, nil
}

// Suspend asks the device goroutine to suspend the process's oto context, so
// the device rests while the application is suspended, or to resume it, and
// returns at once: the goroutine follows it at its next wake, which it
// wakes. While suspended, nothing pulls the handoff ring, so an Emit merges
// into the staging changes once the ring is full, as it does behind a slow
// mixer.
func (b backend) Suspend(suspended bool) { b.plugin.deviceGoroutine.requestSuspend(suspended) }

// TakePrepared answers the prepares that finished since the last call, and
// clears them.
func (b backend) TakePrepared() []sfx.Prepared {
	b.plugin.finishedPreparesMutex.Lock()
	defer b.plugin.finishedPreparesMutex.Unlock()
	taken := b.plugin.finishedPrepares
	b.plugin.finishedPrepares = nil
	return taken
}

// Install mints the clip's ID, non-zero and never repeating, and keeps the
// clip in the clip table under it. A clip otosound's own Prepare did not make
// is refused with errNotOurClip.
func (b backend) Install(prepared sfx.PreparedClip) (sfx.ClipID, error) {
	clip, ours := prepared.(*preparedClip)
	if !ours || clip == nil {
		return 0, errNotOurClip
	}
	b.plugin.lastClipID++
	b.plugin.clips[b.plugin.lastClipID] = clip
	return b.plugin.lastClipID, nil
}

// openReadAhead opens the read-ahead of a start on clip in slot, when clip
// streams, and answers the ring its voice reads, nil for a resident clip. It
// first halts the read-ahead the start replaces: a steal is a stop and a
// start, and a recovery restates every live voice as a start, and each would
// leave a read-ahead filling a ring nothing reads again. On the flush it
// allocates the ring and starts a goroutine, the streamed tier's cost per
// voice; the decoder's open and seek are the goroutine's, so neither the
// flush nor the device thread pays for them.
func (b backend) openReadAhead(slot sfx.VoiceSlot, clip *preparedClip, offset time.Duration, loop bool) *readAheadRing {
	if slot < 0 || int(slot) >= len(b.plugin.readAheads) {
		return nil
	}
	b.haltReadAhead(slot)
	if clip == nil || !clip.streams() {
		return nil
	}
	ringFrames := int(b.plugin.config.ReadAhead.Seconds() * float64(b.plugin.outputSampleRate))
	openedReadAhead := newReadAhead(clip, offset, loop, ringFrames)
	refillWait := b.plugin.config.RefillWait
	b.plugin.readAheadGoroutines.Go(func() { openedReadAhead.fill(refillWait) })
	b.plugin.readAheads[slot] = openedReadAhead
	return openedReadAhead.ring
}

// haltReadAhead halts slot's read-ahead, if it has one, and forgets it,
// without waiting for its goroutine.
func (b backend) haltReadAhead(slot sfx.VoiceSlot) {
	if slot < 0 || int(slot) >= len(b.plugin.readAheads) || b.plugin.readAheads[slot] == nil {
		return
	}
	b.plugin.readAheads[slot].halt()
	b.plugin.readAheads[slot] = nil
}
