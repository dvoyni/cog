package main

import (
	"bytes"
	_ "embed"
	"errors"
	"fmt"
	"image"
	"image/png"
	"os"
	"path/filepath"
	"slices"
	"strings"

	"golang.org/x/image/draw"
)

// cogIcon is cogship's own copy of cog-icon.png at cog's root, the PNG an
// .app's icon and an APK's launcher icons are made from when -icon gives
// none.
//
//go:embed cog-icon.png
var cogIcon []byte

// iconSource is a square PNG icons are made from.
type iconSource struct {
	name    string // its path, or cog's icon
	size    int    // its width and height in pixels
	encoded []byte
	image   image.Image
}

// makeIcon answers the PNG of size by size pixels made from sources,
// smallest first: the source of that size, else one scaled down from the
// smallest larger source with Catmull-Rom, else one scaled up from the
// largest, adding a warning saying so to warnings.
func makeIcon(sources []iconSource, size int, warnings *[]string) ([]byte, error) {
	index := slices.IndexFunc(sources, func(source iconSource) bool { return source.size >= size })
	if index < 0 {
		index = len(sources) - 1
		*warnings = append(*warnings, fmt.Sprintf("cogship: warning: the %d px icon is scaled up from %s, %d px, the largest -icon gives, and may look blurred", size, sources[index].name, sources[index].size))
	}
	if sources[index].size == size {
		return sources[index].encoded, nil
	}
	return scaleIcon(sources[index].image, size)
}

// readIconSources answers the PNG files paths name, an .icns among them
// skipped, or cog's icon when they name none, smallest first, or an error
// naming each file that is no PNG or not square, and every two of one size.
func readIconSources(paths []string) ([]iconSource, error) {
	var sources []iconSource
	var problems []error
	for _, path := range paths {
		if isIcns(path) {
			continue
		}
		encoded, err := os.ReadFile(path)
		if err != nil {
			problems = append(problems, fmt.Errorf("cogship: -icon: %w", err))
			continue
		}
		source, err := decodeIconSource(path, encoded)
		if err != nil {
			problems = append(problems, err)
			continue
		}
		sources = append(sources, source)
	}
	if len(sources) == 0 && len(problems) == 0 {
		source, err := decodeIconSource("cog's icon", cogIcon)
		if err != nil {
			return nil, err
		}
		sources = append(sources, source)
	}
	slices.SortStableFunc(sources, func(a, b iconSource) int { return a.size - b.size })
	for index := 1; index < len(sources); index++ {
		if sources[index].size == sources[index-1].size {
			problems = append(problems, fmt.Errorf("cogship: -icon %s and %s are both %d px, one icon's size", sources[index-1].name, sources[index].name, sources[index].size))
		}
	}
	if len(problems) > 0 {
		return nil, errors.Join(problems...)
	}
	return sources, nil
}

// isIcns reports whether path names an .icns, whatever the case of its
// extension.
func isIcns(path string) bool {
	return strings.EqualFold(filepath.Ext(path), ".icns")
}

// decodeIconSource answers the icon source name holding encoded, or an
// error naming it when encoded is no PNG or not square.
func decodeIconSource(name string, encoded []byte) (iconSource, error) {
	decoded, err := png.Decode(bytes.NewReader(encoded))
	if err != nil {
		return iconSource{}, fmt.Errorf("cogship: -icon %s is no PNG: %w", name, err)
	}
	bounds := decoded.Bounds()
	if bounds.Dx() != bounds.Dy() {
		return iconSource{}, fmt.Errorf("cogship: -icon %s is %dx%d px, not square", name, bounds.Dx(), bounds.Dy())
	}
	return iconSource{name: name, size: bounds.Dx(), encoded: encoded, image: decoded}, nil
}

// scaleIcon answers source scaled to size by size pixels with Catmull-Rom,
// as a PNG.
func scaleIcon(source image.Image, size int) ([]byte, error) {
	scaled := image.NewNRGBA(image.Rect(0, 0, size, size))
	draw.CatmullRom.Scale(scaled, scaled.Bounds(), source, source.Bounds(), draw.Src, nil)
	var encoded bytes.Buffer
	if err := png.Encode(&encoded, scaled); err != nil {
		return nil, fmt.Errorf("cogship: %w", err)
	}
	return encoded.Bytes(), nil
}
