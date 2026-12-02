package plugin

import "embed"

// ClipPath is the path of the sound the check plays, in the mount the plugin
// binds, as sfx_voices answers it.
const ClipPath = "pianoroll.ogg"

// embeddedClips holds the sound the check plays, in its folder assets, which
// the plugin mounts at the root.
//
//go:embed assets/pianoroll.ogg
var embeddedClips embed.FS
