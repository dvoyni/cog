package main

import (
	"os"
	"path/filepath"
)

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
// and an .ico among them ignored, or from cog's icon when they name no PNG, and a
// warning for each icon scaled up, as makeIcon makes them. A file that is
// no PNG or not square, and two files of one size, are each an error naming
// the files.
func makeLauncherIcons(paths []string) ([]launcherIcon, []string, error) {
	sources, err := readIconSources(paths)
	if err != nil {
		return nil, nil, err
	}
	var icons []launcherIcon
	var warnings []string
	for _, icon := range launcherIconSizes {
		if icon.encoded, err = makeIcon(sources, icon.size, &warnings); err != nil {
			return nil, nil, err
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
