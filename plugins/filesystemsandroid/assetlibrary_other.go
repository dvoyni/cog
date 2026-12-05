//go:build !android || !cgo

package filesystemsandroid

// openAssetLibrary answers ErrNotAndroid: the assets are read through cgo on
// Android alone.
func openAssetLibrary() (assetLibrary, map[string]int64, error) {
	return nil, nil, ErrNotAndroid
}
