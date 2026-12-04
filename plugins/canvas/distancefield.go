package canvas

import (
	"image"
	"math"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/render"
)

// defaultDistanceFieldSpread is the spread of a DistanceField whose Spread
// is zero or less, in texels.
const defaultDistanceFieldSpread = 8

// DistanceField is a Converter baking an image's alpha into a distance
// field, as an SDF material reads one: each texel's alpha holds its distance to
// the edge of the image's art, where its alpha crosses ½, its colour white,
// premultiplied, in its colour space's RGBA8 format, so the fields of one
// Spread share an atlas, and those of another draw from one of their own.
// The alpha is ½ on the edge, falling to 0 Spread texels outside it and
// rising to 1 Spread texels inside it. Its output is the image grown by
// Spread on each side, its bounds' Min Spread texels above and left of the
// image's, so it lines up with the image at any pivot and size, and its
// field reaches Spread texels beyond the art. An anti-aliased edge is found
// to within a fraction of a texel from its coverage.
type DistanceField struct {
	// Spread is how far the field reaches beyond the art and into it, in
	// the image's texels, zero or less meaning 8.
	Spread int
}

// Format answers space's RGBA8 format: RGBA8UnormSrgb for ColorSpaceSrgb
// and RGBA8Unorm for ColorSpaceLinear.
func (d DistanceField) Format(space ColorSpace) render.TextureFormat {
	return findRGBA8Format(space)
}

// Convert answers d's distance field of picture's alpha, white premultiplied
// in space's RGBA8 format, and its bounds.
func (d DistanceField) Convert(picture *image.NRGBA, space ColorSpace) (texels []byte, bounds image.Rectangle) {
	spread := d.Spread
	if spread <= 0 {
		spread = defaultDistanceFieldSpread
	}
	pictureBounds := picture.Bounds()
	bounds = pictureBounds.Inset(-spread)
	width := bounds.Dx()
	coverage := make([]float32, width*bounds.Dy())
	for y := pictureBounds.Min.Y; y < pictureBounds.Max.Y; y++ {
		for x := pictureBounds.Min.X; x < pictureBounds.Max.X; x++ {
			coverage[(y-bounds.Min.Y)*width+x-bounds.Min.X] = float32(picture.Pix[picture.PixOffset(x, y)+3]) / 255
		}
	}
	distances := measureEdgeDistances(coverage, width, bounds.Dy(), float32(spread))
	texels = make([]byte, 4*len(distances))
	for index, distance := range distances {
		alpha := uint8(255*m.Clamp01(0.5-distance/float32(2*spread)) + 0.5)
		// White premultiplied is the alpha itself in linear.
		white := alpha
		if space != ColorSpaceLinear {
			white = srgbWhiteOfAlpha[alpha]
		}
		texels[4*index] = white
		texels[4*index+1] = white
		texels[4*index+2] = white
		texels[4*index+3] = alpha
	}
	return texels, bounds
}

// srgbWhiteOfAlpha is white premultiplied by each alpha, encoded in sRGB.
var srgbWhiteOfAlpha = func() (whites [256]uint8) {
	for alpha := range whites {
		value := float32(alpha) / 255
		whites[alpha], _, _, _ = m.NewColorLinear(value, value, value, value).Srgb8()
	}
	return whites
}()

// measureEdgeDistances answers the signed distance, in texels, from the
// centre of each texel of a grid width by height, coverage holding each
// texel's fraction inside the art row by row, to the art's edge, where the
// coverage crosses ½: positive outside the art and negative inside it, its
// magnitude no more than distanceLimit, which a texel farther from the edge,
// or of a grid holding no edge, answers. It is canvas's one distance
// transform, after Gustavson and Strand's anti-aliased Euclidean distance
// transform: a texel the edge crosses measures to it along its coverage's
// gradient, and every other texel to the nearest part of the edge a texel
// of the other side or crossed by the edge holds, its seed, which
// propagateSeeds finds.
func measureEdgeDistances(coverage []float32, width, height int, distanceLimit float32) []float32 {
	sides := make([]texelSide, len(coverage))
	edges := make([]texelEdge, len(coverage))
	distances := make([]float32, len(coverage))
	for index, covered := range coverage {
		x := index % width
		y := index / width
		edges[index].start = m.Vec2{X: float32(x), Y: float32(y)}
		switch {
		case covered <= 0:
			sides[index] = sideOutside
			continue
		case covered >= 1:
			sides[index] = sideInside
			continue
		}
		sides[index] = sideCrossed
		// The gradient of the coverage, by Sobel's kernel, points into the
		// art.
		coverageAt := func(offsetX, offsetY int) float32 {
			neighbourX := min(max(x+offsetX, 0), width-1)
			neighbourY := min(max(y+offsetY, 0), height-1)
			return coverage[neighbourY*width+neighbourX]
		}
		gradient := m.Vec2{
			X: coverageAt(1, -1) + 2*coverageAt(1, 0) + coverageAt(1, 1) - coverageAt(-1, -1) - 2*coverageAt(-1, 0) - coverageAt(-1, 1),
			Y: coverageAt(-1, 1) + 2*coverageAt(0, 1) + coverageAt(1, 1) - coverageAt(-1, -1) - 2*coverageAt(0, -1) - coverageAt(1, -1),
		}
		distances[index] = findEdgeOffset(gradient, covered)
		edges[index].placeCrossing(gradient, distances[index])
	}
	squares := propagateSeeds(sides, edges, coverage, width, height, distanceLimit)
	for index, side := range sides {
		switch side {
		case sideOutside:
			distances[index] = float32(math.Sqrt(float64(squares[index])))
		case sideInside:
			distances[index] = -float32(math.Sqrt(float64(squares[index])))
		}
	}
	return distances
}

// texelSide is which side of the art's edge a texel lies on.
type texelSide uint8

const (
	// sideOutside is a texel the art covers none of.
	sideOutside texelSide = iota
	// sideInside is a texel the art wholly covers.
	sideInside
	// sideCrossed is a texel the art's edge crosses, which lies on both
	// sides, a seed of each.
	sideCrossed
)

// edgeShape is the shape of the part of the art's edge a texel holds.
type edgeShape uint8

const (
	// edgeSquare is a wholly covered or uncovered texel's square.
	edgeSquare edgeShape = iota
	// edgeSegment is the straight edge crossing a texel.
	edgeSegment
	// edgeFlat is the edge of a texel whose coverage has no gradient.
	edgeFlat
)

// texelEdge is the part of the art's edge a texel holds as a seed of the
// side it is not on, in the grid's coordinates, each texel's centre at its
// column and row, by its shape: a wholly covered or uncovered texel's square,
// about its centre, start; the straight edge crossing a texel, its normal
// along its coverage's gradient and placed by its coverage as findEdgeOffset
// places it, clipped to the texel, the segment from start to start plus
// along; or, where the coverage has no gradient, an edge placed along the
// direction to each point measured, as Gustavson and Strand place it, about
// the texel's centre, start.
type texelEdge struct {
	start m.Vec2
	along m.Vec2
	// alongInverseSquare is one over along's length squared, or zero for a
	// segment of no length.
	alongInverseSquare float32
	shape              edgeShape
}

// placeCrossing places the straight edge crossing e's texel, about its
// centre, start: its normal along gradient, which points into the art, and
// edgeOffset from the centre, as findEdgeOffset answers it, clipped to the
// texel, or, of no gradient, flat.
func (e *texelEdge) placeCrossing(gradient m.Vec2, edgeOffset float32) {
	if gradient == (m.Vec2{}) {
		e.shape = edgeFlat
		return
	}
	e.shape = edgeSegment
	// normal points out of the art, and tangent along its edge, which
	// passes through edgeNearestCentre; the edge spans from tangentStart to
	// tangentEnd along the tangent within the texel, between where it
	// crosses each axis's two sides.
	normal := gradient.Normalize().Negate()
	tangent := m.Vec2{X: -normal.Y, Y: normal.X}
	edgeNearestCentre := normal.MulS(-edgeOffset)
	tangentStart := float32(math.Inf(-1))
	tangentEnd := float32(math.Inf(1))
	for _, axisComponents := range [2][2]float32{{tangent.X, edgeNearestCentre.X}, {tangent.Y, edgeNearestCentre.Y}} {
		if axisComponents[0] == 0 {
			continue
		}
		lowSideCrossing := (-0.5 - axisComponents[1]) / axisComponents[0]
		highSideCrossing := (0.5 - axisComponents[1]) / axisComponents[0]
		tangentStart = max(tangentStart, min(lowSideCrossing, highSideCrossing))
		tangentEnd = min(tangentEnd, max(lowSideCrossing, highSideCrossing))
	}
	if tangentStart > tangentEnd {
		tangentStart = 0
		tangentEnd = 0
	}
	e.start = e.start.Add(edgeNearestCentre).Add(tangent.MulS(tangentStart))
	e.along = tangent.MulS(tangentEnd - tangentStart)
	if lengthSquared := e.along.LengthSquared(); lengthSquared > 0 {
		e.alongInverseSquare = 1 / lengthSquared
	}
}

// measureSquare answers the square of the distance from point, a texel's
// centre on side, to the part of the art's edge e holds as a seed of that
// side, its texel covering covered of the art.
func (e *texelEdge) measureSquare(point m.Vec2, side texelSide, covered float32) float32 {
	offset := point.Sub(e.start)
	switch e.shape {
	case edgeSquare:
		// max over the sign, rather than Abs, and min and max, rather than
		// Clamp01, compile without branches.
		outsideX := max(max(offset.X, -offset.X)-0.5, 0)
		outsideY := max(max(offset.Y, -offset.Y)-0.5, 0)
		return outsideX*outsideX + outsideY*outsideY
	case edgeFlat:
		if side == sideInside {
			covered = 1 - covered
		}
		distance := offset.Length() + findEdgeOffset(offset, covered)
		return distance * distance
	}
	position := min(max(offset.Dot(e.along)*e.alongInverseSquare, 0), 1)
	nearestX := offset.X - e.along.X*position
	nearestY := offset.Y - e.along.Y*position
	return nearestX*nearestX + nearestY*nearestY
}

// propagateSeeds answers, for each texel of a grid width by height wholly
// outside or inside the art, sides holding each texel's side, edges the part
// of the edge each holds and coverage its fraction inside the art, the square
// of the distance from its centre to the art's edge, no more than
// distanceLimit's square. The distance is the least, over the texels of the
// other side or crossed by the edge, its seeds, of the distance to the part
// of the edge a seed holds, measured to that rather than the seed's centre,
// since a seed whose centre is nearer may hold its edge farther. Dead
// reckoning propagates the seeds as 8SSEDT does: a sweep down the grid and
// one up, each row first along the sweep and then back, each texel taking a
// neighbour's seed where its edge lies nearer, a neighbour of the other side
// being a seed itself. A sweep passes over each strip of sweptStripWidth
// texels of a row that no seed lies near enough for a texel of it to take.
func propagateSeeds(sides []texelSide, edges []texelEdge, coverage []float32, width, height int, distanceLimit float32) []float32 {
	seeds := make([]int32, len(sides))
	squares := make([]float32, len(sides))
	for index := range sides {
		seeds[index] = -1
		squares[index] = distanceLimit * distanceLimit
	}
	stripCount := (width + sweptStripWidth - 1) / sweptStripWidth
	reachableStrips := findReachableStrips(sides, width, height, stripCount, int(distanceLimit)+1)
	for _, direction := range [2]int{1, -1} {
		for step := range height {
			y := step
			if direction < 0 {
				y = height - 1 - step
			}
			// The pass along the sweep takes from the neighbours behind it
			// in the row and in the row before; the pass back from the
			// neighbour behind it.
			for pass, neighbourOffsets := range [2][][2]int{{{-1, 0}, {-1, -1}, {0, -1}, {1, -1}}, {{1, 0}}} {
				passDirection := direction * (1 - 2*pass)
				for stripStep := range stripCount {
					strip := stripStep
					if passDirection < 0 {
						strip = stripCount - 1 - stripStep
					}
					if !reachableStrips[y*stripCount+strip] {
						continue
					}
					stripStart := strip * sweptStripWidth
					stripEnd := min(stripStart+sweptStripWidth, width)
					start := stripStart
					end := stripEnd
					if passDirection < 0 {
						start = stripEnd - 1
						end = stripStart - 1
					}
					for x := start; x != end; x += passDirection {
						index := y*width + x
						side := sides[index]
						if side == sideCrossed {
							continue
						}
						point := m.Vec2{X: float32(x), Y: float32(y)}
						for _, offset := range neighbourOffsets {
							neighbourX := x + direction*offset[0]
							neighbourY := y + direction*offset[1]
							if neighbourX < 0 || neighbourX >= width || neighbourY < 0 || neighbourY >= height {
								continue
							}
							neighbour := neighbourY*width + neighbourX
							seed := int32(neighbour)
							if sides[neighbour] == side {
								seed = seeds[neighbour]
							}
							if seed < 0 || seed == seeds[index] {
								continue
							}
							if square := edges[seed].measureSquare(point, side, coverage[seed]); square < squares[index] {
								seeds[index] = seed
								squares[index] = square
							}
						}
					}
				}
			}
		}
	}
	return squares
}

// sweptStripWidth is how many texels of a row propagateSeeds sweeps or passes
// over as one.
const sweptStripWidth = 32

// findReachableStrips answers, of each strip of sweptStripWidth texels of
// the rows of a grid width by height, stripCount to the row, sides holding
// each texel's side, whether a texel the edge crosses, or one beside a texel
// of the other side, lies within reach texels of the strip along each axis.
func findReachableStrips(sides []texelSide, width, height, stripCount, reach int) []bool {
	// Each such texel marks the strips of its row within reach of it, and each
	// strip is reachable within reach of a marked one in its column, found down
	// the column and then up it.
	markedStrips := make([]bool, height*stripCount)
	for y := range height {
		for x := range width {
			index := y*width + x
			side := sides[index]
			if side != sideCrossed && (x+1 >= width || sides[index+1] == side) && (y+1 >= height || sides[index+width] == side) {
				continue
			}
			for strip := max(x-reach, 0) / sweptStripWidth; strip <= min(x+reach, width-1)/sweptStripWidth; strip++ {
				markedStrips[y*stripCount+strip] = true
			}
		}
	}
	reachableStrips := make([]bool, height*stripCount)
	for strip := range stripCount {
		for _, direction := range [2]int{1, -1} {
			lastMarkedY := -1
			for step := range height {
				y := step
				if direction < 0 {
					y = height - 1 - step
				}
				if markedStrips[y*stripCount+strip] {
					lastMarkedY = y
				}
				if lastMarkedY >= 0 && (y-lastMarkedY)*direction <= reach {
					reachableStrips[y*stripCount+strip] = true
				}
			}
		}
	}
	return reachableStrips
}

// findEdgeOffset answers the distance from a texel's centre to a straight
// edge crossing the texel, coverage of it inside the edge, whose normal
// lies along direction: positive where the centre lies outside the edge,
// its coverage under ½, as Gustavson and Strand's edge function answers. A
// wholly covered texel's edge is its side, or its corner, facing the
// direction, so a texel outside measures to the art's own texels.
func findEdgeOffset(direction m.Vec2, coverage float32) float32 {
	if direction.X == 0 || direction.Y == 0 {
		return 0.5 - coverage
	}
	// largerComponent and smallerComponent are the direction's, as a unit
	// vector, by magnitude.
	unitDirection := direction.Abs().Normalize()
	largerComponent := max(unitDirection.X, unitDirection.Y)
	smallerComponent := min(unitDirection.X, unitDirection.Y)
	// cornerCoverage is the coverage below which the edge cuts the texel's
	// corner alone, its area a triangle's.
	cornerCoverage := 0.5 * smallerComponent / largerComponent
	componentProduct := 2 * largerComponent * smallerComponent
	switch {
	case coverage < cornerCoverage:
		return 0.5*(largerComponent+smallerComponent) - float32(math.Sqrt(float64(componentProduct*coverage)))
	case coverage < 1-cornerCoverage:
		return (0.5 - coverage) * largerComponent
	default:
		return -0.5*(largerComponent+smallerComponent) + float32(math.Sqrt(float64(componentProduct*(1-coverage))))
	}
}
