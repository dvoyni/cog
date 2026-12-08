package platform_test

import (
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// stopStep is a plugin named name, which subscribes to E a job that waits
// until let is closed, when it is set, and for delay, and then appends name to
// steps, when it is set.
type stopStep[E any] struct {
	name  kernel.PluginName
	let   chan struct{}
	delay time.Duration
	steps *stopSteps
}

func (p *stopStep[E]) Name() kernel.PluginName { return p.name }

func (*stopStep[E]) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName}
}

func (p *stopStep[E]) Init(c *kernel.Configurator, _ any) error {
	step := c.RegisterTask0(func(*kernel.Kernel, kernel.NoArg) kernel.NoResult {
		if p.let != nil {
			<-p.let
		}
		time.Sleep(p.delay)
		if p.steps != nil {
			p.steps.append(string(p.name))
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
		return event, ex.Schedule(step, kernel.NoArg{}, in).Handle()
	})
	return nil
}

func (*stopStep[E]) Start(*kernel.Kernel) error { return nil }

func (*stopStep[E]) Stop(*kernel.Kernel) error { return nil }

func (*stopStep[E]) Destroy() error { return nil }

// stopSteps is the names stopStep plugins appended, in the order their jobs
// ran.
type stopSteps struct {
	mutex sync.Mutex
	names []string
}

func (s *stopSteps) append(name string) {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	s.names = append(s.names, name)
}

// TestNativeHandlesAreReleasedBeforeTheWindowSystemStopsWhicheverIsListedFirst
// quits a kernel whose release of native handles is slow: the window system's
// stop runs after it, listed before it or after it, as host's stop
// must follow gfx's release of the surfaces made on the display it closes.
func TestNativeHandlesAreReleasedBeforeTheWindowSystemStopsWhicheverIsListedFirst(t *testing.T) {
	for _, windowSystemFirst := range []bool{false, true} {
		steps := &stopSteps{}
		release := &stopStep[platform.ReleaseNativeHandlesEvent]{name: "release", delay: 50 * time.Millisecond, steps: steps}
		stop := &stopStep[platform.StopWindowSystemEvent]{name: "stop", steps: steps}
		plugins := []kernel.Plugin{platform.NewPlugin(), release, stop}
		if windowSystemFirst {
			plugins = []kernel.Plugin{platform.NewPlugin(), stop, release}
		}
		supervisor := kernel.NewSupervisor(nil)
		if _, err := supervisor.Spawn(nil, 2, plugins...); err != nil {
			t.Fatal(err)
		}
		supervisor.Terminate()
		select {
		case <-supervisor.Done():
		case <-time.After(5 * time.Second):
			t.Fatal("the kernel did not quit in 5s")
		}
		steps.mutex.Lock()
		if want := []string{"release", "stop"}; !slices.Equal(steps.names, want) {
			t.Errorf("with the window system listed first %v, the stop's jobs ran %v, want %v", windowSystemFirst, steps.names, want)
		}
		steps.mutex.Unlock()
	}
}
