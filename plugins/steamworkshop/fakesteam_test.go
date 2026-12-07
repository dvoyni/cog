//go:build windows || linux || darwin

package steamworkshop

import (
	"fmt"
	"runtime"
	"slices"
	"sync"
	"sync/atomic"
	"testing"

	"github.com/dvoyni/cog/plugins/storefront"
)

// The interfaces the fake hands out, each its own, so a call on the wrong
// one shows in what it records.
const (
	fakeUserStats uintptr = 1 + iota
	fakeApps
	fakeFriends
	fakeUtils
)

// openingCalls are the calls opening Steam makes, in order, when Steam does
// not relaunch the game and opens.
var openingCalls = []string{"RestartAppIfNecessary 480", "InitFlat",
	"SteamUserStats", "SteamApps", "SteamFriends", "SteamUtils"}

// fakeSteam is the Steam the tests open in place of the library: an api whose
// functions record every call, in order, and answer what its fields say, and
// note when two calls are in it at once. Its fields are set before the
// backend is opened.
type fakeSteam struct {
	// relaunches is what RestartAppIfNecessary answers.
	relaunches bool
	// initResult and initMessage are what SteamAPI_InitFlat answers and
	// writes into its message buffer.
	initResult  int32
	initMessage string
	// refusedNames are the achievements and stats Steam refuses.
	refusedNames []string
	// refusesStore makes StoreStats answer false.
	refusesStore bool
	// language and playerName are what GetCurrentGameLanguage and
	// GetPersonaName answer.
	language   string
	playerName string
	// opensTextInput is what ShowFloatingGamepadTextInput answers.
	opensTextInput bool
	// overlayEnabled is what IsOverlayEnabled answers.
	overlayEnabled bool
	// unopenableURLs are the URLs openURL fails to open; it opens any other.
	unopenableURLs []string
	// callList is every call so far, appended under callMutex: Steam's calls
	// one at a time, under steamMutex, and the system's beside them.
	callList  []string
	callMutex sync.Mutex
	// callsInProgress counts the calls being recorded now, and overlapped is
	// set once two were at the same time.
	callsInProgress atomic.Int32
	overlapped      atomic.Bool
}

// load answers f's api, as loadAPI answers the library's.
func (f *fakeSteam) load() (*api, error) {
	return &api{
		restartAppIfNecessary: func(appID uint32) bool {
			f.record("RestartAppIfNecessary %d", appID)
			return f.relaunches
		},
		initFlat: func(errorMessage *[errorMessageSize]byte) int32 {
			f.record("InitFlat")
			copy(errorMessage[:], f.initMessage)
			return f.initResult
		},
		runCallbacks: func() { f.record("RunCallbacks") },
		userStats:    func() uintptr { f.record("SteamUserStats"); return fakeUserStats },
		setAchievement: func(self uintptr, name string) bool {
			f.record("SetAchievement %d %s", self, name)
			return !slices.Contains(f.refusedNames, name)
		},
		setStatInt32: func(self uintptr, name string, value int32) bool {
			f.record("SetStatInt32 %d %s %d", self, name, value)
			return !slices.Contains(f.refusedNames, name)
		},
		storeStats: func(self uintptr) bool {
			f.record("StoreStats %d", self)
			return !f.refusesStore
		},
		resetAllStats: func(self uintptr, achievementsToo bool) bool {
			f.record("ResetAllStats %d %t", self, achievementsToo)
			return true
		},
		apps: func() uintptr { f.record("SteamApps"); return fakeApps },
		getCurrentGameLanguage: func(self uintptr) string {
			f.record("GetCurrentGameLanguage %d", self)
			return f.language
		},
		friends: func() uintptr { f.record("SteamFriends"); return fakeFriends },
		getPersonaName: func(self uintptr) string {
			f.record("GetPersonaName %d", self)
			return f.playerName
		},
		utils: func() uintptr { f.record("SteamUtils"); return fakeUtils },
		showFloatingGamepadTextInput: func(self uintptr, mode int32, x, y, width, height int32) bool {
			f.record("ShowFloatingGamepadTextInput %d %d %d %d %d %d", self, mode, x, y, width, height)
			return f.opensTextInput
		},
		dismissFloatingGamepadTextInput: func(self uintptr) bool {
			f.record("DismissFloatingGamepadTextInput %d", self)
			return true
		},
		isOverlayEnabled: func(self uintptr) bool {
			f.record("IsOverlayEnabled %d", self)
			return f.overlayEnabled
		},
		activateGameOverlayToStore: func(self uintptr, appID uint32, flag int32) {
			f.record("ActivateGameOverlayToStore %d %d %d", self, appID, flag)
		},
		activateGameOverlayToWebPage: func(self uintptr, url string, mode int32) {
			f.record("ActivateGameOverlayToWebPage %d %s %d", self, url, mode)
		},
	}, nil
}

// Open is the system's URL opener over f, which the Steam URL opener
// replaces: it records the URL among f's calls, as the system asked to open
// it, apart from Steam's, and fails for one of unopenableURLs.
func (f *fakeSteam) Open(url string) error {
	f.callMutex.Lock()
	f.callList = append(f.callList, "OpenURL "+url)
	f.callMutex.Unlock()
	if slices.Contains(f.unopenableURLs, url) {
		return fmt.Errorf("fake: no handler for %s", url)
	}
	return nil
}

// open opens a backend over f with config in a process with no Steam open,
// failing the test on an error, and forgets the calls opening made.
func (f *fakeSteam) open(t *testing.T, config Config) storefront.BackendSocket {
	t.Helper()
	forgetProcessSteam(t)
	backend := mustOpenBackend(t, config, f)
	f.callList = nil
	return backend
}

// wantCalls fails the test unless f's calls so far are want, and forgets
// them.
func (f *fakeSteam) wantCalls(t *testing.T, want ...string) {
	t.Helper()
	if !slices.Equal(f.callList, want) {
		t.Fatalf("Steam got %q, want %q", f.callList, want)
	}
	f.callList = nil
}

// record appends a call to f's list, noting whether another call is being
// recorded at the same time, and yields in between so that one would be.
func (f *fakeSteam) record(format string, args ...any) {
	if f.callsInProgress.Add(1) > 1 {
		f.overlapped.Store(true)
	}
	runtime.Gosched()
	f.callMutex.Lock()
	f.callList = append(f.callList, fmt.Sprintf(format, args...))
	f.callMutex.Unlock()
	f.callsInProgress.Add(-1)
}

// mustOpenBackend opens a backend over steam with config, in the process as
// the test's calls so far left it, failing the test on an error, and
// wraps the system's URL opener over steam with NewURLOpener's, as a game's
// binding does.
func mustOpenBackend(t *testing.T, config Config, steam *fakeSteam) storefront.BackendSocket {
	t.Helper()
	backend, err := openBackend(config, steam.load)
	if err != nil {
		t.Fatalf("openBackend answered %v", err)
	}
	NewURLOpener(steam, true, true)
	return backend
}

// forgetProcessSteam leaves the process with no Steam open, now and when the
// test ends, so that each test opens a Steam of its own.
func forgetProcessSteam(t *testing.T) {
	forget := func() {
		steamMutex.Lock()
		defer steamMutex.Unlock()
		processSteam = nil
		processURLOpener = nil
	}
	forget()
	t.Cleanup(forget)
}
