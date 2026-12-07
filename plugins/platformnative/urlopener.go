//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative

import "github.com/dvoyni/cog/libs/desktop"

// urlOpener is the plugin's platform.URLSocket: it opens a URL with the
// system's own command, through package desktop, as the gogpu plugin's does,
// so that a game swapping the gogpu plugin for this one keeps opening URLs. It
// calls no window system and shares nothing with the plugin, so platform may
// call it from any job, and it holds no reference to the plugin.
type urlOpener struct{}

// Open asks the system to open url with what it has registered for the
// scheme, and answers why it could not start the system's command.
func (urlOpener) Open(url string) error { return desktop.OpenURL(url) }
