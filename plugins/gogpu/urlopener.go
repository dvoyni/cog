//go:build !android || !cgo

package gogpu

import "github.com/dvoyni/cog/libs/desktop"

// urlOpener is the plugin's platform.URLSocket on Windows, macOS and Linux:
// it opens a URL with the system's own command, through package desktop. On
// Android built without cgo, which runs no activity, its Open answers
// errors.ErrUnsupported. It shares nothing with the plugin, so it holds no
// reference to it.
type urlOpener struct{}

// Open asks the system to open url with what it has registered for the
// scheme, and answers why it could not start the system's command.
func (urlOpener) Open(url string) error { return desktop.OpenURL(url) }
