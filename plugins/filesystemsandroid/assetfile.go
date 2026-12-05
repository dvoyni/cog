package filesystemsandroid

import (
	"io"
	"io/fs"
)

// assetFile is an asset opened from an AssetFS, read and seeked in place.
type assetFile struct {
	io.ReadSeekCloser
	info assetInfo
}

// Stat describes the asset.
func (f *assetFile) Stat() (fs.FileInfo, error) { return f.info, nil }
