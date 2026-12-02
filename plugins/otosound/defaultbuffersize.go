//go:build !darwin && !js

package otosound

import "time"

// defaultBufferSize is the buffer a zero Config.BufferSize means everywhere
// but macOS: 10 ms, which v1's spike ran for 12 s on Windows with no underrun.
// macOS needs more; see defaultbuffersize_darwin.go.
const defaultBufferSize = 10 * time.Millisecond
