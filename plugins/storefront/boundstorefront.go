package storefront

import (
	"time"

	"github.com/dvoyni/cog/kernel"
)

// uploadFailedKey is the once key, and the message, of a failed upload, so a
// storefront that stays unreachable is warned of once for the run.
const uploadFailedKey = "storefront: upload failed"

// boundStorefront is the Storefront resource: the state its calls work on,
// the socket of the bound backend and what the pump keeps among it. It has
// the reads alone, so the resource cannot be asserted into writing;
// writableStorefront adds the writes.
type boundStorefront struct {
	// backend is the socket of the bound backend, which resolves before any
	// Start.
	backend kernel.ExclusiveSocket[BackendSocket]
	// logger is the kernel's, kept from Init, since an unlock and a stat take
	// no *kernel.Kernel to report a refusal through.
	logger *kernel.Logger
	// storeInterval is the shortest gap between two uploads, Config's or,
	// when it is zero, defaultStoreInterval.
	storeInterval time.Duration
	// uploadPending is whether the backend accepted an unlock or a stat that
	// no upload has taken up yet.
	uploadPending bool
	// sinceUploadAttempt is the time the pump was given since the last upload
	// attempted, successful or not. It starts at storeInterval, so the first
	// upload does not wait for an interval.
	sinceUploadAttempt time.Duration
}

// newBoundStorefront returns the state of a storefront over backend, with
// nothing pending and an upload due as soon as something is.
func newBoundStorefront(backend kernel.ExclusiveSocket[BackendSocket], logger *kernel.Logger, storeInterval time.Duration) *boundStorefront {
	return &boundStorefront{
		backend:            backend,
		logger:             logger,
		storeInterval:      storeInterval,
		sinceUploadAttempt: storeInterval,
	}
}

// Language answers the backend's language.
func (s *boundStorefront) Language() string { return s.backend.Get().Language() }

// PlayerName answers the backend's name for the player.
func (s *boundStorefront) PlayerName() string { return s.backend.Get().PlayerName() }

// upload calls the backend's Store and starts the next interval, whether it
// succeeds or not. A failure leaves everything pending, and is warned of once
// for the run.
func (s *boundStorefront) upload() {
	s.sinceUploadAttempt = 0
	if err := s.backend.Get().Store(); err != nil {
		s.logger.LogWarnOnce(uploadFailedKey, uploadFailedKey, "err", err)
		return
	}
	s.uploadPending = false
}

// destroy ends the backend: it uploads once if something is pending, whatever
// the interval and never again, and then closes the backend, the last call it
// gets.
func (s *boundStorefront) destroy() {
	if s.uploadPending {
		s.upload()
	}
	s.backend.Get().Close()
}
