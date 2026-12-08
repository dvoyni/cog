// Added for cog: this file is not the vendored code's.

//go:build windows || linux && !android

package gamepad_test

import (
	"testing"

	"github.com/dvoyni/cog/kernel"
	gamepadplugin "github.com/dvoyni/cog/plugins/gamepad"
	"github.com/dvoyni/cog/plugins/gamepad/internal/gamepad"
	"github.com/dvoyni/cog/plugins/input"
)

// socketDeclarer stands in input's place: it declares the socket the gamepad
// plugin binds, so that the test asks it as ProcessInput does.
type socketDeclarer struct {
	gamepads kernel.ExclusiveSocket[input.GamepadSocket]
}

func (*socketDeclarer) Name() kernel.PluginName { return input.PluginName }

func (*socketDeclarer) Dependencies() []kernel.PluginName { return nil }

func (d *socketDeclarer) Init(configurator *kernel.Configurator, _ any) error {
	d.gamepads = configurator.DeclareExclusiveSocket[input.GamepadSocket](false)
	return nil
}

func (*socketDeclarer) Start(*kernel.Kernel) error { return nil }

func (*socketDeclarer) Stop(*kernel.Kernel) error { return nil }

func (*socketDeclarer) Destroy() error { return nil }

// A frame of a connected gamepad allocates nothing from the plugin's socket down
// to the read of the device, which is faked: neither one in which it does
// something nor one in which it does not. Under the race detector the
// allocations are not checked.
func TestSteadyFrameAllocatesNothing(t *testing.T) {
	for _, played := range gamepad.PlayedGamepads {
		t.Run(played.Name, func(t *testing.T) {
			press := played.Play(t)

			declarer := &socketDeclarer{}
			supervisor := kernel.NewSupervisor(nil)
			if _, err := supervisor.Spawn(nil, 1, declarer, gamepadplugin.NewPlugin()); err != nil {
				t.Fatal(err)
			}
			defer func() {
				supervisor.Terminate()
				for supervisor.WaitMainThread() {
					supervisor.TickMainThread()
				}
			}()
			source := declarer.gamepads.Get()
			changes := source.AppendChanges(nil)
			if len(changes) == 0 || changes[0].Kind != input.ChangeGamepadConnected {
				t.Fatalf("the first frame changed %v, want a connection first", changes)
			}

			if got := testing.AllocsPerRun(100, func() {
				changes = source.AppendChanges(changes[:0])
				if len(changes) != 0 {
					t.Fatalf("the frame changed %v, want nothing", changes)
				}
			}); got != 0 && !raceEnabled {
				t.Errorf("a frame in which nothing is done allocates %v times, want none", got)
			}
			if press == nil {
				return
			}
			pressed := false
			if got := testing.AllocsPerRun(100, func() {
				pressed = !pressed
				press(pressed)
				changes = source.AppendChanges(changes[:0])
				if len(changes) != 1 || changes[0].Key != input.KeyGamepadSouth || changes[0].Pressed != pressed {
					t.Fatalf("the frame changed %v, want KeyGamepadSouth pressed to be %v", changes, pressed)
				}
			}); got != 0 && !raceEnabled {
				t.Errorf("a frame in which a button goes down or up allocates %v times, want none", got)
			}
		})
	}
}
