package canvas

import (
	"fmt"
	"image"
	"io/fs"
	"slices"
	"sync"
	"sync/atomic"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/render"
)

// fileTable is what canvas keeps of each image file and mesh file it used,
// by its path, until Unload unloads the path: its stamp, its header's size
// as ImageSize read it, its preloads, and the keys of the reports raised
// for it, so unloading a path forgets all of them at once, whatever report
// a later change raises. It queues the paths unloaded for the drawing job,
// which unloads what it packed and loaded of them as it next draws, the
// files of converted images preloaded for canvas's decode jobs, and their
// frames for its conversion jobs. The drawing job, the decode and
// conversion jobs and any task holding Assets use it, so its mutex guards
// it all; a file is read, decoded or converted outside it, so other calls
// do not wait for the work, and what was made is kept only when no other
// call kept it first.
type fileTable struct {
	mutex         sync.RWMutex
	usedFiles     map[string]*usedFile
	unloadedPaths []string
	// queuedDecodes are the converted images preloaded whose files wait for
	// a decode job, and unscheduledDecodeCount how many were queued since
	// the drawing job last scheduled jobs for them, an atomic, so a frame
	// queuing none takes no lock to learn it; queuedConversions are their
	// frames waiting for a conversion job once decoded, each scheduled by
	// the decode job queuing it.
	queuedDecodes          []queuedDecode
	queuedConversions      []queuedConversion
	unscheduledDecodeCount atomic.Uint32
}

// stamp stamps the file at path in files, at its first use, unless it is
// stamped already, statting it outside the mutex: of two calls stamping it
// at once, the later's stamp is kept, either taken as it was read. It is
// called before the file is read, so a change made as it is read is seen
// by the next comparison.
func (t *fileTable) stamp(files fs.FS, path string) {
	t.mutex.RLock()
	used, found := t.usedFiles[path]
	stamped := found && used.stamped
	t.mutex.RUnlock()
	if stamped {
		return
	}
	stamp := readFileStamp(files, path)
	t.mutex.Lock()
	defer t.mutex.Unlock()
	used = t.findUsedFile(path)
	used.stamp = stamp
	used.stamped = true
}

// findSize answers the size of the image file at path in files, in texels,
// and whether its header was read: from the table, or else read from the
// header, the file stamped first, and kept, the first kept when two calls
// read it. A header that cannot be read is kept as unread, and reported,
// once for path, as ReportKindImageHeaderUnread.
func (t *fileTable) findSize(files fs.FS, reporter *reporter, path string) (m.Vec2, bool) {
	t.mutex.RLock()
	used, found := t.usedFiles[path]
	if found && used.sized {
		size := used.size
		t.mutex.RUnlock()
		return size.size, size.read
	}
	t.mutex.RUnlock()
	t.stamp(files, path)
	config, err := readImageConfig(files, path)
	var size headerSize
	if err == nil {
		size = headerSize{size: m.Vec2{X: float32(config.Width), Y: float32(config.Height)}, read: true}
	}
	t.mutex.Lock()
	defer t.mutex.Unlock()
	used = t.findUsedFile(path)
	if used.sized {
		return used.size.size, used.size.read
	}
	if err != nil {
		unread := Report{Kind: ReportKindImageHeaderUnread, Err: fmt.Errorf("canvas: reading the header of image %q: %w", path, err)}
		t.raise(reporter, used, imageHeaderUnreadLogKey+path, unread)
	}
	used.size = size
	used.sized = true
	return size.size, size.read
}

// preloadTexture preloads the file of key, of an image converting
// nothing, unless it is preloaded already: it acquires its texture through
// textures, its body decoded in render's background jobs, outside the
// mutex, and releases a texture acquired as another call preloaded it.
func (t *fileTable) preloadTexture[H textureInventory](textures H, key sourceKey) {
	t.mutex.RLock()
	used, found := t.usedFiles[key.path]
	held := false
	if found {
		_, held = used.textures[key.colorSpace]
	}
	t.mutex.RUnlock()
	if held {
		return
	}
	texture := textures.AcquireTextureInBackground(key.path, key.makeTextureOptions())
	t.mutex.Lock()
	defer t.mutex.Unlock()
	used = t.findUsedFile(key.path)
	if _, held := used.textures[key.colorSpace]; held {
		textures.ReleaseTexture(texture)
		return
	}
	if used.textures == nil {
		used.textures = map[ColorSpace]render.Texture{}
	}
	used.textures[key.colorSpace] = texture
}

// takePreloadedTexture releases through textures the texture of key
// preloaded, if any, which it forgets, as an image of it is packed, its
// packing's acquire sharing it.
func (t *fileTable) takePreloadedTexture[H textureInventory](textures H, key sourceKey) {
	t.mutex.Lock()
	defer t.mutex.Unlock()
	used, found := t.usedFiles[key.path]
	if !found {
		return
	}
	if texture, held := used.textures[key.colorSpace]; held {
		textures.ReleaseTexture(texture)
		delete(used.textures, key.colorSpace)
	}
}

// preloadConverted preloads image, of key, a converted image, unless it is
// preloaded already: it keeps each frame of its sheet as decoding, and
// queues its file for a decode job, adding one to the decodes unscheduled,
// reading nothing.
func (t *fileTable) preloadConverted(image Image, key imageKey) {
	t.mutex.RLock()
	held := t.findPreloadedImage(key.path, image) != nil
	t.mutex.RUnlock()
	if held {
		return
	}
	t.mutex.Lock()
	defer t.mutex.Unlock()
	used := t.findUsedFile(key.path)
	if used.preloadedImages[image] != nil {
		return
	}
	if used.preloadedImages == nil {
		used.preloadedImages = map[Image]*preloadedImage{}
	}
	preloaded := &preloadedImage{frames: make([]convertedFrame, key.options.countFrames())}
	used.preloadedImages[image] = preloaded
	t.queuedDecodes = append(t.queuedDecodes, queuedDecode{preloaded: preloaded, key: key})
	t.unscheduledDecodeCount.Add(1)
}

// decodeQueuedFile decodes the file queued first, unless none is or no
// frame of its image is still decoding, read from files outside the mutex,
// the file stamped first, and queues each frame still decoding that lies
// within the file for a conversion job, the others done, and answers how
// many it queued. A file that cannot be decoded has each frame still
// decoding taken, so its first draw reads it again, and loads it through
// render.
func (t *fileTable) decodeQueuedFile(files fs.FS) (queuedCount uint32) {
	queued, popped := t.popQueuedDecode()
	if !popped {
		return 0
	}
	t.stamp(files, queued.key.path)
	picture := decodeImageFile(files, queued.key.path)
	t.mutex.Lock()
	defer t.mutex.Unlock()
	preloaded := queued.preloaded
	if picture != nil {
		preloaded.fileSize = picture.Bounds().Size()
	}
	for index := range preloaded.frames {
		frame := &preloaded.frames[index]
		if frame.state != conversionDecoding {
			continue
		}
		if picture == nil {
			frame.state = conversionTaken
			continue
		}
		rect, withinFile := queued.key.options.findFrameRect(preloaded.fileSize.X, preloaded.fileSize.Y, uint32(index))
		if !withinFile {
			frame.state = conversionDone
			continue
		}
		frame.state = conversionPending
		frame.picture = picture
		t.queuedConversions = append(t.queuedConversions, queuedConversion{frame: frame, rect: rect, converter: queued.key.options.Convert, space: queued.key.options.ColorSpace})
		queuedCount++
	}
	return queuedCount
}

// convertQueuedFrame converts the frame queued first, unless none is or it
// was taken meanwhile, outside the mutex, and keeps its output for its
// first draw, unless that draw or an unload took the frame as it
// converted. A converter that panics leaves the frame taken, so its first
// draw converts it as it would one not preloaded.
func (t *fileTable) convertQueuedFrame() {
	queued, picture, popped := t.popQueuedConversion()
	if !popped {
		return
	}
	finalFrame := convertedFrame{state: conversionTaken}
	defer func() {
		t.mutex.Lock()
		defer t.mutex.Unlock()
		if queued.frame.state == conversionPending {
			*queued.frame = finalFrame
		}
	}()
	texels, bounds := convertFrame(picture, queued.rect, queued.converter, queued.space)
	finalFrame = convertedFrame{state: conversionDone, texels: texels, bounds: bounds}
}

// takePreloadedFrame takes frame of converted, an image of path, as
// Assets.Preload preloaded it, and answers the frame and its file's size:
// done, holding its output, or, while it is pending, holding the file
// decoded, for the caller to convert, a conversion running dropping its
// output; false when converted is not preloaded, its file is still
// decoding, which takes the frame for the caller to decode and convert,
// or could not be decoded, or the frame was taken before.
func (t *fileTable) takePreloadedFrame(path string, converted Image, frame uint32) (taken convertedFrame, fileSize image.Point, found bool) {
	t.mutex.Lock()
	defer t.mutex.Unlock()
	preloaded := t.findPreloadedImage(path, converted)
	if preloaded == nil || int(frame) >= len(preloaded.frames) || preloaded.frames[frame].state == conversionTaken {
		return convertedFrame{}, image.Point{}, false
	}
	taken = preloaded.frames[frame]
	preloaded.frames[frame] = convertedFrame{state: conversionTaken}
	if taken.state == conversionDecoding {
		return convertedFrame{}, image.Point{}, false
	}
	return taken, preloaded.fileSize, true
}

// isConverting answers whether a frame of image, of path, preloaded, is
// decoding or pending.
func (t *fileTable) isConverting(path string, image Image) bool {
	t.mutex.RLock()
	defer t.mutex.RUnlock()
	preloaded := t.findPreloadedImage(path, image)
	if preloaded == nil {
		return false
	}
	for _, frame := range preloaded.frames {
		if frame.state == conversionDecoding || frame.state == conversionPending {
			return true
		}
	}
	return false
}

// isDecoding answers whether the texture of key preloaded, if any, waits
// for its body's decode, as textures answers it outside the mutex.
func (t *fileTable) isDecoding[H textureInventory](textures H, key sourceKey) bool {
	t.mutex.RLock()
	used, found := t.usedFiles[key.path]
	var texture render.Texture
	held := false
	if found {
		texture, held = used.textures[key.colorSpace]
	}
	t.mutex.RUnlock()
	return held && !textures.TextureDecoded(texture)
}

// reportOnce raises report, once for path under logKey followed by path, as
// reporter.reportOnce does, recording the key under path, so unloading path
// forgets it, and the report may be raised again.
func (t *fileTable) reportOnce(reporter *reporter, path, logKey string, report Report) {
	t.mutex.Lock()
	defer t.mutex.Unlock()
	t.raise(reporter, t.findUsedFile(path), logKey+path, report)
}

// unload forgets what the table keeps of each path Unload(prefix) unloads,
// its stamp, size and preloads, releasing its preloaded textures through
// textures and taking its preloaded frames, so a decode or a conversion
// running drops its output, and the reports raised for it, so they may be raised again;
// and queues prefix for the drawing job.
func (t *fileTable) unload[H textureInventory](textures H, reporter *reporter, prefix string) {
	t.mutex.Lock()
	defer t.mutex.Unlock()
	t.unloadedPaths = append(t.unloadedPaths, prefix)
	for path, used := range t.usedFiles {
		if !isUnder(path, prefix) {
			continue
		}
		for _, texture := range used.textures {
			textures.ReleaseTexture(texture)
		}
		for _, preloaded := range used.preloadedImages {
			for index := range preloaded.frames {
				preloaded.frames[index] = convertedFrame{state: conversionTaken}
			}
		}
		for _, key := range used.reportKeys {
			reporter.forget(key)
		}
		delete(t.usedFiles, path)
	}
}

// takeUnloadedPaths appends to paths the paths queued to unload, in the
// order asked, which it forgets, and answers paths appended to.
func (t *fileTable) takeUnloadedPaths(paths []string) []string {
	t.mutex.Lock()
	defer t.mutex.Unlock()
	paths = append(paths, t.unloadedPaths...)
	clear(t.unloadedPaths)
	t.unloadedPaths = t.unloadedPaths[:0]
	return paths
}

// findChangedPaths answers, sorted, the paths stamped whose files in files
// changed since they were stamped, statting each outside the mutex, so
// other calls do not wait for the stats, and reading none.
func (t *fileTable) findChangedPaths(files fs.FS) []string {
	// stampedPath is a path stamped and its stamp, as the mutex held them.
	type stampedPath struct {
		path  string
		stamp fileStamp
	}
	t.mutex.RLock()
	stamped := make([]stampedPath, 0, len(t.usedFiles))
	for path, used := range t.usedFiles {
		if used.stamped {
			stamped = append(stamped, stampedPath{path: path, stamp: used.stamp})
		}
	}
	t.mutex.RUnlock()
	var changed []string
	for _, file := range stamped {
		if !file.stamp.matches(files, file.path) {
			changed = append(changed, file.path)
		}
	}
	slices.Sort(changed)
	return changed
}

// popQueuedDecode takes the file queued first off the decode queue, and
// answers it, or false when none is queued or no frame of its image is
// still decoding.
func (t *fileTable) popQueuedDecode() (queued queuedDecode, popped bool) {
	t.mutex.Lock()
	defer t.mutex.Unlock()
	if len(t.queuedDecodes) == 0 {
		return queuedDecode{}, false
	}
	queued = t.queuedDecodes[0]
	t.queuedDecodes[0] = queuedDecode{}
	t.queuedDecodes = t.queuedDecodes[1:]
	for _, frame := range queued.preloaded.frames {
		if frame.state == conversionDecoding {
			return queued, true
		}
	}
	return queuedDecode{}, false
}

// popQueuedConversion takes the frame queued first off the queue, and
// answers it and its file decoded, or false when none is queued or the
// one taken is no longer pending.
func (t *fileTable) popQueuedConversion() (queued queuedConversion, picture image.Image, popped bool) {
	t.mutex.Lock()
	defer t.mutex.Unlock()
	if len(t.queuedConversions) == 0 {
		return queuedConversion{}, nil, false
	}
	queued = t.queuedConversions[0]
	t.queuedConversions[0] = queuedConversion{}
	t.queuedConversions = t.queuedConversions[1:]
	if queued.frame.state != conversionPending {
		return queuedConversion{}, nil, false
	}
	return queued, queued.frame.picture, true
}

// findPreloadedImage answers image, of path, as Assets.Preload preloaded
// it, or nil when it is not. The mutex is held.
func (t *fileTable) findPreloadedImage(path string, image Image) *preloadedImage {
	used, found := t.usedFiles[path]
	if !found {
		return nil
	}
	return used.preloadedImages[image]
}

// findUsedFile answers what the table keeps of path, made when it keeps
// nothing of it. The mutex is held for writing.
func (t *fileTable) findUsedFile(path string) *usedFile {
	used, found := t.usedFiles[path]
	if !found {
		if t.usedFiles == nil {
			t.usedFiles = map[string]*usedFile{}
		}
		used = &usedFile{}
		t.usedFiles[path] = used
	}
	return used
}

// raise raises report, once for key, recording key under used. The mutex
// is held for writing, so an unload of its path forgets every key raised
// before it.
func (t *fileTable) raise(reporter *reporter, used *usedFile, key string, report Report) {
	if !slices.Contains(used.reportKeys, key) {
		used.reportKeys = append(used.reportKeys, key)
	}
	reporter.reportOnce(key, report)
}

// usedFile is what the table keeps of a file canvas used, by its path.
type usedFile struct {
	// stamp is the file's stamp, taken before it was first read, when
	// stamped.
	stamp   fileStamp
	stamped bool
	// size is its header's size, when sized.
	size  headerSize
	sized bool
	// textures are the textures of it preloaded, by colour space, acquired
	// from render, their bodies decoded in its background jobs, and held
	// until an image of it is packed, so its packing's acquire shares what
	// render decoded; preloadedImages are the converted
	// images of it preloaded, each frame held until its first draw takes
	// it, so that draw converts nothing.
	textures        map[ColorSpace]render.Texture
	preloadedImages map[Image]*preloadedImage
	// reportKeys are the keys of the reports raised for it.
	reportKeys []string
}

// textureInventory is the part of render's Inventory the table acquires,
// asks after and releases preloaded textures through, met by the Inventory
// itself or a test's counter. The methods taking it are generic over it,
// so an Inventory passed is not boxed.
type textureInventory interface {
	AcquireTextureInBackground(path string, options render.TextureOptions) render.Texture
	TextureDecoded(texture render.Texture) bool
	ReleaseTexture(texture render.Texture)
}

// headerSize is an image file's size in texels, as its header gives it,
// and whether its header was read.
type headerSize struct {
	size m.Vec2
	read bool
}

// readImageConfig answers the image file at path in files' header: its
// size and colour model, read with image.DecodeConfig, its body unread. An
// image of no texels is an error, as render's loads take it.
func readImageConfig(files fs.FS, path string) (image.Config, error) {
	file, err := files.Open(path)
	if err != nil {
		return image.Config{}, err
	}
	defer file.Close()
	config, _, err := image.DecodeConfig(file)
	if err == nil && (config.Width <= 0 || config.Height <= 0) {
		err = fmt.Errorf("an image of %d×%d texels", config.Width, config.Height)
	}
	return config, err
}
