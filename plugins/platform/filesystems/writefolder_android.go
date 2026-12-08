package filesystems

import (
	"fmt"
	"path/filepath"

	"github.com/dvoyni/cog/plugins/host/android"
)

// resolveWriteFolder answers folder as NewWriteFS opens it on Android:
// resolved against the app's internal data path, or an error where folder
// is absolute or no activity started the program.
func resolveWriteFolder(folder string) (string, error) {
	if filepath.IsAbs(folder) {
		return "", fmt.Errorf("filesystems: on Android a writable filesystem's folder is relative to the app's data path, not absolute: %q", folder)
	}
	dataPath, err := android.DataPath()
	if err != nil {
		return "", err
	}
	return filepath.Join(dataPath, folder), nil
}
