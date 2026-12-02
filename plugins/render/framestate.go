package render

import (
	"sync"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
)

// frameState is the private resource of the frames in flight: what render
// keeps from one frame to the next. Every job reads it.
type frameState struct {
	// temporaryIdleFrames is how many frames something pooled may go unused
	// before render frees it, and temporaryChunkSize the size in bytes of an
	// arena chunk, a multiple of 4: Config's, or their defaults.
	temporaryIdleFrames int
	temporaryChunkSize  uint64
	reporter
	// temporaryTextures is the pool AcquireTemporaryTexture hands out from,
	// arena the chunks temporary buffers are blocks of, listStates what
	// command lists keep while they record, and staging the buffers
	// readbacks are copied into.
	temporaryTextures texturePool
	arena             temporaryArena
	listStates        commandListStatePool
	staging           stagingPool
	// mips generates the mip levels of textures in render's own command
	// list.
	mips mipGenerator
	// passTimer times the passes of the frames recorded while pass timings
	// are on.
	passTimer passTimer
	// mutex guards frame, gfx's frame being recorded, or the last one
	// recorded once gfx has flushed it, which gfx then refuses encoders for,
	// and frameTick, the Tick of its beat.
	mutex     sync.Mutex
	frame     gfx.Frame
	frameTick uint64
}

// setRecordingFrame keeps frame, of the beat whose Tick is tick, as the frame
// being recorded.
func (s *frameState) setRecordingFrame(frame gfx.Frame, tick uint64) {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	s.frame = frame
	s.frameTick = tick
}

// deliverReadback delivers readback, which gfx has mapped or failed to map,
// as status says, each delivery in a publication of its own through k: a
// timed frame's pass timings, read from device, publishing
// passTimingsDeliveryEvent, and inspectionDeliveryEvent when the frame's
// inspection waits for them, which timings not read deliver too, without
// them; or a user's readback, publishing readbackDeliveryEvent.
func (s *frameState) deliverReadback(k *kernel.Kernel, readback Readback, status ReadbackStatus, device gfx.Device) {
	beat, timings, timed := s.passTimer.deliver(readback, status, device, &s.staging, s.reporter)
	if !timed {
		k.Publish(readbackDeliveryEvent{delivered: ReadbackEvent{Readback: readback, Status: status}})
		return
	}
	if timings != nil {
		k.Publish(passTimingsDeliveryEvent{beat: beat})
	}
	if s.inspector.addPassTimings(beat, timings) {
		k.Publish(inspectionDeliveryEvent{beat: beat})
	}
}

// recordingFrame answers the frame being recorded, or the last one recorded.
func (s *frameState) recordingFrame() gfx.Frame {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	return s.frame
}

// recordingTick answers the Tick of the beat of the frame being recorded, or
// of the last one recorded; zero before the first.
func (s *frameState) recordingTick() uint64 {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	return s.frameTick
}
