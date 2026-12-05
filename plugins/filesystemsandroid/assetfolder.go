package filesystemsandroid

import (
	"io"
	"io/fs"
	"path"
)

// assetFolder is a folder opened from an AssetFS: the entries of the files
// and folders directly in it.
type assetFolder struct {
	name    string
	entries []fs.DirEntry
}

// Stat describes the folder.
func (f *assetFolder) Stat() (fs.FileInfo, error) {
	return assetInfo{name: path.Base(f.name), folder: true}, nil
}

// Read fails: a folder has no bytes.
func (f *assetFolder) Read([]byte) (int, error) {
	return 0, &fs.PathError{Op: "read", Path: f.name, Err: errIsDirectory}
}

// ReadDir answers the next count entries, or every remaining one when count
// is not positive, as fs.ReadDirFile does.
func (f *assetFolder) ReadDir(count int) ([]fs.DirEntry, error) {
	if count <= 0 {
		entries := f.entries
		f.entries = nil
		return entries, nil
	}
	if len(f.entries) == 0 {
		return nil, io.EOF
	}
	count = min(count, len(f.entries))
	entries := f.entries[:count]
	f.entries = f.entries[count:]
	return entries, nil
}

// Close does nothing.
func (f *assetFolder) Close() error { return nil }
