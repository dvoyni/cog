package canvas

import (
	"bytes"
	"errors"
	"image"
	"image/png"
	"io/fs"
	"slices"
	"sync"
	"testing"
	"testing/fstest"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/render"
)

// TestFileTableUnloadsUnderPrefix shows the prefix rule: a folder's prefix,
// ending in a slash, unloads the paths in it and not those of a folder whose
// name it begins, and a path without one only itself.
func TestFileTableUnloadsUnderPrefix(t *testing.T) {
	files := fstest.MapFS{
		"level1":           {Data: []byte("a")},
		"level1/hero.png":  {Data: []byte("b")},
		"level10/hero.png": {Data: []byte("c")},
	}
	var table fileTable
	for path := range files {
		table.stamp(files, path)
	}
	for _, file := range files {
		file.ModTime = time.Unix(1, 0)
	}
	textures := &textureCounter{}
	table.unload(textures, nil, "level1/")
	if changed := table.findChangedPaths(files); !slices.Equal(changed, []string{"level1", "level10/hero.png"}) {
		t.Fatalf("after unloading level1/, the changed paths are %q, want level1 and level10/hero.png", changed)
	}
	table.unload(textures, nil, "level1")
	if changed := table.findChangedPaths(files); !slices.Equal(changed, []string{"level10/hero.png"}) {
		t.Fatalf("after unloading level1, the changed paths are %q, want level10/hero.png", changed)
	}
	if queued := table.takeUnloadedPaths(nil); !slices.Equal(queued, []string{"level1/", "level1"}) {
		t.Fatalf("the drawing job takes %q, want level1/ then level1", queued)
	}
	if queued := table.takeUnloadedPaths(nil); len(queued) != 0 {
		t.Fatalf("the drawing job takes %q a second time, want none", queued)
	}
}

// TestFileTableRearmsReportsOfUnloadedPaths shows a report raised for a path
// logged once, again once the path or its folder is unloaded, and not when
// a sibling's path or a folder whose name its folder's begins is.
func TestFileTableRearmsReportsOfUnloadedPaths(t *testing.T) {
	canvasReporter, logged := newRecordingReporter(t)
	var table fileTable
	report := Report{Kind: ReportKindMeshFileNotLoaded, Err: errors.New("canvas: a test's report")}
	raise := func() {
		table.reportOnce(canvasReporter, "level1/hero.mesh", meshFileNotLoadedLogKey, report)
	}
	raise()
	raise()
	textures := &textureCounter{}
	table.unload(textures, canvasReporter, "level1/villain.mesh")
	table.unload(textures, canvasReporter, "level10/")
	raise()
	if count := logged.count(); count != 1 {
		t.Fatalf("raised three times with only others unloaded between, the report is logged %d times, want 1", count)
	}
	table.unload(textures, canvasReporter, "level1/hero.mesh")
	raise()
	table.unload(textures, canvasReporter, "level1/")
	raise()
	if count := logged.count(); count != 3 {
		t.Fatalf("raised after its path was unloaded and after its folder was, the report is logged %d times, want 3", count)
	}
}

// TestFileTableFindsChangedPathsReadingNone shows a changed file's path
// found, and an unchanged one's not, by their stamps alone, opening neither.
func TestFileTableFindsChangedPathsReadingNone(t *testing.T) {
	files := fstest.MapFS{
		"changed.png":   {Data: []byte("a")},
		"unchanged.png": {Data: []byte("b")},
	}
	var table fileTable
	table.stamp(files, "changed.png")
	table.stamp(files, "unchanged.png")
	files["changed.png"].Data = []byte("ab")
	if changed := table.findChangedPaths(statOnlyFS{t: t, files: files}); !slices.Equal(changed, []string{"changed.png"}) {
		t.Fatalf("the changed paths are %q, want changed.png", changed)
	}
}

// TestFileTableReleasesPreloadsOnUnload shows a preloaded texture acquired
// once in the background and released by its path's unload, and a
// converted image's file queued as it was preloaded taken by it, so its
// decode job reads nothing, its conversion job converts nothing and a
// packing after takes neither.
func TestFileTableReleasesPreloadsOnUnload(t *testing.T) {
	files := fstest.MapFS{"hero.png": {Data: encodeTestPNG(t, 2, 2)}}
	textures := &textureCounter{}
	var table fileTable
	key := sourceKey{path: "hero.png"}
	converted := ImageFromFile("hero.png", ImageOptions{Convert: DistanceField{}})
	table.preloadTexture(textures, key)
	table.preloadTexture(textures, key)
	table.preloadConverted(converted, imageNames.findKey(converted))
	if textures.acquired != 1 {
		t.Fatalf("preloaded twice, the texture is acquired %d times, want 1", textures.acquired)
	}
	table.unload(textures, nil, "villain.png")
	if textures.released != 0 {
		t.Fatalf("after another path's unload, the texture is released %d times, want 0", textures.released)
	}
	table.unload(textures, nil, "hero.png")
	if textures.released != 1 {
		t.Fatalf("after its path's unload, the texture is released %d times, want 1", textures.released)
	}
	table.decodeQueuedFile(statOnlyFS{t: t, files: files})
	table.convertQueuedFrame()
	if _, _, found := table.takePreloadedFrame("hero.png", converted, 0); found {
		t.Fatal("a packing after the unload takes the converted frame preloaded before it")
	}
	table.takePreloadedTexture(textures, key)
	if textures.released != 1 {
		t.Fatalf("a packing after the unload releases the texture again, %d times in all, want 1", textures.released)
	}
}

// TestFileTableConvertsAPreloadedSheetsFramesAheadOfTheirFirstDraws shows
// a converted sheet of two frames preloaded: its file is queued, and
// preloading it again queues none; its decode job queues both
// frames. The first, taken while still queued, holds the file decoded for
// its draw to convert, and its conversion job skips it; the second,
// converted by its job, holds its output, taken once.
func TestFileTableConvertsAPreloadedSheetsFramesAheadOfTheirFirstDraws(t *testing.T) {
	files := fstest.MapFS{"sheet.png": {Data: encodeTestPNG(t, 4, 2)}}
	var table fileTable
	sheet := ImageFromFile("sheet.png", ImageOptions{Sheet: Grid{Columns: 2}, Convert: DistanceField{Spread: 1}})
	table.preloadConverted(sheet, imageNames.findKey(sheet))
	table.preloadConverted(sheet, imageNames.findKey(sheet))
	if count := table.unscheduledDecodeCount.Load(); count != 1 {
		t.Fatalf("preloading the sheet twice queued %d files, want its 1", count)
	}
	if !table.isConverting("sheet.png", sheet) {
		t.Fatal("the sheet is not converting as its file is queued")
	}
	if count := table.decodeQueuedFile(files); count != 2 {
		t.Fatalf("the sheet's decode job queued %d frames, want its 2", count)
	}
	if !table.isConverting("sheet.png", sheet) {
		t.Fatal("the sheet is not converting as its frames are queued")
	}
	first, fileSize, found := table.takePreloadedFrame("sheet.png", sheet, 0)
	if !found || first.state != conversionPending || first.picture == nil || fileSize != image.Pt(4, 2) {
		t.Fatalf("the first frame taken while queued is %+v of a file of %v, found %v, want it pending, with the 4×2 file decoded", first, fileSize, found)
	}
	table.convertQueuedFrame()
	table.convertQueuedFrame()
	if table.isConverting("sheet.png", sheet) {
		t.Fatal("the sheet is still converting once its jobs ran")
	}
	second, _, found := table.takePreloadedFrame("sheet.png", sheet, 1)
	if !found || second.state != conversionDone || second.bounds != image.Rect(-1, -1, 3, 3) || len(second.texels) != 4*4*4 {
		t.Fatalf("the second frame is %v of %d bytes, found %v, want its 2×2 frame's field grown by 1 texel", second.bounds, len(second.texels), found)
	}
	if _, _, found := table.takePreloadedFrame("sheet.png", sheet, 1); found {
		t.Fatal("the second frame is taken twice")
	}
}

// TestFileTableLeavesAFrameTakenWhileItsFileDecodesToItsDraw shows a frame
// of a converted sheet taken before its file's decode job ran found not
// preloaded, for its draw to decode and convert, and that job queuing the
// other frame alone; and a sheet whose file cannot be decoded done, each
// of its frames taken.
func TestFileTableLeavesAFrameTakenWhileItsFileDecodesToItsDraw(t *testing.T) {
	files := fstest.MapFS{"sheet.png": {Data: encodeTestPNG(t, 4, 2)}}
	var table fileTable
	sheet := ImageFromFile("sheet.png", ImageOptions{Sheet: Grid{Columns: 2}, Convert: DistanceField{Spread: 1}})
	missing := ImageFromFile("missing.png", ImageOptions{Convert: DistanceField{Spread: 1}})
	table.preloadConverted(sheet, imageNames.findKey(sheet))
	table.preloadConverted(missing, imageNames.findKey(missing))
	if _, _, found := table.takePreloadedFrame("sheet.png", sheet, 0); found {
		t.Fatal("the first frame taken while its file was queued is found preloaded")
	}
	if count := table.decodeQueuedFile(files); count != 1 {
		t.Fatalf("the sheet's decode job queued %d frames, want the second alone", count)
	}
	table.decodeQueuedFile(files)
	if table.isConverting("missing.png", missing) {
		t.Fatal("the image whose file is missing is converting once its decode job ran")
	}
	if _, _, found := table.takePreloadedFrame("missing.png", missing, 0); found {
		t.Fatal("the frame of the image whose file is missing is found preloaded")
	}
	table.convertQueuedFrame()
	if table.isConverting("sheet.png", sheet) {
		t.Fatal("the sheet is still converting once its second frame's job ran")
	}
}

// TestFileTableAnswersAPreloadedTextureDecodingUntilRenderDecodedIt shows
// a plain image's texture preloaded decoding while render answers its body
// is not decoded, and not once it is, or once a packing took it.
func TestFileTableAnswersAPreloadedTextureDecodingUntilRenderDecodedIt(t *testing.T) {
	textures := &textureCounter{decoding: true}
	var table fileTable
	key := sourceKey{path: "hero.png"}
	if table.isDecoding(textures, key) {
		t.Fatal("a texture never preloaded is decoding")
	}
	table.preloadTexture(textures, key)
	if !table.isDecoding(textures, key) {
		t.Fatal("the texture preloaded is not decoding as render decodes it")
	}
	textures.decoding = false
	if table.isDecoding(textures, key) {
		t.Fatal("the texture preloaded is decoding once render decoded it")
	}
	textures.decoding = true
	table.takePreloadedTexture(textures, key)
	if table.isDecoding(textures, key) {
		t.Fatal("the texture preloaded is decoding once a packing took it")
	}
}

// encodeTestPNG answers a PNG of width×height transparent texels.
func encodeTestPNG(t *testing.T, width, height int) []byte {
	t.Helper()
	var encoded bytes.Buffer
	if err := png.Encode(&encoded, image.NewNRGBA(image.Rect(0, 0, width, height))); err != nil {
		t.Fatal(err)
	}
	return encoded.Bytes()
}

// textureCounter counts the textures acquired and released through it,
// answering each decoding while decoding is set.
type textureCounter struct {
	acquired, released int
	decoding           bool
}

func (r *textureCounter) AcquireTextureInBackground(string, render.TextureOptions) render.Texture {
	r.acquired++
	return render.Texture{}
}

func (r *textureCounter) TextureDecoded(render.Texture) bool {
	return !r.decoding
}

func (r *textureCounter) ReleaseTexture(render.Texture) {
	r.released++
}

// statOnlyFS is files, statting its files and failing t at any open.
type statOnlyFS struct {
	t     *testing.T
	files fs.FS
}

func (s statOnlyFS) Open(path string) (fs.File, error) {
	s.t.Errorf("%s was opened", path)
	return s.files.Open(path)
}

func (s statOnlyFS) Stat(path string) (fs.FileInfo, error) {
	return fs.Stat(s.files, path)
}

// newRecordingReporter answers a reporter logging through a kernel of no
// plugins, and the errors it logged.
func newRecordingReporter(t *testing.T) (*reporter, *errorRecorder) {
	recorder := &errorRecorder{}
	supervisor := kernel.NewSupervisor(recorder)
	id, err := supervisor.Spawn(nil, 1)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(supervisor.Terminate)
	return &reporter{logger: supervisor.GetKernel(id).Logger(), inspector: &inspector{}}, recorder
}

// errorRecorder is a kernel.LogHandler keeping the errors it is told of.
type errorRecorder struct {
	mutex  sync.Mutex
	errors []error
}

func (r *errorRecorder) LogErr(_ kernel.KernelID, err error) {
	r.mutex.Lock()
	defer r.mutex.Unlock()
	r.errors = append(r.errors, err)
}

func (r *errorRecorder) LogWarn(kernel.KernelID, string, ...any) {}

func (r *errorRecorder) LogDebug(kernel.KernelID, string, ...any) {}

// count answers how many errors r was told of.
func (r *errorRecorder) count() int {
	r.mutex.Lock()
	defer r.mutex.Unlock()
	return len(r.errors)
}

// countKind answers how many of the errors r was told of are reports of
// kind.
func (r *errorRecorder) countKind(kind ReportKind) int {
	r.mutex.Lock()
	defer r.mutex.Unlock()
	count := 0
	for _, err := range r.errors {
		var report Report
		if errors.As(err, &report) && report.Kind == kind {
			count++
		}
	}
	return count
}
