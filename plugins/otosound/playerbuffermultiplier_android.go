//go:build android

package otosound

// playerBufferMultiplier is how many buffers in force the player holds on
// Android: four.
//
// oto's Oboe driver asks the stream for a capacity of the buffer in force,
// and reads three times the stream's buffer from oto at once, while oto mixes
// only what the player holds and leaves the rest of the read silent. The
// stream's buffer is the capacity asked for, raised to the device's floor:
// twice its HAL burst on a fast track. On a moto g06 in 2026-12, whose burst
// is 256 frames, 10 ms is 480 frames raised to 512, a read of 1536 frames,
// and a player holding the 480 of the buffer alone played 31% of the audio
// and silence for the rest, heard as a low roar. Four buffers, 1920 frames,
// hold the read with a quarter to spare. A buffer under three quarters of the
// device's floor leaves part of every read silent again: 10 ms does on a
// device whose HAL burst is 10 ms, and can on a route with no fast mixer,
// such as Bluetooth's, whose floor is larger. A game targeting one raises
// BufferSize.
const playerBufferMultiplier = 4
