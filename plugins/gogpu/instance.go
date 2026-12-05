package gogpu

import (
	"fmt"
	"io/fs"
	"runtime"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/gogpu/shader"
	"github.com/dvoyni/cog/plugins/platform"
	host "github.com/dvoyni/gogpu"
	"github.com/dvoyni/wgpu"
	"github.com/gogpu/gputypes"
)

// instance is the plugin's gfx.BackendSocket: it starts the fork's HostLoop
// at gfx's adapter request, and stops it at gfx's release of the instance.
type instance struct {
	// plugin holds the HostLoop and the windows the instance shares with the
	// window system.
	plugin *Plugin
	// backend is Config.Backend.
	backend gfx.Backend
}

// RequestAdapter starts the HostLoop, with no device and no window, on the
// thread gfx's Start runs on, which is main, and answers gogpu's adapter on
// Config's backend with options' power preference, or wgpu's software adapter
// when options force the fallback. A later request, a recovery's after the
// adapter's RequestDevice failed, answers the same adapter, whose next
// RequestDevice tries the replacement again. gogpu keeps running with no
// window open, and reports to the window system a window it closes by
// itself and the application's trips to the background and back, and to the
// input source each change of the keyboard layout.
func (i instance) RequestAdapter(options gfx.RequestAdapterOptions) (gfx.BackendAdapter, error) {
	if i.plugin.adapter != nil {
		return i.plugin.adapter, nil
	}
	graphicsAPI := host.GraphicsAPIVulkan
	switch i.backend {
	case gfx.BackendEmpty:
		if runtime.GOOS == "darwin" {
			graphicsAPI = host.GraphicsAPIMetal
		}
	case gfx.BackendVulkan:
	case gfx.BackendMetal:
		graphicsAPI = host.GraphicsAPIMetal
	case gfx.BackendDX12:
		graphicsAPI = host.GraphicsAPIDX12
	default:
		return nil, fmt.Errorf("gogpu: backend %d is GL or the browser's WebGPU, which the plugin never chooses", i.backend)
	}
	app := host.NewApp(host.Config{
		GraphicsAPI:          graphicsAPI,
		PowerPreference:      gputypes.PowerPreference(options.PowerPreference),
		ForceFallbackAdapter: options.ForceFallbackAdapter,
	}).SetQuitOnLastWindowClosed(false).
		OnAnyWindowClosed(windowSystem{plugin: i.plugin}.reportClosed).
		OnSuspended(windowSystem{plugin: i.plugin}.reportSuspended).
		OnResumed(windowSystem{plugin: i.plugin}.reportResumed).
		OnKeyboardLayoutChanged(inputSource{plugin: i.plugin}.reportLayoutChanged)
	loop := host.NewHostLoop(app)
	if err := loop.Start(); err != nil {
		return nil, err
	}
	i.plugin.loop = loop
	i.plugin.app = app
	i.plugin.windowsMutex.Lock()
	i.plugin.windows = map[platform.Window]*host.Window{}
	i.plugin.coveredAreas = map[platform.Window]platform.Rect{}
	i.plugin.windowsMutex.Unlock()
	i.plugin.monitors = map[platform.Window]platform.MonitorMetrics{}
	i.plugin.adapter = &adapter{loop: loop, app: app, windows: i.plugin.windows, adapter: wgpu.AdapterFromHandle(app.GPUContextProvider().Adapter())}
	return i.plugin.adapter, nil
}

// CreateSurface does nothing: gogpu made the window's surface when it opened
// it.
func (instance) CreateSurface(platform.Window, platform.NativeHandle) error { return nil }

// ReleaseSurface does nothing: the window's surface goes with it.
func (instance) ReleaseSurface(platform.Window) {}

// PreprocessShader answers gogpu/shader's Preprocess of the shader at path in
// files.
func (instance) PreprocessShader(files fs.FS, path string, defines []gfx.ShaderDefine) (string, error) {
	return shader.Preprocess(files, path, defines)
}

// Release stops the HostLoop, which closes every window still open and
// releases gogpu's device, adapter and platform, and forgets the App, the
// adapter, the windows and what they had left to report, from gfx's
// Tasks.ReleaseDevice, pinned to the main thread, or from gfx's Destroy after
// a Start that failed, which runs on Spawn's thread.
func (i instance) Release() {
	if i.plugin.loop != nil {
		i.plugin.loop.Stop()
		i.plugin.loop = nil
		i.plugin.app = nil
		i.plugin.adapter = nil
	}
	i.plugin.windowsMutex.Lock()
	i.plugin.windows = nil
	i.plugin.coveredAreas = nil
	i.plugin.windowsMutex.Unlock()
	i.plugin.monitors = nil
	i.plugin.changes = nil
	i.plugin.inputChanges = nil
	i.plugin.pumpedInputChangeCount = 0
}
