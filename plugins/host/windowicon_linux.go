//go:build !android && (amd64 || arm64)

package host

import (
	"fmt"
	"image"
	"image/draw"
	"image/png"
	"os"
)

// windowIconSizes is each size, in pixels, smallest first, cogship makes a
// Linux executable's icon at, under icons/hicolor/<size>x<size>/apps/
// beside it, which the windows' icon is read at.
var windowIconSizes = []int{16, 24, 32, 48, 64, 128, 256, 512}

// windowIcon is one size of the icon every window is given on Linux: its
// width and height in pixels, and its pixels, row by row, each a straight
// ARGB in one uint32, alpha in its top byte, as X11's _NET_WM_ICON holds
// them.
type windowIcon struct {
	size   int
	pixels []uint32
}

// readWindowIcons answers each size of windowIconSizes of the icon named
// name that find, which answers a res file's path as plugin.Resource does,
// finds as icons/hicolor/<size>x<size>/apps/<name>.png, smallest first: the
// sizes cogship laid beside the executable. A size find finds none of, as in
// a build cogship did not ship, or that is no PNG of its size, is left out.
func readWindowIcons(find func(path string) (string, error), name string) []windowIcon {
	var icons []windowIcon
	for _, size := range windowIconSizes {
		file, err := find(fmt.Sprintf("icons/hicolor/%dx%d/apps/%s.png", size, size, name))
		if err != nil {
			continue
		}
		if icon, ok := readWindowIcon(file, size); ok {
			icons = append(icons, icon)
		}
	}
	return icons
}

// readWindowIcon answers the icon of size by size pixels the PNG file
// holds, and false where it holds none of that size.
func readWindowIcon(file string, size int) (windowIcon, bool) {
	encoded, err := os.Open(file)
	if err != nil {
		return windowIcon{}, false
	}
	defer encoded.Close()
	decoded, err := png.Decode(encoded)
	if err != nil || decoded.Bounds().Dx() != size || decoded.Bounds().Dy() != size {
		return windowIcon{}, false
	}
	straight := image.NewNRGBA(image.Rect(0, 0, size, size))
	draw.Draw(straight, straight.Bounds(), decoded, decoded.Bounds().Min, draw.Src)
	icon := windowIcon{size: size, pixels: make([]uint32, size*size)}
	for index := range icon.pixels {
		pixel := straight.Pix[4*index : 4*index+4]
		icon.pixels[index] = uint32(pixel[3])<<24 | uint32(pixel[0])<<16 | uint32(pixel[1])<<8 | uint32(pixel[2])
	}
	return icon, true
}

// makeNetWMIcon answers the values of X11's _NET_WM_ICON holding icons, each
// its width, its height and its pixels, smallest first, as many as fit in
// maxValues, the most one ChangeProperty request holds.
func makeNetWMIcon(icons []windowIcon, maxValues int) []uint32 {
	var values []uint32
	for _, icon := range icons {
		if len(values)+2+len(icon.pixels) > maxValues {
			break
		}
		values = append(values, uint32(icon.size), uint32(icon.size))
		values = append(values, icon.pixels...)
	}
	return values
}

// writePremultipliedARGB writes source, a windowIcon's pixels, into pixels,
// 4 bytes each, as wl_shm's ARGB8888 holds them: premultiplied by their
// alpha, as Wayland takes every buffer's, in a little-endian uint32.
func writePremultipliedARGB(pixels []byte, source []uint32) {
	for index, pixel := range source {
		alpha := pixel >> 24
		premultiply := func(channel uint32) byte { return byte((channel&0xFF*alpha + 127) / 255) }
		pixels[4*index] = premultiply(pixel)
		pixels[4*index+1] = premultiply(pixel >> 8)
		pixels[4*index+2] = premultiply(pixel >> 16)
		pixels[4*index+3] = byte(alpha)
	}
}
