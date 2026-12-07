//go:build windows || linux || darwin

package storefrontsteam

import (
	"errors"
	"reflect"
	"runtime"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
)

func TestAGameOverridesPlatformsKeyboardAndURLOpenerWithSteamsFallingBackToTheSystems(t *testing.T) {
	steam := &fakeSteam{opensTextInput: true, overlayEnabled: true}
	steam.open(t, Config{AppID: 480})
	game := &overridingGame{steam: steam}
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Quit)
	id, err := supervisor.Spawn(nil, 2, platform.NewPlugin(), systemPlugin{}, game)
	if err != nil {
		t.Fatal(err)
	}
	k := supervisor.GetKernel(id)
	for _, socket := range []reflect.Type{reflect.TypeFor[platform.OnScreenKeyboardSocket](), reflect.TypeFor[platform.URLSocket]()} {
		index := slices.IndexFunc(k.Describe().Sockets, func(described kernel.SocketDescription) bool { return described.Type == socket })
		if index < 0 {
			t.Fatalf("the description has no %v", socket)
		}
		described := k.Describe().Sockets[index]
		if !slices.Equal(described.Binders, []kernel.PluginName{"system"}) || !slices.Equal(described.Overriders, []kernel.PluginName{"game"}) {
			t.Errorf("%v is bound by %v and overridden by %v, want bound by system and overridden by game", socket, described.Binders, described.Overriders)
		}
	}
	var opened bool
	var openErr, mailErr error
	game.use = func(keyboard platform.WriteOnScreenKeyboard, opener platform.URLOpener) {
		opened = keyboard.Show(platform.Window{}, platform.Rect{X: 10, Y: 20, Width: 300, Height: 40})
		keyboard.Hide(platform.Window{})
		openErr = opener.Open("https://example.com/news")
		mailErr = opener.Open("mailto:support@example.com")
	}
	_, out := k.Publish(useOverridesEvent{})
	waitForJob(t, supervisor, k, out)
	if !opened {
		t.Error("Show answered false where Steam opened its keyboard")
	}
	if openErr != nil {
		t.Errorf("Open answered %v, want nil", openErr)
	}
	if !errors.Is(mailErr, errSystemURLOpener) {
		t.Errorf("Open of a mailto: URL answered %v, want the system's URL opener's %v", mailErr, errSystemURLOpener)
	}
	steam.wantCalls(t, "ShowFloatingGamepadTextInput 4 0 10 20 300 40", "DismissFloatingGamepadTextInput 4",
		"IsOverlayEnabled 4", "ActivateGameOverlayToWebPage 3 https://example.com/news 0")
}

// errSystemURLOpener is what the system's URL opener of systemPlugin answers,
// so a URL reaching it shows.
var errSystemURLOpener = errors.New("the system's URL opener was reached")

// systemPlugin binds platform's keyboard and URL opener as a system's plugin
// does: the headless keyboard, and a URL opener that opens nothing.
type systemPlugin struct{}

func (systemPlugin) Name() kernel.PluginName { return "system" }

func (systemPlugin) Dependencies() []kernel.PluginName { return nil }

func (systemPlugin) Init(c *kernel.Configurator, _ any) error {
	c.BindSocket[platform.OnScreenKeyboardSocket](headless.NewOnScreenKeyboard())
	c.BindSocket[platform.URLSocket](systemURLOpener{})
	return nil
}

func (systemPlugin) Start(*kernel.Kernel) error { return nil }

func (systemPlugin) Stop(*kernel.Kernel) error { return nil }

func (systemPlugin) Destroy() error { return nil }

// systemURLOpener is systemPlugin's URL opener, which answers
// errSystemURLOpener.
type systemURLOpener struct{}

func (systemURLOpener) Open(string) error { return errSystemURLOpener }

// useOverridesEvent asks overridingGame to run its use under platform's
// keyboard and URL opener.
type useOverridesEvent struct{}

// overridingGame is a game's plugin that overrides platform's keyboard and
// URL opener with Steam's, and on useOverridesEvent runs use with them.
type overridingGame struct {
	steam *fakeSteam
	use   func(keyboard platform.WriteOnScreenKeyboard, opener platform.URLOpener)
}

func (*overridingGame) Name() kernel.PluginName { return "game" }

func (*overridingGame) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName}
}

func (g *overridingGame) Init(c *kernel.Configurator, _ any) error {
	c.OverrideSocket[platform.OnScreenKeyboardSocket](NewOnScreenKeyboard)
	c.OverrideSocket[platform.URLSocket](NewURLOpener)
	use := c.RegisterTask2(func(_ *kernel.Kernel, _ kernel.NoArg, keyboard kernel.Write[platform.OnScreenKeyboard], opener kernel.Read[platform.URLOpener]) kernel.NoResult {
		g.use(platform.ElevateOnScreenKeyboard(keyboard), opener.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event useOverridesEvent) (useOverridesEvent, kernel.JobHandle) {
		return event, ex.Schedule(use, kernel.NoArg{}, in).Handle()
	})
	return nil
}

func (*overridingGame) Start(*kernel.Kernel) error { return nil }

func (*overridingGame) Stop(*kernel.Kernel) error { return nil }

func (*overridingGame) Destroy() error { return nil }

// waitForJob ticks supervisor's main thread until k's job out has finished,
// failing the test after 5 s.
func waitForJob(t *testing.T, supervisor *kernel.Supervisor, k *kernel.Kernel, out kernel.JobHandle) {
	t.Helper()
	signal := kernel.NewSignal()
	k.Notify(signal, out)
	deadline := time.Now().Add(5 * time.Second)
	for {
		supervisor.TickMainThread()
		select {
		case <-signal.C():
			return
		default:
		}
		if time.Now().After(deadline) {
			t.Fatal("a job did not finish in 5 s")
		}
		runtime.Gosched()
	}
}
