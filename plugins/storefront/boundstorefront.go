package storefront

import (
	"time"

	"github.com/dvoyni/cog/kernel"
)

// boundStorefront is the Storefront resource: the state its calls work on,
// the socket of the bound backend among it. It has the reads alone, so the
// resource cannot be asserted into writing; writableStorefront adds the
// writes.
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
}

// Language answers the backend's language.
func (s *boundStorefront) Language() string { return s.backend.Get().Language() }

// PlayerName answers the backend's name for the player.
func (s *boundStorefront) PlayerName() string { return s.backend.Get().PlayerName() }
