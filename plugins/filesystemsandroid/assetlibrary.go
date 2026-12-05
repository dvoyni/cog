package filesystemsandroid

import "io"

// assetLibrary is what an AssetFS reads the assets' bytes through: the
// AAssetManager on Android, a map in tests.
type assetLibrary interface {
	// open opens the asset name, a valid path, or answers false when it is
	// none.
	open(name string) (io.ReadSeekCloser, bool)
}
