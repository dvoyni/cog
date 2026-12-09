//go:build !android && !js

package otosound

// playerBufferMultiplier is how many buffers in force the player holds: one,
// which v1's spike ran clean on Windows and macOS's AudioQueue reads a
// quarter of at once. Android's driver reads more; see
// playerbuffermultiplier_android.go.
const playerBufferMultiplier = 1
