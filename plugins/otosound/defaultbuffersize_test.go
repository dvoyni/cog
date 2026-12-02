//go:build !darwin && !js

package otosound

import "time"

// wantDefaultBufferSize is the buffer a zero Config.BufferSize means here.
const wantDefaultBufferSize = 10 * time.Millisecond
