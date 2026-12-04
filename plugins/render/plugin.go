package render

import (
	"cmp"
	"math"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
)

// PluginName is render's plugin name.
const PluginName kernel.PluginName = "render"

// Config is render's part of the kernel's config, under PluginName: how long
// render keeps what it pools, and how much it takes at once.
type Config struct {
	// TemporaryIdleFrames is how many frames something pooled may go unused
	// before render frees it; zero means 10.
	TemporaryIdleFrames int
	// TemporaryChunkSize is the size in bytes of each chunk of the arena
	// temporary buffers are ranges of, rounded up to a multiple of 4; zero
	// means 1 MiB.
	TemporaryChunkSize uint64
}

const (
	// defaultTemporaryIdleFrames is Config.TemporaryIdleFrames when it is
	// zero.
	defaultTemporaryIdleFrames = 10
	// defaultTemporaryChunkSize is Config.TemporaryChunkSize when it is zero:
	// 1 MiB.
	defaultTemporaryChunkSize uint64 = 1 << 20
)

// Plugin is render: it installs Handlers, the state of the frames in flight
// and the asset table, and publishes FrameEvent inside each gfx.DrawEvent.
type Plugin struct{}

// NewPlugin returns render.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names gfx, which render draws through, platform, and
// metronome, whose render track render_capture steps while it is paused;
// render is listed after them, so its handlers on gfx's events run after
// gfx's own.
func (*Plugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{gfx.PluginName, platform.PluginName, metronome.PluginName}
}

// Init installs the frame state, with Config's counts or their defaults where
// they are zero, and the asset table, each with the kernel's logger for
// reports, the private resource of render_inspection's calls waiting and
// the stills of render_capture pending; binds render's built-in assets as a
// read mount under the prefix
// cog.render, at the lowest priority, so any other mount holding one of
// their names overrides it; subscribes to gfx.DrawEvent, gfx.RenderEvent,
// gfx.DeviceRecoveredEvent, gfx.CapturedEvent and gfx.BufferMappedEvent,
// the Subs kept in the Handlers
// resource; subscribes to its own private events delivering readbacks,
// inspections and pass timings, arming render_inspection's and
// render_capture's calls, withdrawing render_capture's stills, stepping
// the paused render track for them and scheduling the background decode
// jobs of the textures AcquireTextureInBackground queued, whose task runs
// in the background; and binds
// render_inspection and render_capture, read-only capability.Funcs, with
// BindSocketIfDeclared, so a kernel that lists no mcp runs without them. A
// config of another type than *Config is a composition error, and panics.
func (*Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	resourceReporter := reporter{logger: configurator.Logger(), inspector: &inspector{}}
	configurator.InitResource(&frameState{
		temporaryIdleFrames: cmp.Or(pluginConfig.TemporaryIdleFrames, defaultTemporaryIdleFrames),
		temporaryChunkSize:  (cmp.Or(pluginConfig.TemporaryChunkSize, defaultTemporaryChunkSize) + 3) &^ 3,
		reporter:            resourceReporter,
	})
	configurator.InitResource(&assetTable{reporter: resourceReporter})
	configurator.InitResource(&pendingInspectionCalls{})
	configurator.InitResource(&pendingCaptures{})
	configurator.BindSocket(platform.ReadMountSocket{FS: makeAssetFS(), Priority: math.MinInt, Prefix: assetPrefix})
	beginFrameTask := configurator.RegisterTask4(beginFrame)
	writeLoadsTask := configurator.RegisterTask4(writeLoads)
	generateMipsTask := configurator.RegisterTask4(generateMips)
	readTimestampsBackTask := configurator.RegisterTask2(readTimestampsBack)
	checkClearsTask := configurator.RegisterTask1(checkClears)
	endFrameTask := configurator.RegisterTask3(endFrame)
	rewriteAssetsTask := configurator.RegisterTask4(rewriteAssets)
	findReadbackTask := configurator.RegisterTask2(findReadback)
	releaseReadbackTask := configurator.RegisterTask2(releaseReadback)
	dropInspectionTask := configurator.RegisterTask1(dropInspection)
	armInspectionCallTask := configurator.RegisterTask2(armInspectionCall)
	answerInspectionCallsTask := configurator.RegisterTask2(answerInspectionCalls)
	dropPassTimingsTask := configurator.RegisterTask1(dropPassTimings)
	armCaptureTask := configurator.RegisterTask3(armCapture)
	answerCaptureTask := configurator.RegisterTask2(answerCapture)
	withdrawCapturesTask := configurator.RegisterTask2(withdrawCaptures)
	stepRenderTrackTask := configurator.RegisterTask1(stepRenderTrack)
	decodeQueuedTextureTask := configurator.RegisterTask2(decodeQueuedTexture)
	configurator.RunInBackground(decodeQueuedTextureTask)
	configurator.InitResource(Handlers{
		RecordFrame: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.DrawEvent) (gfx.DrawEvent, kernel.JobHandle) {
			return recordFrame(ex, in, event, beginFrameTask, writeLoadsTask, generateMipsTask, readTimestampsBackTask, checkClearsTask)
		}),
		EndFrame: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.RenderEvent) (gfx.RenderEvent, kernel.JobHandle) {
			return event, ex.Schedule(endFrameTask, kernel.NoArg{}, in).Handle()
		}),
		ReloadAssets: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.DeviceRecoveredEvent) (gfx.DeviceRecoveredEvent, kernel.JobHandle) {
			return reloadAssets(ex, in, event, rewriteAssetsTask)
		}),
		DeliverCapture: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.CapturedEvent) (gfx.CapturedEvent, kernel.JobHandle) {
			return deliverCapture(ex, in, event, answerCaptureTask)
		}),
		DeliverReadback: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.BufferMappedEvent) (gfx.BufferMappedEvent, kernel.JobHandle) {
			return event, ex.Schedule(findReadbackTask, event, in).Handle()
		}),
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readbackDeliveryEvent) (readbackDeliveryEvent, kernel.JobHandle) {
		return publishReadback(ex, in, event, releaseReadbackTask)
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event inspectionDeliveryEvent) (inspectionDeliveryEvent, kernel.JobHandle) {
		return publishInspection(ex, in, event, answerInspectionCallsTask, dropInspectionTask)
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event inspectionCallEvent) (inspectionCallEvent, kernel.JobHandle) {
		return event, ex.Schedule(armInspectionCallTask, event.slot, in).Handle()
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event passTimingsDeliveryEvent) (passTimingsDeliveryEvent, kernel.JobHandle) {
		return publishPassTimings(ex, in, event, dropPassTimingsTask)
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event captureArmingEvent) (captureArmingEvent, kernel.JobHandle) {
		return event, ex.Schedule(armCaptureTask, event, in).Handle()
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event captureWithdrawalEvent) (captureWithdrawalEvent, kernel.JobHandle) {
		return event, ex.Schedule(withdrawCapturesTask, event, in).Handle()
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event captureSteppingEvent) (captureSteppingEvent, kernel.JobHandle) {
		return event, ex.Schedule(stepRenderTrackTask, event, in).Handle()
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event backgroundDecodeEvent) (backgroundDecodeEvent, kernel.JobHandle) {
		return scheduleBackgroundDecodes(ex, in, event, decodeQueuedTextureTask)
	})
	configurator.BindSocketIfDeclared(capability.Func("inspection", inspectionDescription, inspect, capability.ReadOnly()))
	configurator.BindSocketIfDeclared(capability.Func(captureName, captureDescription, capture, capability.ReadOnly()))
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin) Destroy() error { return nil }
