//go:build !js

package filesystems

import (
	"io/fs"
	"os"
	"path/filepath"
)

// WriteFS is a writable filesystem, for platform's WriteFSSocket; on the
// desktop and on Android it is a folder on disk: every name stays inside the
// folder, symbolic links included. It keeps the folder open until Close,
// which the plugin that binds it calls in its Destroy.
type WriteFS struct {
	root *os.Root
	// files is root as an fs.FS, which reads.
	files fs.FS
}

// NewWriteFS opens folder as a writable filesystem, or answers why it
// cannot. folder is a folder on disk, created with its parents when missing.
// On the desktop a relative one resolves against the working directory, here
// and once, and an absolute one is allowed. On Android a relative one
// resolves against the app's internal data path, private to the app and kept
// across its restarts and updates, and an absolute one is refused.
func NewWriteFS(folder string) (*WriteFS, error) {
	folder, err := resolveWriteFolder(folder)
	if err != nil {
		return nil, err
	}
	if err := os.MkdirAll(folder, 0o755); err != nil {
		return nil, err
	}
	root, err := os.OpenRoot(folder)
	if err != nil {
		return nil, err
	}
	return &WriteFS{root: root, files: root.FS()}, nil
}

// Open opens name for reading.
func (w *WriteFS) Open(name string) (fs.File, error) { return w.files.Open(name) }

// ReadFile reads name whole.
func (w *WriteFS) ReadFile(name string) ([]byte, error) { return fs.ReadFile(w.files, name) }

// ReadDir lists the directory name, sorted by name.
func (w *WriteFS) ReadDir(name string) ([]fs.DirEntry, error) { return fs.ReadDir(w.files, name) }

// Stat describes name.
func (w *WriteFS) Stat(name string) (fs.FileInfo, error) { return fs.Stat(w.files, name) }

// WriteFile writes data to name, creating it with perm or truncating it.
func (w *WriteFS) WriteFile(name string, data []byte, perm fs.FileMode) error {
	local, err := localize("write", name)
	if err != nil {
		return err
	}
	return w.root.WriteFile(local, data, perm)
}

// MkdirAll creates the directory path and any parents it lacks with perm.
func (w *WriteFS) MkdirAll(path string, perm fs.FileMode) error {
	local, err := localize("mkdir", path)
	if err != nil {
		return err
	}
	return w.root.MkdirAll(local, perm)
}

// Remove removes the file or empty directory name.
func (w *WriteFS) Remove(name string) error {
	local, err := localize("remove", name)
	if err != nil {
		return err
	}
	return w.root.Remove(local)
}

// Rename moves oldName to newName, replacing a file there.
func (w *WriteFS) Rename(oldName, newName string) error {
	oldLocal, err := localize("rename", oldName)
	if err != nil {
		return err
	}
	newLocal, err := localize("rename", newName)
	if err != nil {
		return err
	}
	return w.root.Rename(oldLocal, newLocal)
}

// AppendFile appends data to name, creating it with perm.
func (w *WriteFS) AppendFile(name string, data []byte, perm fs.FileMode) error {
	local, err := localize("append", name)
	if err != nil {
		return err
	}
	file, err := w.root.OpenFile(local, os.O_WRONLY|os.O_APPEND|os.O_CREATE, perm)
	if err != nil {
		return err
	}
	_, err = file.Write(data)
	if closeErr := file.Close(); err == nil {
		err = closeErr
	}
	return err
}

// Close closes the folder; every call after it fails.
func (w *WriteFS) Close() error { return w.root.Close() }

// localize answers name, a slash-separated path fs.ValidPath accepts, as a
// path of the operating system, or a path error of fs.ErrInvalid for
// operation, so nothing is written that the FS could not read back.
func localize(operation, name string) (string, error) {
	local, err := filepath.Localize(name)
	if err != nil {
		return "", &fs.PathError{Op: operation, Path: name, Err: fs.ErrInvalid}
	}
	return local, nil
}
