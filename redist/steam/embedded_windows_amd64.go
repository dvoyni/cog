//go:build !nolibraries

package steam

import "embed"

// embedded is the copy of the library a build for this system carries.
//
//go:embed steam_api64.dll.gz
var embedded embed.FS
