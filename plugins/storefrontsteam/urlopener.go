//go:build windows || linux || darwin

package storefrontsteam

import (
	"strings"

	"github.com/dvoyni/cog/libs/desktop"
	"github.com/dvoyni/cog/plugins/platform"
)

// urlOpener is the platform.URLSocket over the process's Steam: Steam's
// overlay while Steam is open with its overlay on, and the system otherwise.
type urlOpener struct {
	// openURL asks the system to open a URL: desktop.OpenURL, or a test's
	// recording.
	openURL func(url string) error
}

// NewURLOpener answers the URL opener over Steam's overlay, which the game's
// plugin gives platform in its Init with
// configurator.OverrideSocket[platform.URLSocket], in place of the system's.
// It reaches the Steam NewBackend opens, at each call, so it may be made
// before or after the backend, and while Steam is not open it asks the system
// to open every URL, through package desktop.
func NewURLOpener() platform.URLSocket { return &urlOpener{openURL: desktop.OpenURL} }

// Open shows url in Steam's overlay, over the game, with
// ActivateGameOverlayToWebPage, when it is a web page, http or https, and
// Steam is open with its overlay enabled; it then answers nil, since Steam
// tells nothing of the page. Otherwise, with the overlay off, Steam not open
// or a URL of another scheme, such as steam:// or mailto:, it asks the system
// to open url, as the system's own URL opener does, and answers why it could
// not.
//
// It holds steamMutex through the call, the system's opening included.
func (o urlOpener) Open(url string) error {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	scheme, _, _ := strings.Cut(url, ":")
	webPage := strings.EqualFold(scheme, "http") || strings.EqualFold(scheme, "https")
	if webPage && processSteam != nil && processSteam.api.isOverlayEnabled(processSteam.utils) {
		processSteam.api.activateGameOverlayToWebPage(processSteam.friends, url, overlayToWebPageDefault)
		return nil
	}
	return o.openURL(url)
}
