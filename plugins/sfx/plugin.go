package sfx

import (
	"cmp"
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/platform"
)

// PluginName is sfx's plugin name.
const PluginName kernel.PluginName = "sfx"

// defaultMaxVoices is Config.MaxVoices when it is zero.
const defaultMaxVoices = 64

// defaultMaxBuses is Config.MaxBuses when it is zero.
const defaultMaxBuses = 32

// defaultEndingsHeld is Config.EndingsHeld when it is zero.
const defaultEndingsHeld = 32

// Plugin is sfx: it declares the BackendSocket a backend binds, installs
// Tasks, Handlers, the Queue, LiveVoices, the ClipTable, BusVolumes, the
// Listener and DeviceView, and binds mcp's capability voices, which an agent
// calls as sfx_voices, when a plugin declares mcp's socket. It subscribes to
// platform's ApplicationSuspendedEvent and ApplicationResumedEvent, pausing
// every voice and resting the device while the application is suspended.
type Plugin struct {
	// backend is the socket of the bound backend, and maxVoices the cap Init
	// resolved, for Start to tell the backend how many slots exist.
	backend   kernel.ExclusiveSocket[BackendSocket]
	maxVoices int
}

// Config is sfx's part of the kernel's config, under PluginName.
type Config struct {
	// MaxVoices is how many voices may exist at once; zero means 64. A play
	// that finds every slot taken steals the slot of the voice it outranks,
	// by VoiceOptions.Priority and then audibility, or ends itself, either
	// ending with ReasonStolen.
	MaxVoices int
	// MaxBuses is how many buses exist, Master among them; zero means 32. A
	// bus outside them is Master.
	MaxBuses int
	// EndingsHeld is how many of the last endings sfx keeps for an agent,
	// which sfx_voices answers beside the live voices; zero means 32. A game
	// reads every ending from VoiceEndedEvent, and never these.
	EndingsHeld int
	// PlayWhileSuspended keeps every voice playing, and the device awake,
	// while the application is suspended, between platform's
	// ApplicationSuspendedEvent and ApplicationResumedEvent, which otherwise
	// pause every voice, music included, each resuming on the sample it
	// stopped on, and let the device rest.
	PlayWhileSuspended bool
}

// NewPlugin returns sfx.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names platform, whose FS the flush reads a clip's bytes
// through; sfx is listed after it. A plugin recording into sfx, or
// scheduling its flush, is listed after sfx, since its Init reads sfx.Tasks.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName}
}

// Init declares the required BackendSocket, so a kernel no backend binds
// panics in Spawn; installs the Queue, LiveVoices, the ClipTable,
// BusVolumes, the Listener, DeviceView, the flush's private resource, the
// private ring of endings and Tasks, Flush registered and scheduled nowhere
// but on the suspend and the resume; subscribes to the suspend and the
// resume, installing Handlers; and attaches the read-only capability voices with AttachSocket, so a
// kernel that lists no mcp drops it. A config of another type than *Config,
// or a negative MaxVoices, MaxBuses or EndingsHeld, is a composition error,
// and panics.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	if pluginConfig.MaxVoices < 0 {
		panic(fmt.Sprintf("sfx: Config.MaxVoices is %d, and it may not be negative", pluginConfig.MaxVoices))
	}
	if pluginConfig.MaxBuses < 0 {
		panic(fmt.Sprintf("sfx: Config.MaxBuses is %d, and it may not be negative", pluginConfig.MaxBuses))
	}
	if pluginConfig.EndingsHeld < 0 {
		panic(fmt.Sprintf("sfx: Config.EndingsHeld is %d, and it may not be negative", pluginConfig.EndingsHeld))
	}
	p.maxVoices = cmp.Or(pluginConfig.MaxVoices, defaultMaxVoices)
	maxBuses := cmp.Or(pluginConfig.MaxBuses, defaultMaxBuses)
	endingsHeld := cmp.Or(pluginConfig.EndingsHeld, defaultEndingsHeld)
	p.backend = configurator.DeclareExclusiveSocket[BackendSocket](false)
	configurator.InitResource(makeQueue(p.maxVoices, maxBuses))
	configurator.InitResource(makeLiveVoices(p.maxVoices))
	configurator.InitResource(makeClipTable())
	configurator.InitResource(makeBusVolumes(maxBuses))
	configurator.InitResource(makeListener())
	configurator.InitResource(deviceView{})
	configurator.InitResource(newFlushState(p.backend, p.maxVoices))
	configurator.InitResource(newEndingRing(endingsHeld))
	tasks := Tasks{Flush: configurator.RegisterTask(makeFlushBody)}
	configurator.InitResource(tasks)
	recordSuspendTask := configurator.RegisterTask1(recordSuspend)
	playWhileSuspended := pluginConfig.PlayWhileSuspended
	configurator.InitResource(Handlers{
		PauseVoices: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.ApplicationSuspendedEvent) (platform.ApplicationSuspendedEvent, kernel.JobHandle) {
			return scheduleSuspend(ex, in, event, true, playWhileSuspended, recordSuspendTask, tasks.Flush)
		}),
		ResumeVoices: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.ApplicationResumedEvent) (platform.ApplicationResumedEvent, kernel.JobHandle) {
			return scheduleSuspend(ex, in, event, false, playWhileSuspended, recordSuspendTask, tasks.Flush)
		}),
	})
	configurator.AttachSocket(capability.Task(configurator, voicesName, fmt.Sprintf(voicesDescription, endingsHeld), listVoices, capability.ReadOnly()))
	return nil
}

// Start tells the bound backend how many slots exist, before any flush.
func (p *Plugin) Start(*kernel.Kernel) error {
	p.backend.Get().Voices(p.maxVoices)
	return nil
}

// Stop does nothing: sfx publishes nothing for the voices still live when
// the kernel is destroyed.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
