package canvas_test

import (
	"cmp"
	"image"
	"image/color"
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

// windowCapturer is a test plugin that asks for a capture of the window it
// was armed with in each frame, render refusing a request while one is
// pending, until a capture holds a picture, which it keeps: a frame that
// acquired no framebuffer captures none. A request is taken by the next
// frame's acquire, so the frame asking draws nothing captured.
type windowCapturer struct {
	testPlugin
	// mutex guards window, the window to capture; requested, set once render
	// took a request; picture, the picture once read; and pixelsPerPoint,
	// the window's pixels to a point, as the last picture read shows them.
	mutex          sync.Mutex
	window         platform.Window
	requested      bool
	picture        *image.NRGBA
	pixelsPerPoint float32
}

func (*windowCapturer) Name() kernel.PluginName { return "window capturer" }

func (c *windowCapturer) Init(configurator *kernel.Configurator, _ any) error {
	request := configurator.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, frame render.Frame) kernel.NoResult {
		c.mutex.Lock()
		defer c.mutex.Unlock()
		if c.window != (platform.Window{}) && c.picture == nil && frame.RequestCapture(c.window) == nil { // ErrCaptureBusy while one is pending
			c.requested = true
		}
		return kernel.NoResult{}
	})
	read := configurator.RegisterTask1(func(k *kernel.Kernel, event render.CapturedEvent, frame render.Frame) kernel.NoResult {
		c.mutex.Lock()
		defer c.mutex.Unlock()
		if !c.requested {
			// A capture an earlier arming asked for, which a failed test
			// left in flight.
			return kernel.NoResult{}
		}
		if picture, err := frame.ReadCapture(event); err == nil {
			c.picture = picture
			c.pixelsPerPoint = float32(picture.Bounds().Dx()) / pictureWidth
		}
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event render.FrameEvent) (render.FrameEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(request, kernel.NoArg{}, event.Ready).Handle())
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event render.CapturedEvent) (render.CapturedEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(read, event, in).Handle())
	})
	return nil
}

// capture arms the capturer with window, which the frames after ask a
// capture of until one holds a picture, forgetting any picture taken
// before.
func (c *windowCapturer) capture(window platform.Window) {
	c.mutex.Lock()
	defer c.mutex.Unlock()
	c.window = window
	c.requested = false
	c.picture = nil
}

// captureRequested answers whether render took a request for the capture,
// which a later frame acquires.
func (c *windowCapturer) captureRequested() bool {
	c.mutex.Lock()
	defer c.mutex.Unlock()
	return c.requested
}

// lastPixelsPerPoint answers the window's pixels to a point, as the last
// picture read shows them, zero before the first.
func (c *windowCapturer) lastPixelsPerPoint() float32 {
	c.mutex.Lock()
	defer c.mutex.Unlock()
	return c.pixelsPerPoint
}

// capturedPicture answers the picture captured, nil until it arrives.
func (c *windowCapturer) capturedPicture() *image.NRGBA {
	c.mutex.Lock()
	defer c.mutex.Unlock()
	return c.picture
}

// pictureWidth and pictureHeight are the size of the window captureDrawing
// draws into, in points.
const (
	pictureWidth  = 320
	pictureHeight = 240
)

// The colours pixel tests draw and expect: green and orange, opaque, which
// show as greenShown and orangeShown, and translucentOrange, 0.6 of the
// encoded (255, 85, 0) over 0.4 of what lies under it, which shows as
// translucentOverBlack over opaque black and translucentOverGreen over green;
// and opaqueBlack, opaqueWhite, opaqueRed, opaqueGreen, opaqueBlue,
// opaqueYellow and opaqueCyan as they show.
var (
	green                = m.NewColorSrgb(50.0/255, 1, 150.0/255, 1)
	greenShown           = color.NRGBA{R: 50, G: 255, B: 150, A: 255}
	orange               = m.NewColorSrgb(1, 1.0/3, 0, 1)
	orangeShown          = color.NRGBA{R: 255, G: 85, A: 255}
	translucentOrange    = m.NewColorSrgb(1, 1.0/3, 0, 0.6)
	translucentOverBlack = color.NRGBA{R: 153, G: 51, B: 0, A: 255}
	translucentOverGreen = color.NRGBA{R: 173, G: 153, B: 60, A: 255}
	opaqueBlack          = color.NRGBA{A: 255}
	opaqueWhite          = color.NRGBA{R: 255, G: 255, B: 255, A: 255}
	opaqueRed            = color.NRGBA{R: 255, A: 255}
	opaqueGreen          = color.NRGBA{G: 255, A: 255}
	opaqueBlue           = color.NRGBA{B: 255, A: 255}
	opaqueYellow         = color.NRGBA{R: 255, G: 255, A: 255}
	opaqueCyan           = color.NRGBA{G: 255, B: 255, A: 255}
)

// windowPicture is a capture of a window that the default camera drew into,
// read at points of the world.
type windowPicture struct {
	picture *image.NRGBA
	// pixelsPerPoint is the framebuffer's pixels to a point, a world unit.
	pixelsPerPoint float32
}

// captureDrawing draws the entries record records into a window of
// pictureWidth×pictureHeight points through the default camera, on the
// software adapter, in each frame a capture of the window may take, until
// one holds a picture, and answers it. The frame asking for the capture
// draws nothing, since the software adapter's time goes on shading, and
// only a later frame's is captured. It fails t when no capture arrives
// within rendertest.Timeout.
func captureDrawing(t *testing.T, record func(list canvas.CommandList)) windowPicture {
	t.Helper()
	return captureSharedDrawing(t, nil, record)
}

// captureSharedDrawing is captureDrawing under canvas configured by config,
// on the picture harness the pixel tests drawing under config share:
// spawning a harness for each picture would cost its window, its pipelines
// and its first frame each time. config is a variable of the package, the
// key its harness is found by, or nil for the default config. A test that
// expects a report, names its own plugins or reads its harness's frames
// spawns its own instead.
func captureSharedDrawing(t *testing.T, config *canvas.Config, record func(list canvas.CommandList)) windowPicture {
	t.Helper()
	return sharedPictureHarnesses.find(t, config).capture(t, record)
}

// findPixelsPerPoint answers the pixels to a point of the window
// captureDrawing draws into: its last picture's, or one of nothing when it
// has drawn none.
func findPixelsPerPoint(t *testing.T) float32 {
	t.Helper()
	if pixelsPerPoint := sharedPictureHarnesses.find(t, nil).capturer.lastPixelsPerPoint(); pixelsPerPoint != 0 {
		return pixelsPerPoint
	}
	return captureDrawing(t, func(canvas.CommandList) {}).pixelsPerPoint
}

// sharedPictureHarnesses are the picture harnesses captureSharedDrawing
// shares, spawned by the first test drawing under each config and left
// running until the test binary exits, each reporting to the test using it
// through its testRelay. Pixel tests run one at a time, so only the test's
// goroutine reads and writes them.
var sharedPictureHarnesses = pictureHarnessShares{}

// pictureHarnessShares are the shared picture harnesses by config, and
// each one's relay.
type pictureHarnessShares map[*canvas.Config]struct {
	harness pictureHarness
	relay   *testRelay
}

// find answers the shared harness of config, handed to t, spawning it when
// no test has: a spawn that skips or fails t leaves none, for the next test
// to spawn.
func (s pictureHarnessShares) find(t *testing.T, config *canvas.Config) pictureHarness {
	t.Helper()
	share, spawned := s[config]
	if !spawned {
		share.relay = &testRelay{TB: t}
		h := canvastest.NewHarness(share.relay)
		// No test reads a shared harness's frames, which would pile up.
		h.RecordNothing()
		share.harness = spawnPictureHarness(t, h, config)
		s[config] = share
	}
	share.relay.TB = t
	return share.harness
}

// testRelay is the testing.TB a shared harness reports to: the test using
// it now, which find sets before each use, while the harness's kernel is
// between beats. Cleanups are dropped, since the harness outlives every
// test: its kernel quits with the test binary.
type testRelay struct {
	testing.TB
}

// Cleanup drops cleanup.
func (*testRelay) Cleanup(func()) {}

// pixelTestAtlasPageSize is the side of the atlases' pages a pixel test
// draws with unless its config names one: small, since the software adapter
// draws a page's mips on the CPU, and every first frame draws those of the
// white texel's page.
const pixelTestAtlasPageSize = 256

// captureHarnessDrawing is captureDrawing on h, a harness not yet spawned,
// spawned as spawnPictureHarness spawns it.
func captureHarnessDrawing(t *testing.T, h *canvastest.Harness, config *canvas.Config, record func(list canvas.CommandList), plugins ...kernel.Plugin) windowPicture {
	t.Helper()
	return spawnPictureHarness(t, h, config, plugins...).capture(t, record)
}

// pictureHarness is a harness on the software adapter with a window of
// pictureWidth×pictureHeight points open and a windowCapturer, which takes
// pictures of it one after another.
type pictureHarness struct {
	*canvastest.Harness
	capturer *windowCapturer
	window   platform.Window
}

// spawnPictureHarness spawns h, a harness not yet spawned, on the software
// adapter, canvas configured by config, its pages pixelTestAtlasPageSize
// texels a side unless it names a side, with plugins listed after the
// capture's own, and opens its window.
func spawnPictureHarness(t *testing.T, h *canvastest.Harness, config *canvas.Config, plugins ...kernel.Plugin) pictureHarness {
	t.Helper()
	h.UseSoftwareAdapter()
	var spawnedConfig canvas.Config
	if config != nil {
		spawnedConfig = *config
	}
	spawnedConfig.AtlasPageSize = cmp.Or(spawnedConfig.AtlasPageSize, pixelTestAtlasPageSize)
	capturer := &windowCapturer{}
	h.Spawn(nil, &spawnedConfig, append([]kernel.Plugin{capturer, eventPump{}}, plugins...)...)
	return pictureHarness{Harness: h, capturer: capturer, window: h.OpenWindow(platform.Size{Width: pictureWidth, Height: pictureHeight})}
}

// capture draws the entries record records, as captureDrawing does, and
// answers the picture.
func (p pictureHarness) capture(t *testing.T, record func(list canvas.CommandList)) windowPicture {
	t.Helper()
	// A Wayland window gets a framebuffer only once the compositor's frame
	// callback for its last present is read, a while after it, so the test
	// steps for a time, not a count of beats.
	p.capturer.capture(p.window)
	for deadline := time.Now().Add(rendertest.Timeout); time.Now().Before(deadline); {
		if p.capturer.captureRequested() {
			p.Record(record)
		}
		p.Step()
		if picture := p.capturer.capturedPicture(); picture != nil {
			return windowPicture{picture: picture, pixelsPerPoint: p.capturer.lastPixelsPerPoint()}
		}
	}
	t.Fatalf("no capture of the window arrived within %v", rendertest.Timeout)
	return windowPicture{}
}

// pixel answers the pixel holding point, a point of the world, whose origin
// the default camera centres in the window.
func (p windowPicture) pixel(point m.Vec2) image.Point {
	return image.Point{X: int((point.X + pictureWidth/2) * p.pixelsPerPoint), Y: int((point.Y + pictureHeight/2) * p.pixelsPerPoint)}
}

// probe is a point of the world a pixel test reads, named for the test's
// message, and the colour it wants there.
type probe struct {
	name  string
	point m.Vec2
	want  color.NRGBA
}

// expect fails t for each of probes whose pixel is not the colour it wants.
func (p windowPicture) expect(t *testing.T, probes []probe) {
	t.Helper()
	for _, probe := range probes {
		if got := p.at(probe.point); got != probe.want {
			t.Errorf("%s, at %v, is %v, want %v", probe.name, probe.point, got, probe.want)
		}
	}
}

// at answers the colour of the pixel holding point, a point of the world.
func (p windowPicture) at(point m.Vec2) color.NRGBA {
	pixel := p.pixel(point)
	return p.picture.NRGBAAt(pixel.X, pixel.Y)
}

// countLit answers how many pixels are not opaque black from the pixel
// holding from to the one holding to, both included, along a row or a
// column.
func (p windowPicture) countLit(from, to m.Vec2) int {
	return len(p.collectOtherColours(from, to, opaqueBlack))
}

// collectOtherColours answers the colours of the pixels none of excluded
// from the pixel holding from to the one holding to, both included, along a
// row or a column, in order.
func (p windowPicture) collectOtherColours(from, to m.Vec2, excluded ...color.NRGBA) []color.NRGBA {
	start := p.pixel(from)
	end := p.pixel(to)
	step := image.Point{X: sign(end.X - start.X), Y: sign(end.Y - start.Y)}
	var others []color.NRGBA
	for pixel := start; ; pixel = pixel.Add(step) {
		if colour := p.picture.NRGBAAt(pixel.X, pixel.Y); !slices.Contains(excluded, colour) {
			others = append(others, colour)
		}
		if pixel == end {
			return others
		}
	}
}

// findUnitColour answers the colour of the unit whose top left is unit, of
// a pixel-perfect camera of four points a unit centred on the window, and
// whether each of its pixels is that colour.
func (p windowPicture) findUnitColour(unit m.Vec2) (color.NRGBA, bool) {
	from := p.pixel(unit.MulS(4))
	to := p.pixel(unit.AddS(1).MulS(4))
	unitColour := p.picture.NRGBAAt(from.X, from.Y)
	for y := from.Y; y < to.Y; y++ {
		for x := from.X; x < to.X; x++ {
			if p.picture.NRGBAAt(x, y) != unitColour {
				return unitColour, false
			}
		}
	}
	return unitColour, true
}

// findRegions answers rectangles of the world holding each of probes'
// points, which point answers, at least 2 points from their edges, those
// less than a point apart merged into one, for a pixel test to clip its
// entries to, drawing each once in each region: the software adapter's time
// goes on shading, and a probe reads only its own pixel. A clip is a
// scissor, a pixel drawn where its centre lies inside, so an entry draws the
// same pixels inside a region as unclipped, and, the regions apart, a
// translucent one blends once.
func findRegions[P any](probes []P, point func(P) m.Vec2) []m.Rect {
	regions := make([]m.Rect, 0, len(probes))
	for _, probe := range probes {
		regions = append(regions, m.Rect{X: point(probe).X, Y: point(probe).Y}.Inset(m.Vec2{X: -2, Y: -2}))
	}
merging:
	for i := range regions {
		for j := i + 1; j < len(regions); j++ {
			a, b := regions[i], regions[j]
			if !a.Inset(m.Vec2{X: -1, Y: -1}).Intersects(b) {
				continue
			}
			left, top := min(a.X, b.X), min(a.Y, b.Y)
			right, bottom := max(a.X+a.Width, b.X+b.Width), max(a.Y+a.Height, b.Y+b.Height)
			regions[i] = m.Rect{X: left, Y: top, Width: right - left, Height: bottom - top}
			regions = slices.Delete(regions, j, j+1)
			goto merging
		}
	}
	return regions
}

// findProbeRegions answers findRegions of probes.
func findProbeRegions(probes []probe) []m.Rect {
	return findRegions(probes, func(probe probe) m.Vec2 { return probe.point })
}

// findProfileRegions answers findRegions of probes.
func findProfileRegions(probes []profileProbe) []m.Rect {
	return findRegions(probes, func(probe profileProbe) m.Vec2 { return probe.point })
}

// sign answers -1, 0 or 1 as x is negative, zero or positive.
func sign(x int) int {
	return min(max(x, -1), 1)
}
