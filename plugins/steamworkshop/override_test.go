//go:build windows || linux || darwin

package steamworkshop

import (
	"errors"
	"fmt"
	"reflect"
	"runtime"
	"slices"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
)

func TestThePluginWrapsPlatformsKeyboardAndURLOpenerFallingBackToTheSystems(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{opensTextInput: true, overlayEnabled: true}
	game := &platformGame{}
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Terminate)
	config := map[kernel.PluginName]any{PluginName: &Config{AppID: 480}}
	id, err := supervisor.Spawn(config, 2, platform.NewPlugin(), headless.NewPlugin(), systemPlugin{}, &Plugin{loadSteamAPI: steam.load}, game)
	if err != nil {
		t.Fatal(err)
	}
	steam.wantCalls(t, openingCalls...)
	k := supervisor.GetKernel(id)
	for socket, want := range map[reflect.Type][]kernel.PluginName{
		reflect.TypeFor[platform.OnScreenKeyboardSocket](): {headless.PluginName, PluginName},
		reflect.TypeFor[platform.URLSocket]():              {"system", PluginName},
	} {
		index := slices.IndexFunc(k.Describe().Sockets, func(described kernel.SocketDescription) bool { return described.Type == socket })
		if index < 0 {
			t.Fatalf("the description has no %v", socket)
		}
		described := k.Describe().Sockets[index]
		if !slices.Equal(described.Binders, want) {
			t.Errorf("%v is bound by %v, want by %v", socket, described.Binders, want)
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

func TestListedBeforeHostSpawnPanicsNamingBoth(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{}
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Terminate)
	defer func() {
		message := fmt.Sprint(recover())
		if !strings.Contains(message, `"system"`) || !strings.Contains(message, `"steamworkshop"`) {
			t.Fatalf("Spawn panicked with %q, want a panic naming the system's plugin and steamworkshop", message)
		}
	}()
	config := map[kernel.PluginName]any{PluginName: &Config{AppID: 480}}
	_, _ = supervisor.Spawn(config, 1, &Plugin{loadSteamAPI: steam.load}, systemURLPlugin{opener: steam},
		&socketDeclarer{bound: &boundSockets{}})
}

// errSystemURLOpener is what the system's URL opener of systemPlugin answers,
// so a URL reaching it shows.
var errSystemURLOpener = errors.New("the system's URL opener was reached")

// systemPlugin binds platform's URL opener as a system's plugin does, with
// one that opens nothing, beside platform/headless, which binds the system's
// keyboard.
type systemPlugin struct{}

func (systemPlugin) Name() kernel.PluginName { return "system" }

func (systemPlugin) Dependencies() []kernel.PluginName { return nil }

func (systemPlugin) Init(c *kernel.Configurator, _ any) error {
	c.BindSocket(kernel.Fill[platform.URLSocket](systemURLOpener{}))
	return nil
}

func (systemPlugin) Start(*kernel.Kernel) error { return nil }

func (systemPlugin) Stop(*kernel.Kernel) error { return nil }

func (systemPlugin) Destroy() error { return nil }

// systemURLOpener is systemPlugin's URL opener, which answers
// errSystemURLOpener.
type systemURLOpener struct{}

func (systemURLOpener) Open(string) error { return errSystemURLOpener }

// useOverridesEvent asks platformGame to run its use under platform's
// keyboard and URL opener.
type useOverridesEvent struct{}

// platformGame is a game's plugin that binds nothing, and on
// useOverridesEvent runs use with platform's keyboard and URL opener.
type platformGame struct {
	use func(keyboard platform.WriteOnScreenKeyboard, opener platform.URLOpener)
}

func (*platformGame) Name() kernel.PluginName { return "game" }

func (*platformGame) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName}
}

func (g *platformGame) Init(c *kernel.Configurator, _ any) error {
	use := c.RegisterTask2(func(_ *kernel.Kernel, _ kernel.NoArg, keyboard kernel.Write[platform.OnScreenKeyboard], opener kernel.Read[platform.URLOpener]) kernel.NoResult {
		g.use(platform.ElevateOnScreenKeyboard(keyboard), opener.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event useOverridesEvent) (useOverridesEvent, kernel.JobHandle) {
		return event, ex.Schedule(use, kernel.NoArg{}, in).Handle()
	})
	return nil
}

func (*platformGame) Start(*kernel.Kernel) error { return nil }

func (*platformGame) Stop(*kernel.Kernel) error { return nil }

func (*platformGame) Destroy() error { return nil }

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
