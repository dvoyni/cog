//go:build windows || linux || darwin

package steamworkshop

import (
	"fmt"
	"strings"

	"github.com/dvoyni/cog/plugins/platform"
)

// urlOpener is the platform.URLSocket over the process's Steam: Steam's
// overlay while Steam is open with its overlay on, and the URL opener the
// plugin's binding wraps otherwise.
type urlOpener struct {
	// plugin is the plugin that bound the opener, which holds the URL opener
	// it wraps.
	plugin *Plugin
}

// Open shows url in Steam's overlay, over the game, with
// ActivateGameOverlayToWebPage, when it is a web page, http or https, and
// Steam is open with its overlay enabled; it then answers nil, since Steam
// tells nothing of the page. Otherwise, with the overlay off, Steam not open
// or a URL of another scheme, such as steam:// or mailto:, it hands url to
// the URL opener the plugin's binding wraps, host's, and answers its error,
// or platform.ErrNoURLOpener when nothing was bound before.
//
// It holds steamMutex while it calls Steam, and lets it go before the
// wrapped opener, which reaches no Steam, is asked.
func (o urlOpener) Open(url string) error {
	scheme, _, _ := strings.Cut(url, ":")
	webPage := strings.EqualFold(scheme, "http") || strings.EqualFold(scheme, "https")
	if webPage && showWebPageInOverlay(url) {
		return nil
	}
	if o.plugin.replacedURLOpener == nil {
		return platform.ErrNoURLOpener
	}
	return o.plugin.replacedURLOpener.Open(url)
}

// openStorePage opens the store page of appID in the Steam client, by its
// steam:// link, and failing that on the web, through o, and answers whether
// one opened.
func (o urlOpener) openStorePage(appID uint32) bool {
	return o.Open(fmt.Sprintf("steam://store/%d", appID)) == nil ||
		o.Open(fmt.Sprintf("https://store.steampowered.com/app/%d/", appID)) == nil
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
