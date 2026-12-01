package canvas

import (
	"strings"
	"sync"
	"sync/atomic"
)

// expiryBucketCount is how many buckets a layoutCache's layouts are filed
// in. A layout kept unused for fewer frames is looked at in the frame it is
// freed in alone, and one kept for more once every expiryBucketCount frames
// besides. It is a power of two, so the buckets go round evenly where the
// frame a layout would be freed in wraps past a uint64, as it does where
// Config.LayoutIdleFrames is negative, which frees none.
const expiryBucketCount = 1024

// layoutCache is the layouts of the runs laid out lately, by what shapes
// them, so a label drawn or measured frame after frame is shaped once, and
// measuring and drawing read one layout: looked up by the jobs recording
// text and measuring it, under the FontLibrary resource's read lock, so it
// is guarded by a lock of its own. A layout unused for idleFrames frames is
// freed at the end of the frame that leaves it so.
type layoutCache struct {
	// mutex guards layouts, expiryBuckets and currentFrame; a lookup takes it
	// for read, so jobs look layouts up together.
	mutex   sync.RWMutex
	layouts map[layoutInput]*cachedLayout
	// expiryBuckets is a ring of the layouts by the frame they would be freed
	// at the end of, as last used when filed, modulo its length: each bucket
	// is the first of a list linked by nextInBucket. One used since, or whose
	// frame is laps of the ring away, is filed again when its bucket is
	// looked at, so a use of a layout held writes its stamp alone.
	expiryBuckets [expiryBucketCount]*cachedLayout
	// currentFrame counts the frames ended, the frame a layout used now
	// is stamped with.
	currentFrame uint64
	idleFrames   uint64
}

// layoutInput is what a run's layout is made of, which the shaper reads
// and the cache keys by: its text, its String, or its Spans encoded by
// appendEncodedSpans when spanned, their languages and their icons' names
// and serials among them; the slot of the set it is laid out in,
// the default set's when canvas does not hold its own, so a set destroyed
// lays out anew and the layouts of the slot before go idle; its em in world
// units, Config.TextSize when its Size is zero; how it wraps, aligns and
// spaces its lines and letters, each as its Text gives it; and the language
// it is shaped and its fonts picked in, its own or the current one, but for
// the spans naming theirs.
type layoutInput struct {
	text       string
	spanned    bool
	set        *fontSetSlot
	em         float32
	wrapWidth  float32
	align      TextAlign
	lineHeight float32
	tracking   float32
	language   string
}

// cachedLayout is a layout the cache holds: the input it is made of, its
// key; the layout, its glyphs all of the run's; the glyphs it draws, each
// assigned its field, made the first time it is drawn and nil until then;
// the frame it was last used in; and the layout after it in its bucket of
// the cache's expiryBuckets.
type cachedLayout struct {
	input         layoutInput
	layout        TextLayout
	drawnGlyphs   atomic.Pointer[[]placedGlyph]
	lastUsedFrame atomic.Uint64
	nextInBucket  *cachedLayout
}

// find answers the layout of input cached, stamped as used this frame, or
// nil when none is. Only the first use in a frame writes the stamp, so jobs
// drawing one label share its stamp read-only.
func (c *layoutCache) find(input layoutInput) *cachedLayout {
	c.mutex.RLock()
	defer c.mutex.RUnlock()
	cached := c.layouts[input]
	if cached != nil && cached.lastUsedFrame.Load() != c.currentFrame {
		cached.lastUsedFrame.Store(c.currentFrame)
	}
	return cached
}

// add caches layout, made of input, unless a job laying it out at once
// cached one first, and answers the layout cached, stamped as used this
// frame, and whether it was layout.
func (c *layoutCache) add(input layoutInput, layout TextLayout) (*cachedLayout, bool) {
	c.mutex.Lock()
	defer c.mutex.Unlock()
	if cached := c.layouts[input]; cached != nil {
		cached.lastUsedFrame.Store(c.currentFrame)
		return cached, false
	}
	// A spanned input's text may be its maker's scratch, so the key keeps a
	// copy.
	if input.spanned {
		input.text = strings.Clone(input.text)
	}
	cached := &cachedLayout{input: input, layout: layout}
	cached.lastUsedFrame.Store(c.currentFrame)
	c.layouts[input] = cached
	c.putInBucket(cached)
	return cached, true
}

// endFrame frees the layouts that have now gone unused for the cache's
// idle frames, and starts the next frame. It looks at the layouts of this
// frame's bucket alone, and files those it keeps again.
func (c *layoutCache) endFrame() {
	c.mutex.Lock()
	defer c.mutex.Unlock()
	bucket := &c.expiryBuckets[c.currentFrame%expiryBucketCount]
	cached := *bucket
	*bucket = nil
	for cached != nil {
		next := cached.nextInBucket
		if c.currentFrame-cached.lastUsedFrame.Load() >= c.idleFrames {
			delete(c.layouts, cached.input)
		} else {
			c.putInBucket(cached)
		}
		cached = next
	}
	c.currentFrame++
}

// putInBucket puts cached, stamped with the frame it was last used in, in
// the bucket of the frame it would be freed at the end of, were it not used
// again. The caller holds mutex.
func (c *layoutCache) putInBucket(cached *cachedLayout) {
	expiryFrame := cached.lastUsedFrame.Load() + c.idleFrames
	bucket := &c.expiryBuckets[expiryFrame%expiryBucketCount]
	cached.nextInBucket = *bucket
	*bucket = cached
}
