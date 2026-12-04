package canvas_test

import (
	"image"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

// gatedTrimmer is a trimmer whose first conversions wait at its gate until
// the test opens it, so a test sees what canvas does while a conversion
// runs; with its gate's panics set, each conversion panics instead.
type gatedTrimmer struct {
	trimmer
	gate *conversionGate
}

func (c gatedTrimmer) Convert(frame *image.NRGBA, space canvas.ColorSpace) ([]byte, image.Rectangle) {
	if c.gate.panics {
		panic(gatePanic)
	}
	if c.gate.callCount.Add(1) <= c.gate.heldCallCount {
		c.gate.started <- struct{}{}
		<-c.gate.opened
	}
	return c.trimmer.Convert(frame, space)
}

// gatePanic is what a gatedTrimmer whose gate panics panics with.
const gatePanic = "the gated trimmer's conversion panics"

// conversionGate holds a gatedTrimmer's first heldCallCount conversions,
// each sending on started as it begins to wait, until open closes opened.
type conversionGate struct {
	heldCallCount int32
	panics        bool
	callCount     atomic.Int32
	started       chan struct{}
	opened        chan struct{}
	openOnce      sync.Once
}

// newConversionGate answers a gate holding the first heldCallCount
// conversions.
func newConversionGate(heldCallCount int32) *conversionGate {
	return &conversionGate{heldCallCount: heldCallCount, started: make(chan struct{}, heldCallCount), opened: make(chan struct{})}
}

// stepUntilStarted steps h until count conversions held have begun to
// wait, a preloaded file's decode job scheduled as canvas next draws and
// its conversions after it, failing t once rendertest.Timeout passes.
func (g *conversionGate) stepUntilStarted(t testing.TB, h *canvastest.Harness, count int) {
	t.Helper()
	deadline := time.Now().Add(rendertest.Timeout)
	for started := 0; started < count; {
		select {
		case <-g.started:
			started++
			continue
		default:
		}
		if time.Now().After(deadline) {
			t.Fatalf("%d conversions held at the gate did not begin in %v", count, rendertest.Timeout)
		}
		h.Step()
	}
}

// waitStarted waits until count conversions held have begun to wait, and
// answers whether they did before rendertest.Timeout passed, so a goroutine
// other than the test's may wait.
func (g *conversionGate) waitStarted(count int) bool {
	timeout := time.After(rendertest.Timeout)
	for range count {
		select {
		case <-g.started:
		case <-timeout:
			return false
		}
	}
	return true
}

// open lets every conversion held, and every later one, through; it may
// be called again.
func (g *conversionGate) open() {
	g.openOnce.Do(func() { close(g.opened) })
}
