package plugin

import (
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/sfx"
)

// soundState is the private resource of the sound the check plays: the voice
// playing it, sfx.NoVoice while it does not play.
type soundState struct {
	voice sfx.Voice
}

// toggle plays the sound on queue, looping, where it does not play, and stops it
// where it does.
func (s *soundState) toggle(queue sfx.Queue) {
	if s.voice != sfx.NoVoice {
		queue.Stop(s.voice)
		s.voice = sfx.NoVoice
	} else {
		s.voice = queue.Play(ClipPath, 0, sfx.VoiceOptions{Loop: m.Some(true)})
	}
}
