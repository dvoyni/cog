package filesystems

import (
	"io/fs"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/host/android"
)

// NewResourceFS answers a read mount of the resource files of every plugin
// on Android, the APK's assets, into which cogship merged every plugin's res
// files, at their paths under the res folder, or an error saying why they
// cannot be read, as where no activity started the program; it never
// panics. The plugin given names no folder there. See the other systems'
// NewResourceFS and host's android.AssetFS.
func NewResourceFS(kernel.Plugin) (fs.FS, error) { return android.AssetFS() }
