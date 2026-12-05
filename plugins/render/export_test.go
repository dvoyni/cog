package render

import (
	"testing"
	"time"
)

// FrameState is the private frame state, for render's tests to read what Init
// made of Config.
type FrameState = frameState

// TemporaryIdleFrames answers how many frames something pooled may go unused
// before render frees it.
func (s *frameState) TemporaryIdleFrames() int { return s.temporaryIdleFrames }

// TemporaryChunkSize answers the size in bytes of an arena chunk.
func (s *frameState) TemporaryChunkSize() uint64 { return s.temporaryChunkSize }

// AssetTable is the private asset table, for render's tests to lock.
type AssetTable = assetTable

// AcquireMippedTexture makes a texture of descriptor and requests its mips,
// as a load with Mipmaps is once written, for render's tests of
// 2D-array and cube textures, which no file loads yet; it panics when gfx
// refuses it.
func (f Frame) AcquireMippedTexture(descriptor TextureDescriptor) Texture {
	table := f.table.Get()
	texture, err := table.addTexture(f.device.Get(), descriptor.fillDefaults())
	if err != nil {
		panic(err)
	}
	f.state.Get().mips.request(texture)
	return texture
}

// InspectionCallEvent is the private event arming a call of
// render_inspection, for render's tests to see each call armed.
type InspectionCallEvent = inspectionCallEvent

// SetInspectionWaitLimit has render_inspection wait at most limit for a frame until t
// ends, and answers the limit it waits by default, so a test of the limit
// takes milliseconds.
func SetInspectionWaitLimit(t testing.TB, limit time.Duration) time.Duration {
	defaultLimit := inspectionWaitLimit
	inspectionWaitLimit = limit
	t.Cleanup(func() { inspectionWaitLimit = defaultLimit })
	return defaultLimit
}
