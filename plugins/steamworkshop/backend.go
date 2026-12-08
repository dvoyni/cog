//go:build windows || linux || darwin

package steamworkshop

import (
	"bytes"
	"fmt"

	"github.com/dvoyni/cog/plugins/storefront"
)

// openBackend opens Steam with config, as plugin's Init does, and answers a
// backend over it whose store page falls back through plugin's URL opener.
// It answers a backend over processSteam when Steam is open, and calls
// plugin.loadSteamAPI and opens Steam otherwise.
func openBackend(plugin *Plugin, config Config) (storefront.BackendSocket, error) {
	steamMutex.Lock()
	defer steamMutex.Unlock()
	if processSteam != nil {
		if config.AppID != processSteam.appID {
			panic(fmt.Sprintf("steamworkshop: Config.AppID %d after Steam opened for app %d: a process is one Steam app",
				config.AppID, processSteam.appID))
		}
		return &steamBackend{plugin: plugin, steam: processSteam}, nil
	}
	steamAPI, err := plugin.loadSteamAPI(config.LibraryDir)
	if err != nil {
		return &unavailableBackend{plugin: plugin, unavailable: ErrUnavailable{Err: err}}, nil
	}
	if steamAPI.restartAppIfNecessary(config.AppID) {
		return nil, ErrRelaunching{AppID: config.AppID}
	}
	var message [errorMessageSize]byte
	if result := steamAPI.initFlat(&message); result != initResultOK {
		text, _, _ := bytes.Cut(message[:], []byte{0})
		return &unavailableBackend{plugin: plugin, unavailable: ErrUnavailable{Err: ErrInitFailed{Result: result, Message: string(text)}}}, nil
	}
	steam := &openedSteam{
		appID:     config.AppID,
		api:       steamAPI,
		userStats: steamAPI.userStats(),
		apps:      steamAPI.apps(),
		friends:   steamAPI.friends(),
		utils:     steamAPI.utils(),
	}
	if config.ResetStats && steamAPI.resetAllStats(steam.userStats, true) {
		steamAPI.storeStats(steam.userStats)
	}
	processSteam = steam
	return &steamBackend{plugin: plugin, steam: steam}, nil
}
