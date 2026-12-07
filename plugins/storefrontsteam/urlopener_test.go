//go:build windows || linux || darwin

package storefrontsteam

import (
	"errors"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

func TestAWebPageOpensInTheOverlayWhenItIsEnabled(t *testing.T) {
	steam := &fakeSteam{overlayEnabled: true}
	steam.open(t, Config{AppID: 480})
	if err := (&urlOpener{replaced: steam}).Open("https://example.com/news"); err != nil {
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
		steam.open(t, Config{AppID: 480})
		err := (&urlOpener{replaced: steam}).Open("https://example.com/news")
		if (err == nil) != opens {
			t.Errorf("Open answered %v where the system opening it is %t", err, opens)
		}
		steam.wantCalls(t, "IsOverlayEnabled 4", "OpenURL https://example.com/news")
	}
}

func TestWithoutSteamTheReplacedOpenerOpensTheURL(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{initResult: 2, initMessage: "no Steam client", overlayEnabled: true}
	mustOpenBackend(t, Config{AppID: 480}, steam)
	steam.callList = nil
	if err := (&urlOpener{replaced: steam}).Open("https://example.com/news"); err != nil {
		t.Fatalf("Open answered %v, want nil", err)
	}
	steam.wantCalls(t, "OpenURL https://example.com/news")
}

func TestAURLThatIsNoWebPageOpensThroughTheReplacedOpenerWithTheOverlayOn(t *testing.T) {
	steam := &fakeSteam{overlayEnabled: true}
	steam.open(t, Config{AppID: 480})
	opener := &urlOpener{replaced: steam}
	for _, url := range []string{"steam://store/480", "mailto:support@example.com"} {
		if err := opener.Open(url); err != nil {
			t.Fatalf("Open(%q) answered %v, want nil", url, err)
		}
	}
	steam.wantCalls(t, "OpenURL steam://store/480", "OpenURL mailto:support@example.com")
}

func TestAWebPageSchemeIsMatchedInAnyCase(t *testing.T) {
	steam := &fakeSteam{overlayEnabled: true}
	steam.open(t, Config{AppID: 480})
	if err := (&urlOpener{replaced: steam}).Open("HTTP://example.com"); err != nil {
		t.Fatalf("Open answered %v, want nil", err)
	}
	steam.wantCalls(t, "IsOverlayEnabled 4", "ActivateGameOverlayToWebPage 3 HTTP://example.com 0")
}

func TestWithNothingReplacedAURLTheOverlayDoesNotTakeAnswersErrNoURLOpener(t *testing.T) {
	steam := &fakeSteam{overlayEnabled: true}
	steam.open(t, Config{AppID: 480})
	opener := NewURLOpener(nil, false, true)
	if err := opener.Open("steam://store/480"); !errors.Is(err, platform.ErrNoURLOpener) {
		t.Fatalf("Open answered %v, want platform.ErrNoURLOpener", err)
	}
	steam.wantCalls(t)
}
