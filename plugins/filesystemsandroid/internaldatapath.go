package filesystemsandroid

import (
	"runtime"

	"github.com/dvoyni/gogpu"
)

// InternalDataPath answers the activity's internal data path, the app's
// private files directory, which no other app reads, which survives the
// app's restarts and updates, and which Android removes with the app: the
// directory a game gives filesystems.NewDiskWriteFS. It answers
// ErrNotAndroid off Android, and ErrNoActivity while no activity lives.
func InternalDataPath() (string, error) {
	if runtime.GOOS != "android" {
		return "", ErrNotAndroid
	}
	activity, ok := gogpu.CurrentAndroidActivity()
	if !ok {
		return "", ErrNoActivity
	}
	return activity.InternalDataPath, nil
}
