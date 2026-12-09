//go:build !js

package otosound

import (
	"errors"
	"testing"

	"github.com/dvoyni/cog/plugins/sfx/sfxtest"
)

// The application's suspend reaches the device through sfx: the context is
// suspended, so Android's stream pulls nothing and the device rests, and the
// resume wakes it.
func TestTheSuspendRestsTheDeviceAndTheResumeWakesIt(t *testing.T) {
	device := &fakeDevice{}
	plugin := NewPlugin()
	plugin.device = device
	h := sfxtest.NewHarness(t)
	h.UsePluginBackend()
	h.Configure(PluginName, quickRetry)
	h.Spawn(nil, plugin)
	waitForReady(t, plugin)

	h.Suspend()
	waitFor(t, "the device resting", device.isSuspended)
	h.Resume()
	waitFor(t, "the device waking", func() bool { return !device.isSuspended() })
}

// The flush asks for suspends and resumes while the device goroutine follows
// them, polls the device, loses it and takes it again: the device ends as the
// flush last asked, whatever it was doing when asked. Run under -race, it
// fails with the suspend asked for stored by a plain write.
func TestTheFlushAsksForSuspendsWhileTheDeviceGoroutineFollowsThem(t *testing.T) {
	device := &fakeDevice{}
	_, plugin := spawnConfiguredOverFake(t, device, quickRetry)
	waitForReady(t, plugin)
	flushSide := backend{plugin: plugin}

	for round := range 50 {
		flushSide.Suspend(round%2 == 0)
		if round%10 == 5 {
			device.unplug(errors.New("the headphones came out"))
			waitFor(t, "the Device going not ready", func() bool { return !isReady(plugin) })
			device.plugBackIn()
			waitFor(t, "the Device turning ready again", func() bool { return isReady(plugin) })
		}
	}
	flushSide.Suspend(true)
	waitFor(t, "the device resting as last asked", device.isSuspended)
	flushSide.Suspend(false)
	waitFor(t, "the device waking as last asked", func() bool { return !device.isSuspended() })
}

// The context is the process's, so a kernel ending while the application is
// suspended wakes it for the kernels after.
func TestAKernelEndingWhileSuspendedWakesTheDevice(t *testing.T) {
	device := &fakeDevice{}
	t.Run("the kernel, destroyed as it ends", func(t *testing.T) {
		_, plugin := spawnConfiguredOverFake(t, device, quickRetry)
		waitForReady(t, plugin)
		backend{plugin: plugin}.Suspend(true)
		waitFor(t, "the device resting", device.isSuspended)
	})

	if device.isSuspended() {
		t.Fatal("the kernel ended with the process's context suspended")
	}
}
