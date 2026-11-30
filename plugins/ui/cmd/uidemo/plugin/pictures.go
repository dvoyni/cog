package plugin

import (
	"bytes"
	"fmt"
	"image"
	"image/color"
	"image/png"
	"io/fs"

	"github.com/dvoyni/cog/plugins/platform/filesystems"
)

// dieFrameCount is how many frames the dice have, side by side, each dieLength texels
// square.
const (
	dieFrameCount = 4
	dieLength     = 16
)

// The pictures' colours.
var (
	outlineTexel = color.NRGBA{R: 16, G: 18, B: 24, A: 255}
	paperTexel   = color.NRGBA{R: 236, G: 232, B: 220, A: 255}
	skyTexel     = color.NRGBA{R: 72, G: 122, B: 220, A: 255}
	arrowTexel   = color.NRGBA{R: 232, G: 190, B: 72, A: 255}
	lightTexel   = color.NRGBA{R: 120, G: 132, B: 160, A: 255}
	darkTexel    = color.NRGBA{R: 76, G: 86, B: 110, A: 255}
)

// makePictures answers the files of the demo's pictures, which are painted here, the
// demo having no art.
func makePictures() (fs.FS, error) {
	files := filesystems.NewMemoryFS()
	for _, picture := range []struct {
		path          string
		width, height int
		paint         func(x, y int) color.NRGBA
	}{
		{"pictures/arrow.png", 48, 32, paintArrow},
		{"pictures/dice.png", dieLength * dieFrameCount, dieLength, paintDie},
		{"pictures/panel.png", 24, 24, paintPanel},
		{"pictures/corner.png", 12, 12, paintCorner},
		{"pictures/stripes.png", 12, 12, paintStripes},
		{"pictures/middle.png", 12, 12, paintMiddle},
	} {
		painted := image.NewNRGBA(image.Rect(0, 0, picture.width, picture.height))
		for y := range picture.height {
			for x := range picture.width {
				painted.SetNRGBA(x, y, picture.paint(x, y))
			}
		}
		var encoded bytes.Buffer
		if err := png.Encode(&encoded, painted); err != nil {
			return nil, fmt.Errorf("uidemo: encoding %s: %w", picture.path, err)
		}
		if err := files.Put(picture.path, encoded.Bytes()); err != nil {
			return nil, fmt.Errorf("uidemo: mounting %s: %w", picture.path, err)
		}
	}
	return files, nil
}

// paintArrow paints an arrow to the right, inside an outline, on a sky that is paler at
// its bottom.
func paintArrow(x, y int) color.NRGBA {
	isOutline := x < 2 || x >= 46 || y < 2 || y >= 30
	isShaft := x >= 8 && x < 28 && y >= 12 && y < 20
	fromMiddle := max(y-16, 15-y)
	isHead := x >= 26 && x < 42-fromMiddle && fromMiddle < 10
	switch {
	case isOutline:
		return outlineTexel
	case isShaft || isHead:
		return arrowTexel
	default:
		return color.NRGBA{R: skyTexel.R + uint8(y), G: skyTexel.G + uint8(2*y), B: skyTexel.B, A: 255}
	}
}

// paintDie paints dice with one pip to four, in a row.
func paintDie(x, y int) color.NRGBA {
	frame := x / dieLength
	x %= dieLength
	if x == 0 || x == dieLength-1 || y == 0 || y == dieLength-1 {
		return outlineTexel
	}
	pips := [dieFrameCount][]image.Point{
		{{X: 8, Y: 8}},
		{{X: 5, Y: 5}, {X: 11, Y: 11}},
		{{X: 4, Y: 4}, {X: 8, Y: 8}, {X: 12, Y: 12}},
		{{X: 5, Y: 5}, {X: 11, Y: 5}, {X: 5, Y: 11}, {X: 11, Y: 11}},
	}
	for _, pip := range pips[frame] {
		if x >= pip.X-1 && x <= pip.X && y >= pip.Y-1 && y <= pip.Y {
			return outlineTexel
		}
	}
	return paperTexel
}

// paintPanel paints a panel with rounded corners of 8 texels, lit from above.
func paintPanel(x, y int) color.NRGBA {
	// How far the corner's middle lies, on each axis, inwards of the texel.
	acrossX := max(8-x, x-15, 0)
	acrossY := max(8-y, y-15, 0)
	distance := acrossX*acrossX + acrossY*acrossY
	switch {
	case distance > 64:
		return color.NRGBA{}
	case distance > 36:
		return outlineTexel
	case distance > 16 && y < 12:
		return lightTexel
	default:
		return darkTexel
	}
}

// paintCorner paints a square stud.
func paintCorner(x, y int) color.NRGBA {
	if x < 2 || x >= 10 || y < 2 || y >= 10 {
		return outlineTexel
	}
	return arrowTexel
}

// paintStripes paints slanted stripes that meet themselves at opposite edges.
func paintStripes(x, y int) color.NRGBA {
	if (x+y)%12 < 6 {
		return lightTexel
	}
	return outlineTexel
}

// paintMiddle paints a dot on paper, which tiles both ways.
func paintMiddle(x, y int) color.NRGBA {
	if x >= 4 && x < 8 && y >= 4 && y < 8 {
		return skyTexel
	}
	return paperTexel
}
