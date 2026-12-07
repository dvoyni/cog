//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative

import "github.com/dvoyni/cog/plugins/platform"

// defaultWidth and defaultHeight are the size a window opens at where its
// entry has a zero width or height, in window space, sdl3's default.
const (
	defaultWidth  = 800
	defaultHeight = 600
)

// openedSize answers the size in window space a window of entry opens at:
// entry's, or 800x600 where it has a zero width or height.
func openedSize(entry platform.WindowEntry) platform.Size {
	if entry.Size.Width <= 0 || entry.Size.Height <= 0 {
		return platform.Size{Width: defaultWidth, Height: defaultHeight}
	}
	return entry.Size
}
