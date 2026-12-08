//go:build js

package filesystems

import (
	"errors"
	"io/fs"

	"github.com/dvoyni/cog/kernel"
)

// errNoResourceFSInBrowser is why NewResourceFS fails in a browser.
var errNoResourceFSInBrowser = errors.New("filesystems: a browser has no resource filesystem yet: a game's files bind as another read mount, such as an embed.FS")

// NewResourceFS answers an error in a browser, which has no folder of
// resource files to read until cog in the browser builds one: see the other
// systems' NewResourceFS.
func NewResourceFS(kernel.Plugin) (fs.FS, error) { return nil, errNoResourceFSInBrowser }
