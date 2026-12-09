//go:build !darwin && !js

package otosound

import "time"

// defaultBufferSize is the buffer a zero Config.BufferSize means everywhere
// but macOS: 10 ms, which v1's spike ran for 12 s on Windows with no underrun.
// macOS needs more; see defaultbuffersize_darwin.go. On Android the player
// holds four of it, and a value under three quarters of the device's smallest
// stream buffer leaves part of every read silent; see
// playerbuffermultiplier_android.go.
const defaultBufferSize = 10 * time.Millisecond
