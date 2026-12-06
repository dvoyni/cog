//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3_test

import (
	"errors"
	"fmt"
	"runtime"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/sdl3"
	"github.com/dvoyni/cog/plugins/sdl3/internal/sdl"
)

func TestPlatformSuite(t *testing.T) { platformtest.Run(t, &driver{}) }

func BenchmarkPlatformSuite(b *testing.B) { platformtest.Benchmark(b, &driver{}) }

// driver runs platformtest's suite against sdl3: it pushes what only the
// system sends onto SDL's own queue, through export_test.go, and reads what
// the system shows as SDL tells it. A layout switch is the system's own, in
// layoutswitch_*_test.go.
type driver struct {
	// plugin is the plugin Plugin last answered.
	plugin *sdl3.Plugin
}

// errNotTaken is what a method answers when SDL took no event pushed, or the
// window it names is not open.
var errNotTaken = errors.New("SDL took no event pushed, or its window is not open")

// errNoCursorShape is what ShownCursor answers when SDL shows a cursor of no
// shape's.
var errNoCursorShape = errors.New("SDL shows a cursor of no shape's")

// pushed answers nil when SDL took what was pushed, and errNotTaken else.
func pushed(taken bool) error {
	if !taken {
		return errNotTaken
	}
	return nil
}

func (d *driver) Plugin(mainWindow *platform.WindowEntry) (kernel.Plugin, any) {
	d.plugin = sdl3.NewPlugin()
	if mainWindow == nil {
		return d.plugin, nil
	}
	return d.plugin, &sdl3.Config{MainWindow: *mainWindow}
}

func (d *driver) RequestClose(window platform.Window) error {
	return pushed(sdl3.RequestClose(d.plugin, window))
}

func (d *driver) Focus(window platform.Window, focused bool) error {
	return pushed(sdl3.ReportFocus(d.plugin, window, focused))
}

func (d *driver) Minimize(window platform.Window, minimized bool) error {
	return pushed(sdl3.ReportMinimized(d.plugin, window, minimized))
}

func (d *driver) Key(window platform.Window, key input.Key, modifiers input.Modifiers, pressed, repeat bool) error {
	return pushed(sdl3.PushInputKey(d.plugin, window, key, modifiers, pressed, repeat))
}

func (d *driver) Cross(window platform.Window, entered bool) error {
	return pushed(sdl3.PushMouseCrossing(d.plugin, window, entered))
}

func (d *driver) Motion(window platform.Window, position, delta platform.Point) error {
	return pushed(sdl3.PushMouseMotion(d.plugin, window, 0, position, delta))
}

// sdlButtons is SDL's button of each of the mouse's keys, indexed from
// KeyMouseLeft.
var sdlButtons = [...]uint8{
	input.KeyMouseLeft - input.KeyMouseLeft:   sdl.ButtonLeft,
	input.KeyMouseRight - input.KeyMouseLeft:  sdl.ButtonRight,
	input.KeyMouseMiddle - input.KeyMouseLeft: sdl.ButtonMiddle,
	input.KeyMouse4 - input.KeyMouseLeft:      sdl.ButtonX1,
	input.KeyMouse5 - input.KeyMouseLeft:      sdl.ButtonX2,
}

func (d *driver) Button(window platform.Window, button input.Key, pressed bool, position platform.Point) error {
	index := int(button) - int(input.KeyMouseLeft)
	if index < 0 || index >= len(sdlButtons) {
		return errNotTaken
	}
	return pushed(sdl3.PushMouseButton(d.plugin, window, 0, sdlButtons[index], pressed, position))
}

// Wheel pushes SDL's wheel event, whose Y counts away from the user.
func (d *driver) Wheel(window platform.Window, lines, position platform.Point) error {
	return pushed(sdl3.PushMouseWheel(d.plugin, window, lines.X, -lines.Y, position))
}

func (d *driver) Text(window platform.Window, text string) error {
	return pushed(sdl3.PushText(d.plugin, window, text))
}

func (d *driver) SwitchLayout(window platform.Window, german bool) error {
	return switchLayout(d.plugin, window, german)
}

func (d *driver) Title(window platform.Window) (string, error) {
	return sdl3.Title(d.plugin, window), nil
}

func (d *driver) Shown(window platform.Window) (bool, error) {
	return sdl3.Shown(d.plugin, window), nil
}

func (d *driver) ShownCursor() (platform.CursorShape, bool, error) {
	shape, visible, known := sdl3.ShownCursor(d.plugin)
	if !known {
		return 0, false, errNoCursorShape
	}
	return shape, visible, nil
}

func (d *driver) TextInput(window platform.Window) (bool, platform.Rect, int, error) {
	area, cursor := sdl3.TextInputArea(d.plugin, window)
	return sdl3.TextInputActive(d.plugin, window), area, cursor, nil
}

// MeetsGate answers nil: sdl3's pump and input path allocate nothing.
func (*driver) MeetsGate(platformtest.Gate) error { return nil }

// WindowSystem answers the window system SDL started its video on: on Linux
// the one of the driver SDL picked, X11 or Wayland, which the environment
// does not tell, since SDL takes X11 though there is a Wayland display whose
// compositor lacks protocols it wants, as WSLg's.
func (*driver) WindowSystem() (platform.WindowSystem, error) {
	switch runtime.GOOS {
	case "windows":
		return platform.WindowSystemWindows, nil
	case "darwin":
		return platform.WindowSystemMacOS, nil
	}
	switch driver := sdl3.VideoDriver(); driver {
	case "x11":
		return platform.WindowSystemX11, nil
	case "wayland":
		return platform.WindowSystemWayland, nil
	default:
		return 0, fmt.Errorf("SDL started its video on the %q driver, want x11 or wayland", driver)
	}
}
