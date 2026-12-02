package canvas_test

import (
	"sync"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// windowFinder is a test plugin whose task, hung off canvas.FrameEvent, makes
// a texture at its first run, closes the window closing names once, and finds
// the window each of cameras draws into.
type windowFinder struct {
	testPlugin
	// mutex guards the rest: closing, the window to close in the next frame,
	// zero for none, the texture made, and found, the windows of cameras found
	// in the last frame.
	mutex   sync.Mutex
	closing platform.Window
	cameras []windowFinderEntry
	texture render.Texture
	found   []platform.Window
}

func (*windowFinder) Name() kernel.PluginName { return "window finder" }

func (f *windowFinder) Init(configurator *kernel.Configurator, _ any) error {
	find := configurator.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, inventory render.Inventory, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
		f.mutex.Lock()
		defer f.mutex.Unlock()
		if f.texture == (render.Texture{}) {
			f.texture = inventory.MakeTexture(render.TextureDescriptor{Label: "window finder", Width: 8, Height: 8, Format: render.TextureFormatRGBA8UnormSrgb}, []byte(nil))
		}
		if f.closing != (platform.Window{}) {
			manager.Get().Close(f.closing)
			f.closing = platform.Window{}
		}
		f.found = f.found[:0]
		for _, entry := range f.cameras {
			camera := entry.camera
			if entry.intoTexture {
				camera.Texture = f.texture
			}
			f.found = append(f.found, camera.FindWindow(manager.Get()))
		}
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(find, kernel.NoArg{}, event.Ready).Handle())
	})
	return nil
}

// close closes window in the next frame.
func (f *windowFinder) close(window platform.Window) {
	f.mutex.Lock()
	defer f.mutex.Unlock()
	f.closing = window
}

// foundWindows answers the windows found in the last frame.
func (f *windowFinder) foundWindows() []platform.Window {
	f.mutex.Lock()
	defer f.mutex.Unlock()
	return append([]platform.Window(nil), f.found...)
}

// windowFinderEntry is a camera whose window windowFinder finds, given the
// texture it made where intoTexture is set.
type windowFinderEntry struct {
	camera      canvas.Camera
	intoTexture bool
}

func TestFindWindowAnswersTheWindowACameraDrawsInto(t *testing.T) {
	finder := &windowFinder{}
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, finder)
	first := h.OpenWindow(platform.Size{Width: 64, Height: 48})
	second := h.OpenWindow(platform.Size{Width: 32, Height: 24})
	cameras := []struct {
		name string
		windowFinderEntry
		whileBothOpen, onceFirstClosed platform.Window
	}{
		{"no target", windowFinderEntry{}, first, second},
		{"the first window", windowFinderEntry{camera: canvas.Camera{Window: first}}, first, platform.Window{}},
		{"the second window", windowFinderEntry{camera: canvas.Camera{Window: second}}, second, second},
		{"a texture", windowFinderEntry{intoTexture: true}, platform.Window{}, platform.Window{}},
		{"the second window and a texture", windowFinderEntry{camera: canvas.Camera{Window: second}, intoTexture: true}, platform.Window{}, platform.Window{}},
	}
	finder.mutex.Lock()
	for _, camera := range cameras {
		finder.cameras = append(finder.cameras, camera.windowFinderEntry)
	}
	finder.mutex.Unlock()
	stepDrawing := func() platform.Window {
		h.Record(func(list canvas.CommandList) {
			list.SetCamera(canvas.Camera{})
			list.DrawShape(canvas.Shape{Rect: m.Rect{Width: 4, Height: 4}, Tint: m.White})
		})
		h.Step()
		frames := h.Frames()
		drawn := frames[len(frames)-1].Cameras
		if len(drawn) != 1 {
			t.Fatalf("the frame was seen through %+v, want the camera set alone", drawn)
		}
		return drawn[0].Window
	}
	expectWindows := func(state string, want func(index int) platform.Window) {
		t.Helper()
		found := finder.foundWindows()
		if len(found) != len(cameras) {
			t.Fatalf("%s, %d windows were found, want %d", state, len(found), len(cameras))
		}
		for index, camera := range cameras {
			if found[index] != want(index) {
				t.Errorf("%s, a camera naming %s draws into %v, want %v", state, camera.name, found[index], want(index))
			}
		}
	}

	drawnInto := stepDrawing()

	expectWindows("with both open", func(index int) platform.Window { return cameras[index].whileBothOpen })
	if drawnInto != first {
		t.Errorf("a camera naming no target drew into %v, want the main window, %v", drawnInto, first)
	}

	// The harness pumps platform's events only as it opens a window, which
	// closes the first, and the third is opened last.
	finder.close(first)
	stepDrawing()
	h.OpenWindow(platform.Size{Width: 16, Height: 12})
	drawnInto = stepDrawing()

	expectWindows("once the first closed", func(index int) platform.Window { return cameras[index].onceFirstClosed })
	if drawnInto != second {
		t.Errorf("once the main window closed, a camera naming no target drew into %v, want the next opened, %v", drawnInto, second)
	}
}
