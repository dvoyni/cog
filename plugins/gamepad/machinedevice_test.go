package gamepad

import (
	"errors"
	"os"
	"os/exec"
	"runtime"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gamepad/internal/gamepad"
	"github.com/dvoyni/cog/plugins/gamepad/internal/gamepaddb"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// virtualDevicesVariable is set in the process that plays virtual devices.
const virtualDevicesVariable = "COG_GAMEPAD_VIRTUAL_DEVICES"

// The device code plays virtual devices or the machine's for the whole process,
// so this test plays them in a process of its own.
func TestMachineDeviceReadsTheStandardLayout(t *testing.T) {
	if os.Getenv(virtualDevicesVariable) == "" {
		if runtime.GOOS == "js" {
			t.Skip("the browser runs no process")
		}
		command := exec.Command(os.Args[0], "-test.run=^TestMachineDeviceReadsTheStandardLayout$")
		command.Env = append(os.Environ(), virtualDevicesVariable+"=1", steamDeckVariable+"=")
		if output, err := command.CombinedOutput(); err != nil {
			t.Fatalf("%v\n%s", err, output)
		}
		return
	}

	layer := &machineDeviceLayer{}
	update := func(states ...gamepad.VirtualGamepadState) []device {
		t.Helper()
		if err := gamepad.Update(0, append([]gamepad.VirtualGamepadState{}, states...)); err != nil {
			t.Fatal(err)
		}
		return layer.appendDevices(nil)
	}
	makeState := func(id gamepad.ID, name string, held gamepaddb.StandardButton) gamepad.VirtualGamepadState {
		state := gamepad.VirtualGamepadState{ID: id, SDLID: "030000004c050000e60c000000000000", Name: name}
		state.StandardButtons = map[gamepaddb.StandardButton]gamepad.VirtualStandardGamepadButton{}
		for button := range gamepaddb.StandardButtonMax + 1 {
			pressed := gamepad.VirtualStandardGamepadButton{}
			if button == held {
				pressed = gamepad.VirtualStandardGamepadButton{Pressed: true, Value: 1}
			}
			state.StandardButtons[button] = pressed
		}
		return state
	}
	for button, want := range buttonKeys {
		devices := update(makeState(0, "Virtual", gamepaddb.StandardButton(button)))
		if len(devices) != 1 {
			t.Fatalf("the devices are %v, want one", devices)
		}
		now := devices[0].read()
		for index, held := range now.buttons {
			if key := input.KeyGamepadSouth + input.Key(index); held != (key == want) {
				t.Errorf("with button %d held, %v is held is %v", button, key, held)
			}
		}
	}

	state := makeState(0, "Virtual", -1)
	state.StandardButtons[gamepaddb.StandardButtonFrontBottomLeft] = gamepad.VirtualStandardGamepadButton{Value: 0.5}
	state.StandardButtons[gamepaddb.StandardButtonFrontBottomRight] = gamepad.VirtualStandardGamepadButton{Value: 1}
	state.StandardAxes = map[gamepaddb.StandardAxis]float64{
		gamepaddb.StandardAxisLeftStickHorizontal:  -1,
		gamepaddb.StandardAxisLeftStickVertical:    -0.5,
		gamepaddb.StandardAxisRightStickHorizontal: 0.5,
		gamepaddb.StandardAxisRightStickVertical:   1,
	}
	before := update(state)[0]
	want := [axisCount]float32{
		input.GamepadAxisLeftX:        -1,
		input.GamepadAxisLeftY:        -0.5,
		input.GamepadAxisRightX:       0.5,
		input.GamepadAxisRightY:       1,
		input.GamepadAxisLeftTrigger:  0.5,
		input.GamepadAxisRightTrigger: 1,
	}
	if got := before.read().axes; got != want {
		t.Errorf("the axes are %v, want %v", got, want)
	}
	if before.gamepadType() != input.GamepadTypePlayStation {
		t.Errorf("the type is %v, want PlayStation", before.gamepadType())
	}

	// One that stays is the same device, and another at its slot is not.
	if update(state)[0] != before {
		t.Error("the device that stayed is another")
	}
	state.Name = "Another"
	if update(state)[0] == before {
		t.Error("the device replaced is the same")
	}
	// A free slot, and a device without the standard layout, are no device's.
	state.ID = 2
	wheel := gamepad.VirtualGamepadState{ID: 1, SDLID: "0", Name: "Wheel", Buttons: []bool{true}}
	if devices := update(wheel, state); len(devices) != 3 || devices[0] != nil || devices[1] != nil || devices[2] == nil {
		t.Errorf("the devices are %v, want one at slot 2", devices)
	}
	if devices := update(wheel); len(devices) != 0 {
		t.Errorf("the devices are %v, want none", devices)
	}
}

// The machine's devices are read with no window of the game's, and by a kernel
// after another.
func TestMachineDevicesAreReadByOneKernelAfterAnother(t *testing.T) {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	for range 2 {
		h := spawn(t, NewPlugin())
		for range 3 {
			h.run()
		}
		if logged := h.takeLogged(); len(logged) != 0 {
			t.Fatalf("logged %v", logged)
		}
		h.quit()
	}
}

// BenchmarkMachineFrame polls the gamepads plugged in 60 times a second, which
// the hand check runs to see what a frame allocates with a device no test plays.
func BenchmarkMachineFrame(b *testing.B) {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	plugin := NewPlugin()
	if err := plugin.deviceLayer.poll(); err != nil {
		b.Fatal(err)
	}
	source := deviceSource{plugin: plugin}
	changes := source.AppendChanges(make([]input.Change, 0, 256))
	if len(changes) == 0 {
		b.Skip("no gamepad is plugged in")
	}
	for _, slot := range plugin.slots {
		if played, ok := slot.device.(machineDevice); ok {
			// On Windows, a Sony gamepad whose HID device is read is one that rumbles.
			b.Logf("plugged in: %q, rumbles: %v", played.name(), played.IsVibrationAvailable())
		}
	}
	changeCount := 0
	b.ReportAllocs()
	for b.Loop() {
		time.Sleep(time.Second / 60)
		changes = source.AppendChanges(changes[:0])
		changeCount += len(changes)
	}
	b.ReportMetric(float64(changeCount), "changes")
}

func TestOneKernelListsThePluginAtATime(t *testing.T) {
	first := spawn(t, NewPlugin())
	second := &harness{t: t}
	second.supervisor = kernel.NewSupervisor(second)
	t.Cleanup(second.supervisor.Terminate)
	spawnSecond := func() error {
		_, err := second.supervisor.Spawn(nil, 2, platform.NewPlugin(), input.NewPlugin(), NewPlugin(), second)
		return err
	}
	for range 2 {
		if err := spawnSecond(); !errors.Is(err, ErrListedTwice) {
			t.Fatalf("a second kernel listing the plugin answered %v, want %v", err, ErrListedTwice)
		}
	}
	first.quit()
	if err := spawnSecond(); err != nil {
		t.Fatal(err)
	}
	second.quit()
}
