//go:build darwin

package otosound

import "time"

// defaultBufferSize is the buffer a zero Config.BufferSize means on macOS.
//
// It is longer than elsewhere because oto's AudioQueue driver splits the
// buffer into four AudioQueue buffers, and at 10 ms each is 120 frames, which
// the device plays as noise and the game as silence. v1 measured it on an M2
// Pro's speakers in 2026-11 with a 440 Hz sine: 10 ms noise; 20, 40 and 60 ms
// and oto's own default clean. 40 ms leaves headroom over the smallest clean
// size for a device thread that shares the machine with a game.
const defaultBufferSize = 40 * time.Millisecond
