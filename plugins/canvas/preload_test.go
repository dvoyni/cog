package canvas_test

import (
	"errors"
	"image"
	"strings"
	"sync/atomic"
	"testing"
	"testing/fstest"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

func TestAPreloadedConvertedImageIsConvertedAheadAndItsFirstDrawOnlyPacksIt(t *testing.T) {
	// The art's trimmed image is preloaded, answering it is not preloaded
	// yet, and frames are drawn until a conversion job has converted it. Its
	// file is then taken from the FS, and it is drawn: it is packed from
	// that job's output, put into its trimmer's atlas, converting nothing
	// more and reporting no failure to load.
	files := fstest.MapFS{}
	addArtFiles(t, files)
	convertedCount := &atomic.Int32{}
	trimmed := canvas.ImageFromFile(artPath, canvas.ImageOptions{Convert: trimmer{convertedCount: convertedCount}})
	preloaded := &atomic.Bool{}
	answeredAtPreload := true
	tool := &inspectionTool{duringFrame: func(frameIndex int, _ metronome.Beat, assets canvas.Assets, _ render.Frame) {
		if frameIndex == 0 {
			assets.Preload(trimmed)
			answeredAtPreload = assets.Preloaded(trimmed)
		}
		preloaded.Store(assets.Preloaded(trimmed))
	}}
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, &fileMounter{files: files}, tool)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})

	stepUntilPreloaded(t, h, preloaded)
	if answeredAtPreload {
		t.Error("Preloaded answered true as the art was preloaded, before its conversion")
	}
	if converted := convertedCount.Load(); converted != 1 {
		t.Errorf("the trimmer converted %d frames before the art was drawn, want the preloaded art's", converted)
	}
	delete(files, artPath)
	h.Record(makeSpriteRecord(trimmed))
	h.Step()

	drawn := h.Frames()[len(h.Frames())-1]
	if converted := convertedCount.Load(); converted != 1 {
		t.Errorf("the trimmer converted %d frames once the art was drawn, want the preloaded art's alone", converted)
	}
	if made := findLoadedTextures(drawn.Render, artPath); len(made) != 0 {
		t.Errorf("the frame first drawing the art loaded %v of it, want none, its output put into its trimmer's atlas", made)
	}
	if puts := findConvertedPuts(drawn.Render); len(puts) != 1 {
		t.Errorf("the frame first drawing the art put %+v into converters' atlases, want its output's cell", puts)
	}
}

func TestPreloadedAnswersFalseUntilEveryFrameOfAPreloadedSheetIsConverted(t *testing.T) {
	// A sheet of two frames is preloaded and the conversion of one held at
	// its gate while frames are drawn: Preloaded answers false at each.
	// Once the gate opens, it answers true.
	files := fstest.MapFS{}
	addArtFiles(t, files)
	gate := newConversionGate(1)
	defer gate.open()
	sheet := canvas.ImageFromFile(artSheetPath, canvas.ImageOptions{Sheet: canvas.Grid{Columns: 2}, Convert: gatedTrimmer{trimmer: trimmer{convertedCount: &atomic.Int32{}}, gate: gate}})
	preloaded := &atomic.Bool{}
	tool := &inspectionTool{duringFrame: func(frameIndex int, _ metronome.Beat, assets canvas.Assets, _ render.Frame) {
		if frameIndex == 0 {
			assets.Preload(sheet)
		}
		preloaded.Store(assets.Preloaded(sheet))
	}}
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, &fileMounter{files: files}, tool)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})

	h.Step()
	gate.awaitStarted(t, 1)
	for frame := range 3 {
		h.Step()
		if preloaded.Load() {
			t.Fatalf("Preloaded answered true at frame %d after the preload, as a frame's conversion was held", frame+1)
		}
	}
	gate.open()
	stepUntilPreloaded(t, h, preloaded)
}

func TestPreloadedImagesConvertInParallelOnTheKernelsWorkers(t *testing.T) {
	// Two images are preloaded, and each conversion is held at the gate
	// until both have begun, which only conversions running at once on the
	// harness's two workers do; the gate opens once both have, or once the
	// harness's timeout passes.
	files := fstest.MapFS{}
	addArtFiles(t, files)
	gate := newConversionGate(2)
	defer gate.open()
	converter := gatedTrimmer{trimmer: trimmer{convertedCount: &atomic.Int32{}}, gate: gate}
	art := canvas.ImageFromFile(artPath, canvas.ImageOptions{Convert: converter})
	sheet := canvas.ImageFromFile(artSheetPath, canvas.ImageOptions{Convert: converter})
	preloaded := &atomic.Bool{}
	tool := &inspectionTool{duringFrame: func(frameIndex int, _ metronome.Beat, assets canvas.Assets, _ render.Frame) {
		if frameIndex == 0 {
			assets.Preload(art)
			assets.Preload(sheet)
		}
		preloaded.Store(assets.Preloaded(art) && assets.Preloaded(sheet))
	}}
	bothBegan := make(chan bool, 1)
	go func() {
		defer gate.open()
		bothBegan <- gate.waitStarted(2)
	}()
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, &fileMounter{files: files}, tool)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})

	stepUntilPreloaded(t, h, preloaded)
	if !<-bothBegan {
		t.Errorf("the two images' conversions did not run at once within %v", rendertest.Timeout)
	}
}

func TestFramesDrawnWhilePreloadedImagesConvertKeepTheirPace(t *testing.T) {
	// Forty images are preloaded, each converted by a trimmer taking 10 ms,
	// 200 ms on the harness's two workers. Their conversion jobs run in the
	// background, so each frame drawn meanwhile waits at most for the
	// conversions running, and frames go on being drawn until they are
	// done; queued ahead of the frames' jobs, they would hold the frame
	// after the one scheduling them until every one had run.
	const imageCount, wantFrameCount = 40, 5
	files := fstest.MapFS{}
	addArtFiles(t, files)
	images := make([]canvas.Image, imageCount)
	for i := range images {
		// Each trimmer counts into its own counter, so each is an image of
		// its own.
		converter := slowTrimmer{trimmer{convertedCount: &atomic.Int32{}}}
		images[i] = canvas.ImageFromFile(artPath, canvas.ImageOptions{Convert: converter})
	}
	preloaded := &atomic.Bool{}
	tool := &inspectionTool{duringFrame: func(frameIndex int, _ metronome.Beat, assets canvas.Assets, _ render.Frame) {
		if frameIndex == 0 {
			for _, image := range images {
				assets.Preload(image)
			}
		}
		done := true
		for _, image := range images {
			done = done && assets.Preloaded(image)
		}
		preloaded.Store(done)
	}}
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, &fileMounter{files: files}, tool)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})

	stepUntilPreloaded(t, h, preloaded)
	if frameCount := len(h.Frames()); frameCount < wantFrameCount {
		t.Errorf("%d frames were drawn while %d images converted, want at least %d", frameCount, imageCount, wantFrameCount)
	}
}

// slowTrimmer is a trimmer whose conversion takes 10 ms more.
type slowTrimmer struct {
	trimmer
}

func (c slowTrimmer) Convert(frame *image.NRGBA, space canvas.ColorSpace) ([]byte, image.Rectangle) {
	time.Sleep(10 * time.Millisecond)
	return c.trimmer.Convert(frame, space)
}

func TestAFrameDrawnFirstWhileItsConversionRunsIsConvertedInThatDraw(t *testing.T) {
	// The art is preloaded and its conversion held at the gate; it is then
	// drawn, which converts it from the file preloaded, its file taken from
	// the FS, and puts its output into its trimmer's atlas. Preloaded
	// answers true from then, the conversion held still running, whose
	// output is dropped once the gate opens.
	files := fstest.MapFS{}
	addArtFiles(t, files)
	gate := newConversionGate(1)
	defer gate.open()
	convertedCount := &atomic.Int32{}
	art := canvas.ImageFromFile(artPath, canvas.ImageOptions{Convert: gatedTrimmer{trimmer: trimmer{convertedCount: convertedCount}, gate: gate}})
	preloaded := &atomic.Bool{}
	tool := &inspectionTool{duringFrame: func(frameIndex int, _ metronome.Beat, assets canvas.Assets, _ render.Frame) {
		if frameIndex == 0 {
			assets.Preload(art)
		}
		preloaded.Store(assets.Preloaded(art))
	}}
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, &fileMounter{files: files}, tool)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})

	h.Step()
	gate.awaitStarted(t, 1)
	delete(files, artPath)
	h.Record(makeSpriteRecord(art))
	h.Step()
	h.Step()

	if converted := convertedCount.Load(); converted != 1 {
		t.Errorf("the trimmer converted %d frames, the conversion held, want the draw's", converted)
	}
	if puts := findConvertedPuts(h.Frames()[1].Render); len(puts) != 1 {
		t.Errorf("the frame first drawing the art put %+v into converters' atlases, want its output's cell", puts)
	}
	if made := findLoadedTextures(h.Frames()[1].Render, artPath); len(made) != 0 {
		t.Errorf("the frame first drawing the art loaded %v of it, want none", made)
	}
	if !preloaded.Load() {
		t.Error("Preloaded answered false once the art was drawn, its conversion held")
	}
}

func TestAPreloadedConversionThatPanicsLeavesItsImagePreloaded(t *testing.T) {
	// The art is preloaded with a converter that panics: the kernel logs
	// its conversion job's panic, and Preloaded answers true, so a loading
	// screen waiting for it does not wait for good.
	files := fstest.MapFS{}
	addArtFiles(t, files)
	gate := newConversionGate(0)
	gate.panics = true
	art := canvas.ImageFromFile(artPath, canvas.ImageOptions{Convert: gatedTrimmer{trimmer: trimmer{convertedCount: &atomic.Int32{}}, gate: gate}})
	preloaded := &atomic.Bool{}
	tool := &inspectionTool{duringFrame: func(frameIndex int, _ metronome.Beat, assets canvas.Assets, _ render.Frame) {
		if frameIndex == 0 {
			assets.Preload(art)
		}
		preloaded.Store(assets.Preloaded(art))
	}}
	h := canvastest.NewHarness(t)
	h.ExpectError(func(logged error) bool {
		return errors.Is(logged, kernel.ErrTaskPanicked) && strings.Contains(logged.Error(), gatePanic)
	})
	h.Spawn(nil, nil, &fileMounter{files: files}, tool)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})

	stepUntilPreloaded(t, h, preloaded)
}

// stepUntilPreloaded steps h until preloaded, which a frame's job sets as
// it finds what it preloaded done, is set, failing t once
// rendertest.Timeout passes.
func stepUntilPreloaded(t *testing.T, h *canvastest.Harness, preloaded *atomic.Bool) {
	t.Helper()
	deadline := time.Now().Add(rendertest.Timeout)
	for h.Step(); !preloaded.Load(); h.Step() {
		if time.Now().After(deadline) {
			t.Fatalf("what was preloaded was not done in %v", rendertest.Timeout)
		}
	}
}
