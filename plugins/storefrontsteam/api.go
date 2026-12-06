//go:build windows || linux || darwin

package storefrontsteam

import (
	"fmt"

	"github.com/ebitengine/purego"
)

// The values of Steam's flat API that storefrontsteam passes or compares.
const (
	// errorMessageSize is the size of Steam's SteamErrMsg buffer,
	// k_cchMaxSteamErrMsg.
	errorMessageSize = 1024
	// initResultOK is what SteamAPI_InitFlat answers when Steam opened,
	// k_ESteamAPIInitResult_OK.
	initResultOK = 0
	// floatingTextInputModeSingleLine is the floating keyboard of one line,
	// which Enter closes, k_EFloatingGamepadTextInputModeModeSingleLine.
	floatingTextInputModeSingleLine = 0
	// overlayToStoreNone shows the store page as it is, with nothing put in
	// the cart, k_EOverlayToStoreFlag_None.
	overlayToStoreNone = 0
	// overlayToWebPageDefault opens the page in the overlay's own browser,
	// k_EActivateGameOverlayToWebPageMode_Default.
	overlayToWebPageDefault = 0
)

// api is the part of the Steamworks flat API storefrontsteam calls, bound with
// purego so the build needs no cgo. The interface accessors are versioned
// because the flat library exports only the versioned names: these are the
// versions SDK 1.65 ships, and a newer library keeps exporting them.
// SteamAPI_Shutdown is not among them: Steam stays open until the process
// ends.
//
// Every function here is cdecl, which is the only convention on the 64-bit
// targets Steam ships for. No callback struct is ever read, so the packing
// that differs between Windows and the rest never matters.
type api struct {
	restartAppIfNecessary func(appID uint32) bool
	initFlat              func(errorMessage *[errorMessageSize]byte) int32
	runCallbacks          func()

	userStats      func() uintptr
	setAchievement func(self uintptr, name string) bool
	setStatInt32   func(self uintptr, name string, value int32) bool
	storeStats     func(self uintptr) bool
	resetAllStats  func(self uintptr, achievementsToo bool) bool

	apps                   func() uintptr
	getCurrentGameLanguage func(self uintptr) string

	friends                      func() uintptr
	getPersonaName               func(self uintptr) string
	activateGameOverlayToStore   func(self uintptr, appID uint32, flag int32)
	activateGameOverlayToWebPage func(self uintptr, url string, mode int32)

	utils                           func() uintptr
	showFloatingGamepadTextInput    func(self uintptr, mode int32, x, y, width, height int32) bool
	dismissFloatingGamepadTextInput func(self uintptr) bool
	isOverlayEnabled                func(self uintptr) bool
}

// newAPI binds every function of api from library, a handle openSteamLibrary
// answered. A library that lacks one, as one older than SDK 1.65 may, is an
// error naming the function.
func newAPI(library uintptr) (*api, error) {
	steam := &api{}
	for _, function := range steam.functions() {
		symbol, err := findSymbol(library, function.name)
		if err != nil {
			return nil, fmt.Errorf("storefrontsteam: Steam's library lacks %s: %w", function.name, err)
		}
		purego.RegisterFunc(function.field, symbol)
	}
	return steam, nil
}

// loadAPI opens Steam's library, looking in libraryDir first, and binds api
// from it.
func loadAPI(libraryDir string) (*api, error) {
	library, err := openSteamLibrary(libraryDir)
	if err != nil {
		return nil, err
	}
	return newAPI(library)
}

// functions lists every function of a, each with the field it binds into and
// the name the flat library exports it under.
func (a *api) functions() []apiFunction {
	return []apiFunction{
		{&a.restartAppIfNecessary, "SteamAPI_RestartAppIfNecessary"},
		{&a.initFlat, "SteamAPI_InitFlat"},
		{&a.runCallbacks, "SteamAPI_RunCallbacks"},
		{&a.userStats, "SteamAPI_SteamUserStats_v013"},
		{&a.setAchievement, "SteamAPI_ISteamUserStats_SetAchievement"},
		{&a.setStatInt32, "SteamAPI_ISteamUserStats_SetStatInt32"},
		{&a.storeStats, "SteamAPI_ISteamUserStats_StoreStats"},
		{&a.resetAllStats, "SteamAPI_ISteamUserStats_ResetAllStats"},
		{&a.apps, "SteamAPI_SteamApps_v009"},
		{&a.getCurrentGameLanguage, "SteamAPI_ISteamApps_GetCurrentGameLanguage"},
		{&a.friends, "SteamAPI_SteamFriends_v018"},
		{&a.getPersonaName, "SteamAPI_ISteamFriends_GetPersonaName"},
		{&a.activateGameOverlayToStore, "SteamAPI_ISteamFriends_ActivateGameOverlayToStore"},
		{&a.activateGameOverlayToWebPage, "SteamAPI_ISteamFriends_ActivateGameOverlayToWebPage"},
		{&a.utils, "SteamAPI_SteamUtils_v011"},
		{&a.showFloatingGamepadTextInput, "SteamAPI_ISteamUtils_ShowFloatingGamepadTextInput"},
		{&a.dismissFloatingGamepadTextInput, "SteamAPI_ISteamUtils_DismissFloatingGamepadTextInput"},
		{&a.isOverlayEnabled, "SteamAPI_ISteamUtils_IsOverlayEnabled"},
	}
}

// apiFunction is one function of api: a pointer to the field purego binds,
// and the name the flat library exports the function under.
type apiFunction struct {
	field any
	name  string
}
