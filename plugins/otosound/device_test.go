//go:build !js

package otosound

import (
	"testing"
	"time"
)

// The player holds the buffer in force, at the rate in force, times the
// system's multiplier: once on the desktop, and four times on Android, where
// oto's Oboe driver reads three times its stream's buffer at once and the
// mux mixes only what the player holds, leaving the rest of the read silent.
func TestThePlayerHoldsTheBufferInForceTimesTheSystemsMultiplier(t *testing.T) {
	for _, test := range []struct {
		settings deviceSettings
		frames   int
	}{
		{deviceSettings{sampleRate: 48000, bufferSize: 10 * time.Millisecond}, 480},
		{deviceSettings{sampleRate: 44100, bufferSize: 40 * time.Millisecond}, 1764},
	} {
		want := test.frames * wantPlayerBufferMultiplier * bytesPerFrame
		if got := test.settings.playerBufferBytes(); got != want {
			t.Errorf("at %d Hz and %v the player holds %d bytes, want %d", test.settings.sampleRate, test.settings.bufferSize, got, want)
		}
	}
}
