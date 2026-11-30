//go:build windows || linux || darwin

package storefrontsteam

import (
	"fmt"
	"slices"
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

// fakeSteam is the Steam the tests open in place of the library: an api whose
// functions record every call, in order, and answer what its fields say. Its
// fields are set before the backend is opened.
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
	// callList is every call so far.
	callList []string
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
	}, nil
}

// open opens a backend over f with config, failing the test on an error, and
// forgets the calls opening made.
func (f *fakeSteam) open(t *testing.T, config Config) storefront.BackendSocket {
	t.Helper()
	backend, err := openBackend(config, f.load)
	if err != nil {
		t.Fatalf("openBackend answered %v", err)
	}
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

func (f *fakeSteam) record(format string, args ...any) {
	f.callList = append(f.callList, fmt.Sprintf(format, args...))
}
