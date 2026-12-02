//go:build darwin

package otosound

import "time"

// wantDefaultBufferSize is the buffer a zero Config.BufferSize means on
// macOS, where 10 ms plays as noise.
const wantDefaultBufferSize = 40 * time.Millisecond
