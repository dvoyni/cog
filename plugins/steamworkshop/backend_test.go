//go:build windows || linux || darwin

package steamworkshop

import (
	"errors"
	"slices"
	"sync"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/storefront"
)

func TestOpeningAsksForARelaunchThenOpensSteamAndResetsNothing(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{}
	mustSpawn(t, Config{AppID: 480}, steam)
	steam.wantCalls(t, openingCalls...)
}

func TestResetStatsClearsEveryStatAndAchievementAndStoresWhenSteamOpens(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{}
	mustSpawn(t, Config{AppID: 480, ResetStats: true}, steam)
	steam.wantCalls(t, slices.Concat(openingCalls, []string{"ResetAllStats 1 true", "StoreStats 1"})...)
}

func TestALibraryThatDoesNotLoadGivesABackendThatAcceptsEverything(t *testing.T) {
	forgetProcessSteam(t)
	notLoaded := errors.New("no library")
	backend := mustSpawn(t, Config{AppID: 480}, &fakeSteam{loadErr: notLoaded}).backend
	wantAcceptsEverything(t, backend)
	wantUnavailableOnce(t, backend, notLoaded)
}

func TestAFailedInitGivesABackendThatAcceptsEverythingAndCallsSteamNoMore(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{initResult: 2, initMessage: "no Steam client"}
	backend := mustSpawn(t, Config{AppID: 480}, steam).backend
	steam.wantCalls(t, "RestartAppIfNecessary 480", "InitFlat")
	wantAcceptsEverything(t, backend)
	wantUnavailableOnce(t, backend, ErrInitFailed{Result: 2, Message: "no Steam client"})
	steam.wantCalls(t)
}

func TestARelaunchReachesWhatSpawnAnswersAndOpensNothing(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{relaunches: true}
	_, err := spawn(t, Config{AppID: 480}, steam)
	relaunching, found := errors.AsType[ErrRelaunching](err)
	if !found {
		t.Fatalf("Spawn answered %v, want an ErrRelaunching in it", err)
	}
	if relaunching.AppID != 480 {
		t.Errorf("ErrRelaunching names app %d, want 480", relaunching.AppID)
	}
	steam.wantCalls(t, "RestartAppIfNecessary 480")
}

func TestAZeroAppIDPanics(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{}
	defer func() {
		if recover() == nil {
			t.Fatal("spawning the plugin with a zero AppID did not panic")
		}
		steam.wantCalls(t)
	}()
	_, _ = spawn(t, Config{}, steam)
}

func TestASecondBackendReusesTheOpenSteamAndLoadsNothing(t *testing.T) {
	opened := &fakeSteam{}
	opened.open(t, Config{AppID: 480})
	unused := &fakeSteam{}
	backend := mustSpawn(t, Config{AppID: 480}, unused).backend
	if err := backend.UnlockAchievement("ACH_WIN"); err != nil {
		t.Fatalf("UnlockAchievement answered %v, want nil", err)
	}
	opened.wantCalls(t, "SetAchievement 1 ACH_WIN")
	unused.wantCalls(t)
}

func TestABackendConstructedAfterAFailedOpeningTriesAgain(t *testing.T) {
	forgetProcessSteam(t)
	failed := &fakeSteam{initResult: 2, initMessage: "no Steam client"}
	mustSpawn(t, Config{AppID: 480}, failed)
	retried := &fakeSteam{}
	backend := mustSpawn(t, Config{AppID: 480}, retried).backend
	retried.wantCalls(t, openingCalls...)
	if err := backend.UnlockAchievement("ACH_WIN"); err != nil {
		t.Fatalf("UnlockAchievement answered %v, want nil", err)
	}
	retried.wantCalls(t, "SetAchievement 1 ACH_WIN")
}

func TestAfterOneBackendsCloseAnothersCallsStillReachSteam(t *testing.T) {
	steam := &fakeSteam{}
	closed := steam.open(t, Config{AppID: 480}).backend
	other := mustSpawn(t, Config{AppID: 480}, steam).backend
	closed.Close()
	if err := other.Store(); err != nil {
		t.Fatalf("Store answered %v, want nil", err)
	}
	steam.wantCalls(t, "StoreStats 1")
}

func TestABackendForAnotherAppIDPanicsAndLeavesSteamUsable(t *testing.T) {
	steam := &fakeSteam{}
	steam.open(t, Config{AppID: 480})
	func() {
		defer func() {
			if recover() == nil {
				t.Fatal("the plugin for app 481 after Steam opened for 480 did not panic")
			}
		}()
		_, _ = spawn(t, Config{AppID: 481}, &fakeSteam{})
	}()
	if err := mustSpawn(t, Config{AppID: 480}, steam).backend.Update(); err != nil {
		t.Fatalf("Update answered %v, want nil", err)
	}
	steam.wantCalls(t, "RunCallbacks")
}

func TestResetStatsActsOnlyInTheCallThatOpensSteam(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{}
	mustSpawn(t, Config{AppID: 480, ResetStats: true}, steam)
	steam.wantCalls(t, slices.Concat(openingCalls, []string{"ResetAllStats 1 true", "StoreStats 1"})...)
	mustSpawn(t, Config{AppID: 480, ResetStats: true}, steam)
	steam.wantCalls(t)
}

func TestTwoKernelsConstructingAtOnceOpenSteamOnce(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{}
	var kernels sync.WaitGroup
	for range 2 {
		kernels.Go(func() {
			if _, err := spawn(t, Config{AppID: 480}, steam); err != nil {
				t.Errorf("Spawn answered %v", err)
			}
		})
	}
	kernels.Wait()
	steam.wantCalls(t, openingCalls...)
}

// TestCallsFromTwoKernelsJobsNeverOverlap stands a goroutine in for each job:
// in each kernel, two read at once, as storefront lets Language and
// PlayerName be called, and one makes every other call.
func TestCallsFromTwoKernelsJobsNeverOverlap(t *testing.T) {
	steam := &fakeSteam{}
	kernelList := []boundSockets{
		steam.open(t, Config{AppID: 480}),
		mustSpawn(t, Config{AppID: 480}, steam),
	}
	var jobs sync.WaitGroup
	for _, bound := range kernelList {
		backend := bound.backend
		for range 2 {
			jobs.Go(func() {
				for range 100 {
					backend.Language()
					backend.PlayerName()
				}
			})
		}
		jobs.Go(func() {
			for range 100 {
				_ = backend.UnlockAchievement("ACH_WIN")
				_ = backend.SetStat("STAT_WINS", 7)
				_ = backend.Store()
				backend.ShowStorePage(480)
				_ = backend.Update()
			}
		})
		jobs.Go(func() {
			for range 100 {
				bound.keyboard.Show(platform.Window{}, platform.Rect{Width: 300, Height: 40})
				bound.keyboard.Hide(platform.Window{})
				_ = bound.urlOpener.Open("https://example.com")
			}
		})
	}
	jobs.Wait()
	if steam.overlapped.Load() {
		t.Fatal("two calls reached Steam at the same time")
	}
	// ShowStorePage and Open each ask whether the overlay is enabled, then
	// open the URL.
	if got, want := len(steam.callList), 2*(2*100*2+100*6+100*4); got != want {
		t.Fatalf("Steam got %d calls, want %d", got, want)
	}
}

func TestUnlockAchievementSetsItOnUserStats(t *testing.T) {
	steam := &fakeSteam{}
	backend := steam.open(t, Config{AppID: 480}).backend
	if err := backend.UnlockAchievement("ACH_WIN"); err != nil {
		t.Fatalf("UnlockAchievement answered %v, want nil", err)
	}
	steam.wantCalls(t, "SetAchievement 1 ACH_WIN")
}

func TestARefusedAchievementAnswersErrAchievementRefused(t *testing.T) {
	steam := &fakeSteam{refusedNames: []string{"ACH_MISSING"}}
	backend := steam.open(t, Config{AppID: 480}).backend
	err := backend.UnlockAchievement("ACH_MISSING")
	if want := (ErrAchievementRefused{Name: "ACH_MISSING"}); err != want {
		t.Fatalf("UnlockAchievement answered %v, want %v", err, want)
	}
}

func TestSetStatSetsTheIntegerOnUserStats(t *testing.T) {
	steam := &fakeSteam{}
	backend := steam.open(t, Config{AppID: 480}).backend
	if err := backend.SetStat("STAT_WINS", 7); err != nil {
		t.Fatalf("SetStat answered %v, want nil", err)
	}
	steam.wantCalls(t, "SetStatInt32 1 STAT_WINS 7")
}

func TestARefusedStatAnswersErrStatRefused(t *testing.T) {
	steam := &fakeSteam{refusedNames: []string{"STAT_FLOAT"}}
	backend := steam.open(t, Config{AppID: 480}).backend
	err := backend.SetStat("STAT_FLOAT", 1)
	if want := (ErrStatRefused{Name: "STAT_FLOAT"}); err != want {
		t.Fatalf("SetStat answered %v, want %v", err, want)
	}
}

func TestStoreStoresUserStats(t *testing.T) {
	steam := &fakeSteam{}
	backend := steam.open(t, Config{AppID: 480}).backend
	if err := backend.Store(); err != nil {
		t.Fatalf("Store answered %v, want nil", err)
	}
	steam.wantCalls(t, "StoreStats 1")
}

func TestAStoreSteamWouldNotQueueAnswersErrStoreFailed(t *testing.T) {
	steam := &fakeSteam{refusesStore: true}
	backend := steam.open(t, Config{AppID: 480}).backend
	if err := backend.Store(); err != errStoreFailed {
		t.Fatalf("Store answered %v, want %v", err, errStoreFailed)
	}
}

func TestLanguageMapsSteamsCodeToABCP47Tag(t *testing.T) {
	steam := &fakeSteam{language: "brazilian"}
	backend := steam.open(t, Config{AppID: 480}).backend
	if got := backend.Language(); got != "pt-BR" {
		t.Fatalf("Language answered %q, want %q", got, "pt-BR")
	}
	steam.wantCalls(t, "GetCurrentGameLanguage 2")
}

func TestALanguageNotInTheTableAnswersNone(t *testing.T) {
	steam := &fakeSteam{language: "klingon"}
	backend := steam.open(t, Config{AppID: 480}).backend
	if got := backend.Language(); got != "" {
		t.Fatalf("Language answered %q, want none", got)
	}
}

func TestPlayerNameIsThePersonaName(t *testing.T) {
	steam := &fakeSteam{playerName: "Gordon"}
	backend := steam.open(t, Config{AppID: 480}).backend
	if got := backend.PlayerName(); got != "Gordon" {
		t.Fatalf("PlayerName answered %q, want %q", got, "Gordon")
	}
	steam.wantCalls(t, "GetPersonaName 3")
}

func TestShowStorePageOpensTheOverlayToTheStoreWhenItIsEnabled(t *testing.T) {
	steam := &fakeSteam{overlayEnabled: true}
	backend := steam.open(t, Config{AppID: 480}).backend
	if !backend.ShowStorePage(1234) {
		t.Fatal("ShowStorePage answered false where the overlay opened")
	}
	steam.wantCalls(t, "IsOverlayEnabled 4", "ActivateGameOverlayToStore 3 1234 0")
}

// TestShowStorePageWithTheOverlayOffFallsBackThroughTheURLOpener shows the
// links going through the URL opener: it opens the steam:// link through the
// system at once, and asks again whether the overlay is enabled before the
// web page, as it does for any web page.
func TestShowStorePageWithTheOverlayOffFallsBackThroughTheURLOpener(t *testing.T) {
	const steamURL, webURL = "steam://store/1234", "https://store.steampowered.com/app/1234/"
	steamCalls := []string{"IsOverlayEnabled 4", "OpenURL " + steamURL}
	bothCalls := append(slices.Clone(steamCalls), "IsOverlayEnabled 4", "OpenURL "+webURL)
	for _, test := range []struct {
		name           string
		unopenableURLs []string
		opens          bool
		calls          []string
	}{
		{"the Steam URL opening", nil, true, steamCalls},
		{"the Steam URL failing", []string{steamURL}, true, bothCalls},
		{"both failing", []string{steamURL, webURL}, false, bothCalls},
	} {
		t.Run(test.name, func(t *testing.T) {
			steam := &fakeSteam{unopenableURLs: test.unopenableURLs}
			backend := steam.open(t, Config{AppID: 480}).backend
			if got := backend.ShowStorePage(1234); got != test.opens {
				t.Errorf("ShowStorePage answered %t, want %t", got, test.opens)
			}
			steam.wantCalls(t, test.calls...)
		})
	}
}

func TestABackendThatCouldNotReachSteamOpensTheStorePageByItsURL(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{initResult: 2, initMessage: "no Steam client"}
	backend := mustSpawn(t, Config{AppID: 480}, steam).backend
	steam.callList = nil
	if !backend.ShowStorePage(1234) {
		t.Fatal("ShowStorePage answered false where the Steam URL opened")
	}
	steam.wantCalls(t, "OpenURL steam://store/1234")
}

// TestShowStorePageWithTheOverlayOffAndNoURLOpenerBoundBeforeAnswersFalse
// lists no system's plugin before the plugin, as a game with no host does:
// the steam:// link has nowhere to go, and the web page is not taken by the
// overlay.
func TestShowStorePageWithTheOverlayOffAndNoURLOpenerBoundBeforeAnswersFalse(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{}
	bound, err := spawn(t, Config{AppID: 480}, steam)
	if err != nil {
		t.Fatalf("Spawn answered %v", err)
	}
	steam.callList = nil
	if bound.backend.ShowStorePage(1234) {
		t.Fatal("ShowStorePage answered true where no URL opener was bound before the plugin's")
	}
	steam.wantCalls(t, "IsOverlayEnabled 4", "IsOverlayEnabled 4")
}

func TestUpdateRunsSteamsCallbacksEveryTime(t *testing.T) {
	steam := &fakeSteam{}
	backend := steam.open(t, Config{AppID: 480}).backend
	for range 2 {
		if err := backend.Update(); err != nil {
			t.Fatalf("Update answered %v, want nil", err)
		}
	}
	steam.wantCalls(t, "RunCallbacks", "RunCallbacks")
}

func TestCloseShutsNothingDown(t *testing.T) {
	steam := &fakeSteam{}
	backend := steam.open(t, Config{AppID: 480}).backend
	backend.Close()
	steam.wantCalls(t)
}

// wantAcceptsEverything fails the test unless backend accepts every call and
// sends it nowhere, as storefront's headless backend does.
func wantAcceptsEverything(t *testing.T, backend storefront.BackendSocket) {
	t.Helper()
	if err := backend.UnlockAchievement("ACH_WIN"); err != nil {
		t.Errorf("UnlockAchievement answered %v, want nil", err)
	}
	if err := backend.SetStat("STAT_WINS", 7); err != nil {
		t.Errorf("SetStat answered %v, want nil", err)
	}
	if err := backend.Store(); err != nil {
		t.Errorf("Store answered %v, want nil", err)
	}
	if got := backend.Language(); got != "" {
		t.Errorf("Language answered %q, want none", got)
	}
	if got := backend.PlayerName(); got != "" {
		t.Errorf("PlayerName answered %q, want none", got)
	}
	backend.Close()
}

// wantUnavailableOnce fails the test unless backend's first Update answers
// an ErrUnavailable over cause, and the next nil.
func wantUnavailableOnce(t *testing.T, backend storefront.BackendSocket, cause error) {
	t.Helper()
	err := backend.Update()
	unavailable, found := errors.AsType[ErrUnavailable](err)
	if !found {
		t.Fatalf("the first Update answered %v, want an ErrUnavailable", err)
	}
	if unavailable.Err != cause {
		t.Errorf("ErrUnavailable is over %v, want %v", unavailable.Err, cause)
	}
	if err := backend.Update(); err != nil {
		t.Errorf("the second Update answered %v, want nil", err)
	}
}
