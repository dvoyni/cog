//go:build windows || linux || darwin

package steamworkshop

import (
	"fmt"
	"strings"

	"github.com/dvoyni/cog/plugins/platform"
)

// processURLOpener is the URL opener NewURLOpener answered last, nil until
// a game's plugin binds platform's URL socket with it, under
// steamMutex. It is package state as processSteam is: a backend opens the
// store page through it, and a backend is made in Init, before the
// binding is handed the system's URL opener.
var processURLOpener *urlOpener

// urlOpener is the platform.URLSocket over the process's Steam: Steam's
// overlay while Steam is open with its overlay on, and the URL opener it
// replaced otherwise.
type urlOpener struct {
	// replaced is the URL opener the binding replaced, the system's, or nil
	// when nothing was bound.
	replaced platform.URLSocket
}

// NewURLOpener answers the URL opener over Steam's overlay, falling back to
// replaced, the system's: the game's plugin hands it to platform in its Init
// with configurator.BindSocket[platform.URLSocket](NewURLOpener), listed
// after the plugin binding the system's, and the kernel calls it with the
// URL opener it replaces. It reaches the Steam
// NewBackend opens, at each call, so it may be made before or after the
// backend, and while Steam is not open it hands every URL to replaced.
// Every backend opens the store page through the URL opener it answered
// last for a declared socket, so a game that does not bind platform's URL
// socket with it gets no store page outside the overlay.
func NewURLOpener(replaced platform.URLSocket, _, declared bool) platform.URLSocket {
	opener := &urlOpener{replaced: replaced}
	if declared {
		steamMutex.Lock()
		defer steamMutex.Unlock()
		processURLOpener = opener
	}
	return opener
}

// Open shows url in Steam's overlay, over the game, with
// ActivateGameOverlayToWebPage, when it is a web page, http or https, and
// Steam is open with its overlay enabled; it then answers nil, since Steam
// tells nothing of the page. Otherwise, with the overlay off, Steam not open
// or a URL of another scheme, such as steam:// or mailto:, it hands url to
// the URL opener it replaced, and answers its error, or
// platform.ErrNoURLOpener when nothing was bound.
//
// It holds steamMutex while it calls Steam, and lets it go before the
// replaced opener, which reaches no Steam, is asked.
func (o *urlOpener) Open(url string) error {
	scheme, _, _ := strings.Cut(url, ":")
	webPage := strings.EqualFold(scheme, "http") || strings.EqualFold(scheme, "https")
	if webPage && showWebPageInOverlay(url) {
		return nil
	}
	if o.replaced == nil {
		return platform.ErrNoURLOpener
	}
	return o.replaced.Open(url)
}

// showWebPageInOverlay shows url in Steam's overlay and answers true when
// Steam is open with its overlay enabled, and answers false otherwise,
// holding steamMutex while it calls Steam.
func showWebPageInOverlay(url string) bool {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	if processSteam == nil || !processSteam.api.isOverlayEnabled(processSteam.utils) {
		return false
	}
	processSteam.api.activateGameOverlayToWebPage(processSteam.friends, url, overlayToWebPageDefault)
	return true
}

// openStorePageByURL opens the store page of appID in the Steam client, and
// failing that on the web, through processURLOpener, and answers whether one
// opened: false when no game overrode platform's URL socket with
// NewURLOpener's.
func openStorePageByURL(appID uint32) bool {
	steamMutex.Lock()
	opener := processURLOpener
	steamMutex.Unlock()
	if opener == nil {
		return false
	}
	return opener.Open(fmt.Sprintf("steam://store/%d", appID)) == nil ||
		opener.Open(fmt.Sprintf("https://store.steampowered.com/app/%d/", appID)) == nil
}
