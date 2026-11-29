package canvas

import "github.com/dvoyni/cog/libs/m"

// Sprite is an entry that draws an image through a transform about its
// image's pivot. It is a literal, like every other entry:
// canvas.Sprite{Image: hero, Transform: m.Translation2x3(x, y), Layer: l}.
type Sprite struct {
	// Image is what the sprite draws, the zero Image the white texel. Its
	// first draw loads it, drawn that frame; one render cannot load draws
	// render's magenta, reported once by render. An image of a render
	// texture, ImageFromTexture's, loads nothing.
	Image Image
	// Frame is the frame of Image's sheet the sprite draws, counted along
	// its rows, zero for an image of one frame. One past the sheet's last
	// draws nothing, reported once as ReportKindFrameOutOfBounds.
	Frame uint32
	// Transform maps the sprite's own space into the world, a zero one
	// read as the identity; a negative scale mirrors the sprite about its
	// image's pivot.
	Transform m.Mat2x3
	// Size is the sprite's size in its own space, zero meaning its image's
	// in texels; a zero on one axis keeps the image's aspect ratio. The
	// image's pivot lies at the origin of the sprite's own space. A
	// converted image's size is its frame's, before it is converted, so
	// its output, placed within the frame, spans more or less.
	Size m.Vec2
	// Tint multiplies the image's colour: straight alpha, premultiplied by
	// canvas, zero meaning white.
	Tint m.Color
	// Material is the 2D material the sprite is drawn with, the zero one
	// the default material.
	Material Material
	// Crop leaves part of the sprite out where it lies, so it keeps its
	// pivot, as a fill bar empties from one side; zero draws all of it. A
	// converted image's is of its output.
	Crop Crop
	// Clip is a rectangle of the world outside which the sprite draws
	// nothing, zero meaning none, as a Shape's Clip is.
	Clip m.Rect
	// DrawMode is how the sprite fills its Size with its image: stretched
	// over it, the zero, sliced by its image's Slice insets, or tiled, along
	// both axes or one.
	DrawMode DrawMode
	// TexelScale is the size in the sprite's own space a sliced sprite's
	// corners and a tiled sprite's tiles take each texel at, a TiledX or
	// TiledY sprite's along the axis it tiles alone, zero or less meaning 1,
	// for art drawn at 2x or a UI's own scale; a stretched sprite ignores
	// it.
	TexelScale float32
	// Filter is how the image's texels are read between their centres,
	// zero meaning Config.DefaultFilter. A change of filter from one entry
	// to the next in sort order breaks a batch, but for the zero Image,
	// which no filter changes.
	Filter Filter
	// Layer and Order are the sprite's sort key, as a Shape's are.
	Layer int32
	Order int32
}

// batchKey answers what the sprite shares with the entries it batches with,
// its image as drawn image, as makeImageBatchKey answers it.
func (s *Sprite) batchKey(image *drawnImage, defaultFilter Filter) batchKey {
	return makeImageBatchKey(s.Material, s.Image, image, s.Clip, s.Filter, defaultFilter)
}

// appendInstances appends to instances the sprite's instance data, its
// image's frame as atlases placed it, as appendSpriteInstance writes it,
// and answers them.
func (s *Sprite) appendInstances(instances []instanceData, atlases *atlasSet) []instanceData {
	return appendSpriteInstance(instances, s, atlases.placed(s.Image, s.Frame))
}

// findSquare answers the transform from the unit square onto the sprite's
// image, as drawn image, in the world, and the square's size in the
// sprite's own space. The image's frame spans its Size, an axis of zero
// keeping the frame's aspect, the frame's size in texels for no Size, its
// image's pivot at the origin, then its own transform, a zero one read as
// the identity; the square spans the image's region, which holds the frame
// but for a converted image's, placed by the frame's bounds.
func (s *Sprite) findSquare(image *drawnImage) (m.Mat2x3, m.Vec2) {
	frame := image.frameBounds
	if frame == (m.Rect{}) {
		frame = m.Rect{Width: image.size.X, Height: image.size.Y}
	}
	naturalSize := frame.Size()
	size := s.Size
	switch {
	case size.X == 0 && size.Y == 0:
		size = naturalSize
	case size.X == 0:
		size.X = size.Y * naturalSize.X / naturalSize.Y
	case size.Y == 0:
		size.Y = size.X * naturalSize.Y / naturalSize.X
	}
	scale := size.Div(naturalSize)
	// The pivot, from the frame's top left in the sprite's own space,
	// lands on the origin.
	pivot := image.options.Pivot
	pivotPoint := pivot.Fraction.AddS(0.5).Mul(size).Add(pivot.Texels.Mul(scale))
	// A negative size mirrors the region, so its origin and size are read
	// as they are, never ordered.
	region := image.placeRegion(size)
	squareOrigin := m.Vec2{X: region.X, Y: region.Y}.Sub(pivotPoint)
	squareSize := m.Vec2{X: region.Width, Y: region.Height}
	square := m.Mat2x3{squareSize.X, 0, 0, squareSize.Y, squareOrigin.X, squareOrigin.Y}
	if s.Transform == (m.Mat2x3{}) {
		return square, squareSize
	}
	return s.Transform.Mul(square), squareSize
}

// findBounds answers the world rectangle the sprite draws within, its image
// as drawn image: the bounding box of the part of its unit square its crop
// leaves, in the world.
func (s *Sprite) findBounds(image *drawnImage) m.Rect {
	square, _ := s.findSquare(image)
	cropBox := s.Crop.findBox()
	return square.TransformRect(m.Rect{X: cropBox.Min.X, Y: cropBox.Min.Y, Width: cropBox.Max.X - cropBox.Min.X, Height: cropBox.Max.Y - cropBox.Min.Y})
}

// DrawMode is how a sprite fills its rectangle with its image. A sprite
// has one, so it is never sliced and tiled at once.
type DrawMode uint8

const (
	// Stretched stretches the image over the sprite's rectangle.
	Stretched DrawMode = iota
	// Sliced cuts the image into nine by its ImageOptions.Slice insets and
	// keeps its corners at their texels' size, times the sprite's
	// TexelScale, stretching its edges between them along one axis and its
	// centre along both, so a panel of any size keeps its frame. It is one
	// instance, remapped as it is sampled, so it turns and mirrors whole.
	// Corners larger than the sprite are shrunk, keeping their ratio, until
	// they meet. ImageOptions.SliceHollow leaves the centre empty.
	Sliced
	// Tiled repeats the image from the sprite's top left corner, each tile
	// its texels' size times the sprite's TexelScale. An image that wraps
	// along an axis, by its ImageOptions.Wrap, tiles along it without
	// seams; along any other, each tile's edge meets the next unblended.
	Tiled
	// TiledX repeats the image along x from the sprite's left edge, as
	// Tiled does along it, and stretches it across, over the sprite's
	// height, as a tiled nine-slice's top or bottom edge lies.
	TiledX
	// TiledY is TiledX turned: it repeats the image along y from the
	// sprite's top edge and stretches it over the sprite's width, as a
	// tiled nine-slice's left or right edge lies.
	TiledY
)
