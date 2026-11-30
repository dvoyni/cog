package storefront

import (
	"time"

	"github.com/dvoyni/cog/kernel"
)

// pump is the body of Tasks.Pump. In order, it adds delta to the time since
// the last upload attempted, calls the backend's Update and warns of the
// error it answers, every time, and uploads when something is pending and
// the interval has passed.
func pump(_ *kernel.Kernel, delta time.Duration, handle kernel.Write[Storefront]) kernel.NoResult {
	state := handle.Get().(*boundStorefront)
	state.sinceUploadAttempt += delta
	if err := state.backend.Get().Update(); err != nil {
		state.logger.LogWarn("storefront: the backend's update failed", "err", err)
	}
	if state.uploadPending && state.sinceUploadAttempt >= state.storeInterval {
		state.upload()
	}
	return kernel.NoResult{}
}
