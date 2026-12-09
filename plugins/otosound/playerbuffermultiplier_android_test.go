//go:build android

package otosound

// wantPlayerBufferMultiplier is how many buffers in force the player holds on
// Android, where oto's Oboe driver reads three times its stream's buffer at
// once.
const wantPlayerBufferMultiplier = 4
