package filesystemsandroid

import (
	"archive/zip"
	"io"
	"io/fs"
	"strings"
)

// apkAssetFolder is the folder of an APK that holds its assets.
const apkAssetFolder = "assets/"

// readAPKAssetSizes answers the length of every asset in the APK apk of
// size bytes, by its name under assets/, from the APK's zip directory alone.
// A name fs.ValidPath rejects, which no AssetFS could ask for, is left out.
func readAPKAssetSizes(apk io.ReaderAt, size int64) (map[string]int64, error) {
	archive, err := zip.NewReader(apk, size)
	if err != nil {
		return nil, err
	}
	sizes := map[string]int64{}
	for _, file := range archive.File {
		name, found := strings.CutPrefix(file.Name, apkAssetFolder)
		if found && fs.ValidPath(name) && name != "." && !file.FileInfo().IsDir() {
			sizes[name] = int64(file.UncompressedSize64)
		}
	}
	return sizes, nil
}
