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
// APK's launcher icons are made from when -icon gives none.
//
//go:embed cog-icon.png
var cogIcon []byte

// launcherIconName is the name of the launcher icon's resource, a mipmap,
// which the manifest's application names as its icon.
const launcherIconName = "ic_launcher"

// launcherIconSizes is each density Android draws a launcher icon at, with
// the icon's size there, smallest first.
var launcherIconSizes = []launcherIcon{
	{density: "mdpi", size: 48},
	{density: "hdpi", size: 72},
	{density: "xhdpi", size: 96},
	{density: "xxhdpi", size: 144},
	{density: "xxxhdpi", size: 192},
}

// launcherIcon is an APK's launcher icon at one density.
type launcherIcon struct {
	density string // mdpi, hdpi, xhdpi, xxhdpi or xxxhdpi
	size    int    // its width and height in pixels
	encoded []byte // the PNG
}

// makeLauncherIcons answers an APK's launcher icons at each of
// launcherIconSizes, made from the square PNG files paths name, an .icns
// among them ignored, or from cog's icon when they name no PNG, and a
// warning for each icon scaled up. Each icon is the file of its size, else
// one scaled down from the smallest larger file with Catmull-Rom, else one
// scaled up from the largest. A file that is no PNG or not square, and two
// files of one size, are each an error naming the files.
func makeLauncherIcons(paths []string) ([]launcherIcon, []string, error) {
	sources, err := readIconSources(paths)
	if err != nil {
		return nil, nil, err
	}
	var icons []launcherIcon
	var warnings []string
	for _, icon := range launcherIconSizes {
		index := slices.IndexFunc(sources, func(source iconSource) bool { return source.size >= icon.size })
		if index < 0 {
			index = len(sources) - 1
			warnings = append(warnings, fmt.Sprintf("cogship: warning: the %d px launcher icon is scaled up from %s, %d px, the largest -icon gives, and may look blurred", icon.size, sources[index].name, sources[index].size))
		}
		icon.encoded = sources[index].encoded
		if sources[index].size != icon.size {
			if icon.encoded, err = scaleIcon(sources[index].image, icon.size); err != nil {
				return nil, nil, err
			}
		}
		icons = append(icons, icon)
	}
	return icons, warnings, nil
}

// writeLauncherIcons writes each of icons into the Android resource folder
// androidResourceFolder, as mipmap-<density>/ic_launcher.png, which aapt2
// compiles.
func writeLauncherIcons(androidResourceFolder string, icons []launcherIcon) error {
	for _, icon := range icons {
		folder := filepath.Join(androidResourceFolder, "mipmap-"+icon.density)
		if err := os.MkdirAll(folder, 0o755); err != nil {
			return err
		}
		if err := os.WriteFile(filepath.Join(folder, launcherIconName+".png"), icon.encoded, 0o644); err != nil {
			return err
		}
	}
	return nil
}

// iconSource is a square PNG launcher icons are made from.
type iconSource struct {
	name    string // its path, or cog's icon
	size    int    // its width and height in pixels
	encoded []byte
	image   image.Image
}

// readIconSources answers the PNG files paths name, an .icns among them
// skipped, or cog's icon when they name none, smallest first, or an error
// naming each file that is no PNG or not square, and every two of one size.
func readIconSources(paths []string) ([]iconSource, error) {
	var sources []iconSource
	var problems []error
	for _, path := range paths {
		if strings.EqualFold(filepath.Ext(path), ".icns") {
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
			problems = append(problems, fmt.Errorf("cogship: -icon %s and %s are both %d px, one launcher icon's size", sources[index-1].name, sources[index].name, sources[index].size))
		}
	}
	if len(problems) > 0 {
		return nil, errors.Join(problems...)
	}
	return sources, nil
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
