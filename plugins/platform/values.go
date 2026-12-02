package platform

import (
	"encoding/json"
	"errors"
	"fmt"
	"io/fs"
	"sync"

	"github.com/dvoyni/cog/kernel"
)

// DefaultValuesFile is where the values are kept when Config names no
// ValuesFile.
const DefaultValuesFile = "config.json"

// Values is the resource of the key-value store, its values JSON, kept in a
// file in FS. Its methods take the FS they read and write: Get the FS, under
// its read lock, and Set, Delete and Flush the WriteFS, under its write lock,
// so the lock on FS guards the values and no reader sees the file mid-write.
// The file is read on the first call, through the overlay, so a read mount
// may ship the defaults, and kept: a missing file holds no values, and a
// corrupt one is an error from every call. Changes stay until a flush:
// Flush, or platform's own when a window closes, which replaces the file
// whole, never leaving part of a write in it.
type Values struct {
	// file is the values file's name in FS.
	file string
	// loading reads the file once, even from jobs reading at once.
	loading sync.Once
	entries map[string]json.RawMessage
	// loadError is why the file could not be read, answered by every call.
	loadError error
	// changed is whether entries differ from the file.
	changed bool
}

// Get answers the value stored under key, and whether there is one.
func (v *Values) Get(filesystem FS, key string) (value json.RawMessage, found bool, err error) {
	if err := v.load(filesystem); err != nil {
		return nil, false, err
	}
	value, found = v.entries[key]
	return value, found, nil
}

// Set stores value, which must be JSON, under key, kept until a flush.
func (v *Values) Set(filesystem WriteFS, key string, value json.RawMessage) error {
	if !json.Valid(value) {
		return fmt.Errorf("platform: the value set under %q is not JSON", key)
	}
	if err := v.load(filesystem); err != nil {
		return err
	}
	v.entries[key] = value
	v.changed = true
	return nil
}

// Delete removes key, kept until a flush. A missing key is no error.
func (v *Values) Delete(filesystem WriteFS, key string) error {
	if err := v.load(filesystem); err != nil {
		return err
	}
	if _, found := v.entries[key]; found {
		delete(v.entries, key)
		v.changed = true
	}
	return nil
}

// Flush writes the values to the values file in filesystem, when they changed
// since they were read or last flushed. It writes them to the file's name
// with ".tmp" added, beside it, and renames that over the file, so the file
// holds the old values or the new ones, never part of either, even when the
// game stops midway. Nothing is synced to the device, so a power loss right
// after a flush may still lose it where the filesystem has not written it. A write or rename that fails leaves the file as it was,
// removes the temporary file, and is answered.
func (v *Values) Flush(filesystem WriteFS) error {
	if !v.changed {
		return nil
	}
	data, err := json.MarshalIndent(v.entries, "", "\t")
	if err != nil {
		return fmt.Errorf("platform: encoding the values: %w", err)
	}
	temporaryFile := v.file + ".tmp"
	err = filesystem.WriteFile(temporaryFile, data, 0o644)
	if err == nil {
		err = filesystem.Rename(temporaryFile, v.file)
	}
	if err != nil {
		if removeErr := filesystem.Remove(temporaryFile); removeErr != nil && !errors.Is(removeErr, fs.ErrNotExist) {
			err = errors.Join(err, removeErr)
		}
		return fmt.Errorf("platform: writing the values to %s through %s: %w", v.file, temporaryFile, err)
	}
	v.changed = false
	return nil
}

// flushValues is the task platform schedules when a window closes: it
// flushes the values, logging a failure.
func flushValues(k *kernel.Kernel, _ kernel.NoArg, filesystem kernel.Write[FS], values kernel.Write[*Values]) kernel.NoResult {
	if err := values.Get().Flush(ElevateFileAccess(filesystem)); err != nil {
		k.Logger().LogErr(err)
	}
	return kernel.NoResult{}
}

// load reads the values file through filesystem on first use.
func (v *Values) load(filesystem FS) error {
	v.loading.Do(func() {
		data, err := fs.ReadFile(filesystem, v.file)
		if errors.Is(err, fs.ErrNotExist) {
			v.entries = map[string]json.RawMessage{}
			return
		}
		if err != nil {
			v.loadError = fmt.Errorf("platform: reading the values from %s: %w", v.file, err)
			return
		}
		if err := json.Unmarshal(data, &v.entries); err != nil {
			v.loadError = fmt.Errorf("platform: the values file %s is corrupt: %w", v.file, err)
			return
		}
		if v.entries == nil {
			v.entries = map[string]json.RawMessage{}
		}
	})
	return v.loadError
}
