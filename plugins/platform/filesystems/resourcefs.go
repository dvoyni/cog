//go:build !js && !android

package filesystems

import (
	"io/fs"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin"
)

// NewResourceFS answers a read mount of p's resource files, the files of the
// res folder of p's redist tree at their paths under it, or an error saying
// why they cannot be read; it never panics. The plugin that binds it calls it
// in its Init, with itself as p, and attaches it to platform's
// ReadMountSocket.
//
// Run from source, it reads p's own redist/<GOOS>_<GOARCH>/res,
// redist/<GOOS>/res and redist/all/res, merged as plugin.Resource looks, a
// path held by two of them an error when opened. In a game shipped by
// cogship, it reads the folder cogship merged every plugin's res files into
// beside the executable. A build from source made with -trimpath, or run
// where its source is not, answers an error saying so. See
// libs/plugin.ResourceFS.
func NewResourceFS(p kernel.Plugin) (fs.FS, error) { return plugin.ResourceFS(p) }
