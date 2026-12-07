//go:build windows || linux || darwin

package steamworkshop

import (
	"errors"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

func TestAWebPageOpensInTheOverlayWhenItIsEnabled(t *testing.T) {
	steam := &fakeSteam{overlayEnabled: true}
	if err := steam.open(t, Config{AppID: 480}).urlOpener.Open("https://example.com/news"); err != nil {
		t.Fatalf("Open answered %v, want nil", err)
	}
	steam.wantCalls(t, "IsOverlayEnabled 4", "ActivateGameOverlayToWebPage 3 https://example.com/news 0")
}

func TestWithTheOverlayOffTheReplacedOpenerOpensTheURLAndItsErrorIsAnswered(t *testing.T) {
	for _, opens := range []bool{true, false} {
		steam := &fakeSteam{}
		if !opens {
			steam.unopenableURLs = []string{"https://example.com/news"}
		}
		err := steam.open(t, Config{AppID: 480}).urlOpener.Open("https://example.com/news")
		if (err == nil) != opens {
			t.Errorf("Open answered %v where the system opening it is %t", err, opens)
		}
		steam.wantCalls(t, "IsOverlayEnabled 4", "OpenURL https://example.com/news")
	}
}

func TestWithoutSteamTheReplacedOpenerOpensTheURL(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{initResult: 2, initMessage: "no Steam client", overlayEnabled: true}
	opener := mustSpawn(t, Config{AppID: 480}, steam).urlOpener
	steam.callList = nil
	if err := opener.Open("https://example.com/news"); err != nil {
		t.Fatalf("Open answered %v, want nil", err)
	}
	steam.wantCalls(t, "OpenURL https://example.com/news")
}

func TestAURLThatIsNoWebPageOpensThroughTheReplacedOpenerWithTheOverlayOn(t *testing.T) {
	steam := &fakeSteam{overlayEnabled: true}
	opener := steam.open(t, Config{AppID: 480}).urlOpener
	for _, url := range []string{"steam://store/480", "mailto:support@example.com"} {
		if err := opener.Open(url); err != nil {
			t.Fatalf("Open(%q) answered %v, want nil", url, err)
		}
	}
	steam.wantCalls(t, "OpenURL steam://store/480", "OpenURL mailto:support@example.com")
}

func TestAWebPageSchemeIsMatchedInAnyCase(t *testing.T) {
	steam := &fakeSteam{overlayEnabled: true}
	if err := steam.open(t, Config{AppID: 480}).urlOpener.Open("HTTP://example.com"); err != nil {
		t.Fatalf("Open answered %v, want nil", err)
	}
	steam.wantCalls(t, "IsOverlayEnabled 4", "ActivateGameOverlayToWebPage 3 HTTP://example.com 0")
}

// TestWithNoHostAURLTheOverlayDoesNotTakeAnswersErrNoURLOpener lists no
// system's plugin before the plugin, so its URL opener wraps nothing.
func TestWithNoHostAURLTheOverlayDoesNotTakeAnswersErrNoURLOpener(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{overlayEnabled: true}
	bound, err := spawn(t, Config{AppID: 480}, steam)
	if err != nil {
		t.Fatalf("Spawn answered %v", err)
	}
	steam.callList = nil
	if err := bound.urlOpener.Open("steam://store/480"); !errors.Is(err, platform.ErrNoURLOpener) {
		t.Fatalf("Open answered %v, want platform.ErrNoURLOpener", err)
	}
	steam.wantCalls(t)
}
