package canvas

import (
	"image"

	"github.com/dvoyni/cog/libs/m"
)

// preloadedImage is what Assets.Preload made of a converted image: its
// file's size, decoded, in texels, and each frame of its sheet, its file
// decoded and the frame converted on the kernel's workers. Each frame of
// one whose file could not be decoded is taken.
type preloadedImage struct {
	fileSize image.Point
	frames   []convertedFrame
}

// convertedFrame is a frame of a preloaded image: nothing while its file
// is decoded, then the file decoded, picture, until it is converted, and
// then its converter's output, texels and their bounds within the frame,
// until its first draw takes it. A frame that does not lie within its file
// is done, of no output.
type convertedFrame struct {
	state   conversionState
	picture image.Image
	texels  []byte
	bounds  image.Rectangle
}

// conversionState is how far a preloaded frame's conversion has gone.
type conversionState uint8

const (
	// conversionDecoding is a frame whose file waits for a decode job, or
	// is being decoded by one.
	conversionDecoding conversionState = iota
	// conversionPending is a frame waiting for a conversion job, or being
	// converted by one.
	conversionPending
	// conversionDone is a frame converted, its output held for its first
	// draw.
	conversionDone
	// conversionTaken is a frame its first draw took, converted or not, or
	// that an unload, a converter's panic or its file failing to decode
	// dropped, so a decode or a conversion running drops its output.
	conversionTaken
)

// queuedConversion is a frame waiting for a conversion job, at rect in its
// file, with the converter and the colour space it is converted with.
type queuedConversion struct {
	frame     *convertedFrame
	rect      m.Recti
	converter Converter
	space     ColorSpace
}

// queuedDecode is a converted image preloaded whose file waits for a
// decode job: what was made of it, and its key, of the file's path and the
// options its frames are found and converted with.
type queuedDecode struct {
	preloaded *preloadedImage
	key       imageKey
}
