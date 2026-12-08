package headless_test

import (
	"fmt"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/storefront"
	"github.com/dvoyni/cog/plugins/storefront/headless"
)

// playEvent asks the game to unlock an achievement, set a stat, pump and read
// the storefront, one job after another.
type playEvent struct{}

// game is a game's plugin over storefront, listed after it, which binds no
// backend, and the kernel's log handler, keeping what it logged and what the
// storefront answered.
type game struct {
	// mutex guards the fields below, written by the game's jobs and the
	// kernel's logging.
	mutex      sync.Mutex
	language   string
	playerName string
	opened     bool
	loggedList []string
}

func (*game) Name() kernel.PluginName { return "game" }

func (*game) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{storefront.PluginName}
}

func (g *game) Init(c *kernel.Configurator, _ any) error {
	write := c.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Write[storefront.Storefront]) kernel.NoResult {
		writable := storefront.ElevateStorefront(handle)
		writable.UnlockAchievement("ACH_FIRST_WIN")
		writable.SetStat("STAT_WINS", 1)
		opened := writable.ShowStorePage(480)
		g.mutex.Lock()
		defer g.mutex.Unlock()
		g.opened = opened
		return kernel.NoResult{}
	})
	read := c.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Read[storefront.Storefront]) kernel.NoResult {
		g.mutex.Lock()
		defer g.mutex.Unlock()
		g.language = handle.Get().Language()
		g.playerName = handle.Get().PlayerName()
		return kernel.NoResult{}
	})
	tasks, _ := c.Resource[storefront.Tasks]()
	c.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event playEvent) (playEvent, kernel.JobHandle) {
		written := ex.Schedule(write, kernel.NoArg{}, in)
		pumped := ex.Schedule(tasks.Pump, time.Minute, written.Handle())
		return event, ex.Schedule(read, kernel.NoArg{}, pumped.Handle()).Handle()
	})
	return nil
}

func (*game) Start(*kernel.Kernel) error { return nil }

func (*game) Stop(*kernel.Kernel) error { return nil }

func (*game) Destroy() error { return nil }

func (g *game) LogErr(_ kernel.KernelID, err error) {
	g.mutex.Lock()
	defer g.mutex.Unlock()
	g.loggedList = append(g.loggedList, err.Error())
}

func (g *game) LogWarn(_ kernel.KernelID, message string, args ...any) {
	g.mutex.Lock()
	defer g.mutex.Unlock()
	g.loggedList = append(g.loggedList, fmt.Sprintf("%s %v", message, args))
}

func (*game) LogDebug(kernel.KernelID, string, ...any) {}

// spawn spawns storefront, the headless plugin and the plugins after, logging
// to logHandler, and answers the kernel and the backend the plugin handed
// Config.TakeBackend. The supervisor quits when the test ends, and the test
// waits for it to be done.
func spawn(t *testing.T, logHandler kernel.LogHandler, after ...kernel.Plugin) (*kernel.Supervisor, *kernel.Kernel, *headless.Backend) {
	t.Helper()
	var backend *headless.Backend
	supervisor := kernel.NewSupervisor(logHandler)
	t.Cleanup(func() {
		supervisor.Terminate()
		waitFor(t, supervisor.Done(), "the kernel was not destroyed")
	})
	configs := map[kernel.PluginName]any{
		headless.PluginName: &headless.Config{TakeBackend: func(taken *headless.Backend) { backend = taken }},
	}
	plugins := append([]kernel.Plugin{storefront.NewPlugin(), headless.NewPlugin()}, after...)
	id, err := supervisor.Spawn(configs, 2, plugins...)
	if err != nil {
		t.Fatal(err)
	}
	if backend == nil {
		t.Fatal("the headless plugin handed Config.TakeBackend no backend")
	}
	return supervisor, supervisor.GetKernel(id), backend
}

// waitFor waits until done delivers or is closed, and fails the test with
// failure after 5 s.
func waitFor(t *testing.T, done <-chan struct{}, failure string) {
	t.Helper()
	select {
	case <-done:
	case <-time.After(5 * time.Second):
		t.Fatal(failure + " in 5s")
	}
}

// A game listing storefront and the headless plugin, and binding nothing
// itself, plays through storefront to the end with nothing logged.
func TestStorefrontRunsOnTheHeadlessBackend(t *testing.T) {
	player := &game{language: "unread", playerName: "unread", opened: true}
	supervisor, k, _ := spawn(t, player, player)
	signal := kernel.NewSignal()
	_, out := k.Publish(playEvent{})
	k.Notify(signal, out)
	waitFor(t, signal.C(), "the game's jobs did not finish")
	supervisor.Terminate()
	waitFor(t, supervisor.Done(), "the kernel was not destroyed")
	player.mutex.Lock()
	defer player.mutex.Unlock()
	if player.language != "" || player.playerName != "" {
		t.Errorf("storefront answered language %q and player name %q, want none", player.language, player.playerName)
	}
	if player.opened {
		t.Error("ShowStorePage answered true, want false")
	}
	if len(player.loggedList) != 0 {
		t.Errorf("the kernel logged %q, want nothing", player.loggedList)
	}
}
