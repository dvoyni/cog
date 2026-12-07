package headless

import (
	"fmt"
	"sync"

	"github.com/dvoyni/cog/plugins/input"
)

// Gamepads is the input.GamepadSocket the plugin binds and hands to
// Config.TakeGamepads, whose gamepads are the test's calls: each
// queues what it reports, in order, for the next ProcessInput run. input gives
// each connection its input.Gamepad, which a test reads from
// input.GamepadConnectedEvent or State.Gamepads. input calls it on the main
// thread; a test calls it from any goroutine.
type Gamepads struct {
	mutex sync.Mutex
	// changes are what the next AppendChanges reports.
	changes []input.Change
	// names holds the name of the gamepad connected in each slot.
	names map[int]string
}

// newGamepads answers gamepads, none connected, for the plugin to bind to
// input.GamepadSocket.
func newGamepads() *Gamepads { return &Gamepads{names: map[int]string{}} }

// AppendChanges appends what the test's calls queued since its last call to
// changes, and answers it.
func (g *Gamepads) AppendChanges(changes []input.Change) []input.Change {
	g.mutex.Lock()
	defer g.mutex.Unlock()
	changes = append(changes, g.changes...)
	g.changes = g.changes[:0]
	return changes
}

// Name answers the name of the gamepad connected in slot, or empty.
func (g *Gamepads) Name(slot int) string {
	g.mutex.Lock()
	defer g.mutex.Unlock()
	return g.names[slot]
}

// Connect connects a gamepad of gamepadType that calls itself name, no button
// pressed and its axes at rest, and answers its slot, the lowest free one, which
// the other calls name it by.
func (g *Gamepads) Connect(gamepadType input.GamepadType, name string) int {
	g.mutex.Lock()
	defer g.mutex.Unlock()
	slot := 0
	for _, connected := g.names[slot]; connected; _, connected = g.names[slot] {
		slot++
	}
	g.names[slot] = name
	g.report(input.Change{Kind: input.ChangeGamepadConnected, Slot: slot, GamepadType: gamepadType})
	return slot
}

// Disconnect disconnects the gamepad in slot, which frees it; input releases
// the buttons it held.
func (g *Gamepads) Disconnect(slot int) {
	g.mutex.Lock()
	defer g.mutex.Unlock()
	g.report(input.Change{Kind: input.ChangeGamepadDisconnected, Slot: slot})
	delete(g.names, slot)
}

// PressButton presses button, a gamepad button, on the gamepad in slot.
func (g *Gamepads) PressButton(slot int, button input.Key) {
	g.mutex.Lock()
	defer g.mutex.Unlock()
	g.report(input.Change{Kind: input.ChangeGamepadButton, Slot: slot, Key: button, Pressed: true})
}

// ReleaseButton releases button on the gamepad in slot.
func (g *Gamepads) ReleaseButton(slot int, button input.Key) {
	g.mutex.Lock()
	defer g.mutex.Unlock()
	g.report(input.Change{Kind: input.ChangeGamepadButton, Slot: slot, Key: button})
}

// MoveAxis moves axis of the gamepad in slot to value: a stick's from -1 to 1,
// left and up negative, a trigger's from 0 to 1. It presses no button, a
// trigger's included.
func (g *Gamepads) MoveAxis(slot int, axis input.GamepadAxis, value float32) {
	g.mutex.Lock()
	defer g.mutex.Unlock()
	g.report(input.Change{Kind: input.ChangeGamepadAxis, Slot: slot, Axis: axis, AxisValue: value})
}

// report queues change, and panics when no gamepad is connected in its slot.
func (g *Gamepads) report(change input.Change) {
	if _, connected := g.names[change.Slot]; !connected {
		panic(fmt.Sprintf("headless: no gamepad is connected in slot %d", change.Slot))
	}
	g.changes = append(g.changes, change)
}
